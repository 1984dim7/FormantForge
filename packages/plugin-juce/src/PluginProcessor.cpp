#include "PluginProcessor.hpp"
#include "PluginEditor.hpp"
#include "formant/schema/JsonSpecIo.hpp"

#include <algorithm>
#include <cmath>

namespace {

juce::var floatArrayToVar(const std::vector<float>& vec) {
    juce::Array<juce::var> arr;
    arr.ensureStorageAllocated(static_cast<int>(vec.size()));
    for (float f : vec) arr.add(f);
    return juce::var(arr);
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout FormantForgeProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    const auto& descs = ff::getParamDescriptors();
    params.reserve(descs.size());

    for (const auto& d : descs) {
        juce::ParameterID pid{d.key, 1};
        if (d.isBoolean) {
            params.push_back(std::make_unique<juce::AudioParameterBool>(
                pid, d.label, d.defaultValue >= 0.5f));
        } else if (d.isStepped) {
            params.push_back(std::make_unique<juce::AudioParameterInt>(
                pid, d.label,
                static_cast<int>(d.minValue),
                static_cast<int>(d.maxValue),
                static_cast<int>(d.defaultValue)));
        } else {
            params.push_back(std::make_unique<juce::AudioParameterFloat>(
                pid, d.label,
                juce::NormalisableRange<float>(d.minValue, d.maxValue, 0.001f),
                d.defaultValue));
        }
    }
    return {params.begin(), params.end()};
}

FormantForgeProcessor::FormantForgeProcessor()
    : AudioProcessor(BusesProperties()
#ifdef FORMANT_IS_FX
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
#endif
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    midiExpr_.reset();
    const auto& descs = ff::getParamDescriptors();
    for (size_t i = 0; i < descs.size(); ++i) {
        rawParamPtrs_[i] = apvts_.getRawParameterValue(descs[i].key);
    }

    auto preset0 = ff::getFactoryPresetByIndex(0);
    activeSpec_ = preset0.spec;
    pendingSpec_ = preset0.spec;
    femDirty_ = true;

    femThread_ = std::thread([this]() { femWorkerLoop(); });
}

FormantForgeProcessor::~FormantForgeProcessor() {
    {
        std::lock_guard<std::mutex> lock(femMutex_);
        femQuit_ = true;
        femCv_.notify_all();
    }
    if (femThread_.joinable()) {
        femThread_.join();
    }
}

bool FormantForgeProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo() &&
        layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()) {
        return false;
    }
#ifdef FORMANT_IS_FX
    if (layouts.getMainInputChannelSet() != layouts.getMainOutputChannelSet()) {
        return false;
    }
#endif
    return true;
}

void FormantForgeProcessor::MidiExpressionState::reset() noexcept {
    bendRangeSemis.fill(2.0f); // standard +-2 semitones until RPN 0 / MPE configuration says otherwise
    rpnMsb.fill(127);
    rpnLsb.fill(127);
    dataMsb.fill(0);
    lowerMembers = 0;
    upperMembers = 0;
}

int FormantForgeProcessor::MidiExpressionState::engineChannel(int ch) const noexcept {
    if (lowerMembers > 0 && ch >= 2 && ch <= 1 + lowerMembers) return ch;
    if (upperMembers > 0 && ch <= 15 && ch >= 16 - upperMembers) return ch;
    return 0;
}

void FormantForgeProcessor::MidiExpressionState::setZone(bool lower, int members) noexcept {
    members = juce::jlimit(0, 15, members);
    const int first = lower ? 2 : 16 - members;
    const int last = lower ? 1 + members : 15;
    // Clear the previous zone's member ranges, then apply the new layout (members use +-48).
    const int oldMembers = lower ? lowerMembers : upperMembers;
    const int oFirst = lower ? 2 : 16 - oldMembers;
    const int oLast = lower ? 1 + oldMembers : 15;
    for (int c = oFirst; c <= oLast; ++c) bendRangeSemis[static_cast<size_t>(c)] = 2.0f;
    (lower ? lowerMembers : upperMembers) = members;
    bendRangeSemis[lower ? 1 : 16] = 2.0f; // master channel keeps +-2
    for (int c = first; c <= last; ++c) bendRangeSemis[static_cast<size_t>(c)] = 48.0f;
}

void FormantForgeProcessor::handleMidiController(const juce::MidiMessage& msg) noexcept {
    const int ch = juce::jlimit(1, 16, msg.getChannel());
    const size_t ci = static_cast<size_t>(ch);
    const int cc = msg.getControllerNumber();
    const int val = msg.getControllerValue();
    switch (cc) {
        case 64:
            audioEngine_.setSustainPedal(val >= 64);
            break;
        case 74: // MPE Slide / timbre -> excitation position
            audioEngine_.setChannelSlide(midiExpr_.engineChannel(ch), static_cast<float>(val) / 127.0f);
            break;
        case 101: midiExpr_.rpnMsb[ci] = static_cast<uint8_t>(val); break;
        case 100: midiExpr_.rpnLsb[ci] = static_cast<uint8_t>(val); break;
        case 6: { // RPN data entry (MSB)
            const int rpn = (midiExpr_.rpnMsb[ci] << 8) | midiExpr_.rpnLsb[ci];
            if (rpn == 0x0000) { // pitch-bend sensitivity (semitones)
                midiExpr_.dataMsb[ci] = static_cast<uint8_t>(val);
                midiExpr_.bendRangeSemis[ci] = static_cast<float>(juce::jlimit(1, 96, val));
            } else if (rpn == 0x0006 && (ch == 1 || ch == 16)) { // MPE Configuration Message
                midiExpr_.setZone(ch == 1, val);
            }
            break;
        }
        case 38: { // RPN data entry (LSB = cents) for pitch-bend sensitivity
            const int rpn = (midiExpr_.rpnMsb[ci] << 8) | midiExpr_.rpnLsb[ci];
            if (rpn == 0x0000) {
                midiExpr_.bendRangeSemis[ci] =
                    juce::jlimit(1.0f, 96.0f, static_cast<float>(midiExpr_.dataMsb[ci]) + static_cast<float>(val) / 100.0f);
            }
            break;
        }
        default:
            break;
    }
}

void FormantForgeProcessor::prepareToPlay(double sampleRate, int) {
    midiExpr_.reset();
    audioEngine_.prepare(sampleRate);
}

void FormantForgeProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;

    // 1. Read atomic APVTS values (zero locks, zero allocations)
    ff::SynthParams sp;
    for (size_t i = 0; i < rawParamPtrs_.size(); ++i) {
        if (rawParamPtrs_[i] != nullptr) {
            ff::applyParamToSynth(sp, static_cast<ff::ParamId>(i),
                                  rawParamPtrs_[i]->load(std::memory_order_relaxed));
        }
    }
    audioEngine_.setSynthParams(sp);

    // 2. Forward MIDI events lock-free
    for (const auto metadata : midiMessages) {
        const auto msg = metadata.getMessage();
        const int midiCh = juce::jlimit(1, 16, msg.getChannel());
        const int engCh = midiExpr_.engineChannel(midiCh);
        if (msg.isNoteOn()) {
            audioEngine_.noteOn(msg.getNoteNumber(), msg.getFloatVelocity(), -1, engCh);
        } else if (msg.isNoteOff()) {
            audioEngine_.noteOff(msg.getNoteNumber(), engCh);
        } else if (msg.isController()) {
            handleMidiController(msg);
        } else if (msg.isChannelPressure()) {
            audioEngine_.setChannelPressure(engCh, static_cast<float>(msg.getChannelPressureValue()) / 127.0f);
        } else if (msg.isPitchWheel()) {
            // 14-bit wheel -> semitones: +-48 on MPE member channels, +-2 (or RPN 0) otherwise.
            const float norm = (static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            audioEngine_.setChannelPitchBend(engCh, norm * midiExpr_.bendRangeSemis[static_cast<size_t>(midiCh)]);
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            audioEngine_.allNotesOff();
        }
    }

    // 3. Render stereo audio / 3D Corpus-style Resonator FX lock-free
    const int numSamples = buffer.getNumSamples();
#ifdef FORMANT_IS_FX
    float inScratchL[2048]{};
    float inScratchR[2048]{};
    float outScratchR[2048]{};
    if (buffer.getNumChannels() >= 2) {
        int offset = 0;
        while (offset < numSamples) {
            const int chunk = std::min(numSamples - offset, 2048);
            const float* rdL = buffer.getReadPointer(0, offset);
            const float* rdR = buffer.getReadPointer(1, offset);
            for (int i = 0; i < chunk; ++i) {
                inScratchL[i] = rdL[i];
                inScratchR[i] = rdR[i];
            }
            audioEngine_.processEffectBlock(
                inScratchL, inScratchR,
                buffer.getWritePointer(0, offset),
                buffer.getWritePointer(1, offset),
                chunk);
            offset += chunk;
        }
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch) {
            buffer.clear(ch, 0, numSamples);
        }
    } else if (buffer.getNumChannels() == 1) {
        int offset = 0;
        while (offset < numSamples) {
            const int chunk = std::min(numSamples - offset, 2048);
            const float* rdL = buffer.getReadPointer(0, offset);
            for (int i = 0; i < chunk; ++i) {
                inScratchL[i] = rdL[i];
            }
            audioEngine_.processEffectBlock(
                inScratchL, inScratchL,
                buffer.getWritePointer(0, offset),
                outScratchR,
                chunk);
            for (int i = 0; i < chunk; ++i) {
                buffer.getWritePointer(0)[offset + i] =
                    0.5f * (buffer.getWritePointer(0)[offset + i] + outScratchR[i]);
            }
            offset += chunk;
        }
    }
#else
    if (buffer.getNumChannels() >= 2) {
        audioEngine_.processBlock(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch) {
            buffer.clear(ch, 0, numSamples);
        }
    } else if (buffer.getNumChannels() == 1) {
        float scratchR[2048]{};
        int offset = 0;
        while (offset < numSamples) {
            int chunk = std::min(numSamples - offset, 2048);
            audioEngine_.processBlock(buffer.getWritePointer(0, offset), scratchR, chunk);
            for (int i = 0; i < chunk; ++i) {
                buffer.getWritePointer(0)[offset + i] =
                    0.5f * (buffer.getWritePointer(0)[offset + i] + scratchR[i]);
            }
            offset += chunk;
        }
    }
#endif
}

void FormantForgeProcessor::femWorkerLoop() {
    while (true) {
        ff::InstrumentSpec spec;
        bool custom = false;
        bool doSolve = false;
        bool doCapture = false;
        int capRoot = 60;
        float capVel = 0.92f;
        std::vector<uint8_t> meshBytes;
        juce::String meshName;

        {
            std::unique_lock<std::mutex> lock(femMutex_);
            femCv_.wait(lock, [this]() { return femDirty_ || captureRequested_ || femQuit_; });
            if (femQuit_) break;
            if (femDirty_) {
                femDirty_ = false;
                doSolve = true;
                spec = pendingSpec_;
                custom = hasCustomMesh_;
                if (custom) {
                    meshBytes = std::move(pendingMeshBytes_);
                    meshName = pendingMeshName_;
                }
            }
            if (captureRequested_) {
                captureRequested_ = false;
                doCapture = true;
                capRoot = captureRootNote_;
                capVel = captureVelocity_;
            }
        }

        if (doSolve) {
            ff::MeshData mesh;
            bool ok = true;
            if (custom && !meshBytes.empty()) {
                std::string err;
                ok = ff::loadObjOrStlFromMemory(meshBytes.data(), meshBytes.size(),
                                                meshName.toStdString(), spec.lengthM, 7,
                                                spec.boundary, mesh, err);
            } else {
                mesh = ff::buildParametricInstrumentMesh(spec);
            }

            if (ok && !mesh.vertices.empty()) {
                ff::ModalSnapshot snap = ff::SparseFemSolver::solve(mesh, spec);
                audioEngine_.loadModalSnapshot(mesh, snap, spec);

                juce::var payload = serializeSolutionVar(mesh, snap, spec);
                {
                    std::lock_guard<std::mutex> lock(uiStateMutex_);
                    activeSpec_ = spec;
                    solvedMeshPayload_ = std::move(payload);
                }
                solvedRevision_.fetch_add(1, std::memory_order_release);
            }
        }

        if (doCapture) {
            const bool captured = audioEngine_.captureSweetSpot(capRoot, capVel);
            const auto& sb = audioEngine_.getPublishedSamplerBuffer();
            auto* obj = new juce::DynamicObject();
            obj->setProperty("ok", captured && sb.valid);
            obj->setProperty("frames", sb.valid ? sb.numFrames : 0);
            obj->setProperty("sampleRate", static_cast<double>(sb.sampleRate));
            obj->setProperty("rootNote", sb.valid ? sb.rootNote : capRoot);
            obj->setProperty("durationSec",
                             (sb.valid && sb.sampleRate > 0.0f)
                                 ? static_cast<double>(sb.numFrames) / static_cast<double>(sb.sampleRate)
                                 : 0.0);
            {
                std::lock_guard<std::mutex> lock(uiStateMutex_);
                capturePayload_ = juce::var(obj);
            }
            captureRevision_.fetch_add(1, std::memory_order_release);
        }
    }
}

void FormantForgeProcessor::requestCaptureSweetSpot(int rootNote, float velocity) {
    std::lock_guard<std::mutex> lock(femMutex_);
    captureRootNote_ = std::clamp(rootNote, 21, 108);
    captureVelocity_ = std::clamp(velocity, 0.05f, 1.0f);
    captureRequested_ = true;
    femCv_.notify_one();
}

bool FormantForgeProcessor::copyLatestCaptureResultIfNewer(uint64_t& inOutRevision, juce::var& outPayload) const {
    const uint64_t rev = captureRevision_.load(std::memory_order_acquire);
    if (rev == inOutRevision || rev == 0) return false;
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    outPayload = capturePayload_;
    inOutRevision = rev;
    return true;
}

juce::MemoryBlock FormantForgeProcessor::buildCapturedWavBlock() const {
    const auto& sb = audioEngine_.getPublishedSamplerBuffer();
    if (!sb.valid || sb.numFrames <= 0) return {};

    const uint32_t frames = static_cast<uint32_t>(sb.numFrames);
    const uint32_t sampleRate = static_cast<uint32_t>(std::max(8000, static_cast<int>(std::lround(sb.sampleRate))));
    const uint32_t dataBytes = frames * 2u * 4u;

    juce::MemoryOutputStream out;
    out.write("RIFF", 4);
    out.writeInt(static_cast<int>(36u + dataBytes));
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    out.writeInt(16);
    out.writeShort(3); // IEEE float
    out.writeShort(2);
    out.writeInt(static_cast<int>(sampleRate));
    out.writeInt(static_cast<int>(sampleRate * 8u));
    out.writeShort(8);
    out.writeShort(32);
    out.write("data", 4);
    out.writeInt(static_cast<int>(dataBytes));

    for (uint32_t i = 0; i < frames; ++i) {
        out.writeFloat(sb.left[i]);
        out.writeFloat(sb.right[i]);
    }
    return out.getMemoryBlock();
}

void FormantForgeProcessor::requestSpecSolve(const ff::InstrumentSpec& spec) {
    std::lock_guard<std::mutex> lock(femMutex_);
    pendingSpec_ = spec;
    hasCustomMesh_ = false;
    femDirty_ = true;
    femCv_.notify_one();
}

void FormantForgeProcessor::requestCustomMeshSolve(std::vector<uint8_t> bytes,
                                                   const juce::String& filename,
                                                   const ff::InstrumentSpec& spec) {
    std::lock_guard<std::mutex> lock(femMutex_);
    pendingSpec_ = spec;
    pendingMeshBytes_ = std::move(bytes);
    pendingMeshName_ = filename;
    hasCustomMesh_ = true;
    femDirty_ = true;
    femCv_.notify_one();
}

void FormantForgeProcessor::setParamFromUi(int paramId, float value) {
    const auto& descs = ff::getParamDescriptors();
    if (paramId < 0 || paramId >= static_cast<int>(descs.size())) return;
    if (auto* param = apvts_.getParameter(descs[static_cast<size_t>(paramId)].key)) {
        const float norm = param->convertTo0to1(value);
        param->setValueNotifyingHost(norm);
    }
}

bool FormantForgeProcessor::copyLatestSolvedPayloadIfNewer(uint64_t& inOutRevision, juce::var& outPayload) const {
    uint64_t rev = solvedRevision_.load(std::memory_order_acquire);
    if (rev == inOutRevision || rev == 0) return false;
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    outPayload = solvedMeshPayload_;
    inOutRevision = rev;
    return true;
}

juce::var FormantForgeProcessor::serializeSolutionVar(const ff::MeshData& mesh,
                                                      const ff::ModalSnapshot& snap,
                                                      const ff::InstrumentSpec& spec) {
    const int nv = static_cast<int>(mesh.vertices.size());
    const int nt = static_cast<int>(mesh.surfaceTriangles.size());

    std::vector<float> pos(static_cast<size_t>(nv) * 3);
    std::vector<float> norm(static_cast<size_t>(nv) * 3);
    std::vector<float> uvs(static_cast<size_t>(nv) * 2);
    for (int i = 0; i < nv; ++i) {
        pos[static_cast<size_t>(i) * 3 + 0] = static_cast<float>(mesh.vertices[static_cast<size_t>(i)].x);
        pos[static_cast<size_t>(i) * 3 + 1] = static_cast<float>(mesh.vertices[static_cast<size_t>(i)].y);
        pos[static_cast<size_t>(i) * 3 + 2] = static_cast<float>(mesh.vertices[static_cast<size_t>(i)].z);
        norm[static_cast<size_t>(i) * 3 + 0] = static_cast<float>(mesh.normals[static_cast<size_t>(i)].x);
        norm[static_cast<size_t>(i) * 3 + 1] = static_cast<float>(mesh.normals[static_cast<size_t>(i)].y);
        norm[static_cast<size_t>(i) * 3 + 2] = static_cast<float>(mesh.normals[static_cast<size_t>(i)].z);
        uvs[static_cast<size_t>(i) * 2 + 0] = mesh.uvCoords[static_cast<size_t>(i)][0];
        uvs[static_cast<size_t>(i) * 2 + 1] = mesh.uvCoords[static_cast<size_t>(i)][1];
    }

    juce::Array<juce::var> indices;
    indices.ensureStorageAllocated(nt * 3);
    for (const auto& t : mesh.surfaceTriangles) {
        indices.add(t.v[0]);
        indices.add(t.v[1]);
        indices.add(t.v[2]);
    }

    std::vector<float> ribs;
    ribs.reserve(mesh.ribSegments.size() * 6);
    for (const auto& r : mesh.ribSegments) {
        const auto& a = mesh.vertices[static_cast<size_t>(r.v0)];
        const auto& b = mesh.vertices[static_cast<size_t>(r.v1)];
        ribs.push_back(static_cast<float>(a.x));
        ribs.push_back(static_cast<float>(a.y));
        ribs.push_back(static_cast<float>(a.z));
        ribs.push_back(static_cast<float>(b.x));
        ribs.push_back(static_cast<float>(b.y));
        ribs.push_back(static_cast<float>(b.z));
    }

    std::vector<float> strings;
    strings.reserve(mesh.visualStrings.size() * 6);
    for (const auto& s : mesh.visualStrings) {
        strings.push_back(static_cast<float>(s.p0.x));
        strings.push_back(static_cast<float>(s.p0.y));
        strings.push_back(static_cast<float>(s.p0.z));
        strings.push_back(static_cast<float>(s.p1.x));
        strings.push_back(static_cast<float>(s.p1.y));
        strings.push_back(static_cast<float>(s.p1.z));
    }

    const int visModes = std::min(16, static_cast<int>(snap.modes.size()));
    std::vector<float> modeShapes(static_cast<size_t>(visModes) * static_cast<size_t>(nv), 0.0f);
    for (int m = 0; m < visModes; ++m) {
        const auto& disp = snap.modes[static_cast<size_t>(m)].vertexNormalDisp;
        for (int v = 0; v < nv && v < static_cast<int>(disp.size()); ++v) {
            modeShapes[static_cast<size_t>(m) * static_cast<size_t>(nv) + static_cast<size_t>(v)] =
                disp[static_cast<size_t>(v)];
        }
    }

    std::vector<float> modeFreqs;
    modeFreqs.reserve(snap.modes.size());
    for (const auto& m : snap.modes) modeFreqs.push_back(static_cast<float>(m.frequencyHz));

    auto* obj = new juce::DynamicObject();
    obj->setProperty("positions", floatArrayToVar(pos));
    obj->setProperty("normals", floatArrayToVar(norm));
    obj->setProperty("uvs", floatArrayToVar(uvs));
    obj->setProperty("triIndices", juce::var(indices));
    obj->setProperty("ribSegments", floatArrayToVar(ribs));
    obj->setProperty("stringSegments", floatArrayToVar(strings));
    obj->setProperty("modeShapes", floatArrayToVar(modeShapes));
    obj->setProperty("visModeCount", visModes);
    obj->setProperty("vertexCount", nv);
    obj->setProperty("numModes", static_cast<int>(snap.modes.size()));
    obj->setProperty("numVertices", nv);
    obj->setProperty("solveTimeMs", snap.solveTimeMs);
    obj->setProperty("dofCount", snap.dofCount);
    obj->setProperty("femModeCount", snap.femModeCount);
    obj->setProperty("tailModeCount", snap.tailModeCount);
    obj->setProperty("helmholtzFreqHz", snap.helmholtzFreqHz);
    obj->setProperty("modeFreqs", floatArrayToVar(modeFreqs));
    obj->setProperty("materialColor", floatArrayToVar({
        spec.material.baseColorRgb[0], spec.material.baseColorRgb[1], spec.material.baseColorRgb[2]
    }));
    obj->setProperty("materialMetallic", spec.material.metallic);
    obj->setProperty("materialRoughness", spec.material.roughness);
    obj->setProperty("materialId", static_cast<int>(spec.material.id));
    obj->setProperty("bodyType", static_cast<int>(spec.bodyType));
    obj->setProperty("presetName", juce::String(spec.presetName));
    obj->setProperty("stringMaterial", spec.stringNetwork.stringMaterial);
    obj->setProperty("stringGaugeMm", spec.stringNetwork.stringGaugeMm);
    return juce::var(obj);
}

ff::InstrumentSpec FormantForgeProcessor::parseSpecVar(const juce::var& v, const ff::InstrumentSpec& fallback) {
    ff::InstrumentSpec spec = fallback;
    if (!v.isObject()) return spec;
    if (v.hasProperty("presetId")) {
        spec = ff::getFactoryPresetByIndex(static_cast<int>(v["presetId"])).spec;
    }
    if (v.hasProperty("bodyType")) spec.bodyType = static_cast<ff::BodyGeneratorType>(std::clamp(static_cast<int>(v["bodyType"]), 0, 10));
    if (v.hasProperty("boundary")) spec.boundary = static_cast<ff::BoundaryCondition>(std::clamp(static_cast<int>(v["boundary"]), 0, 4));
    if (v.hasProperty("lengthM")) spec.lengthM = std::clamp(static_cast<double>(v["lengthM"]), 0.06, 2.5);
    if (v.hasProperty("widthM")) spec.widthM = std::clamp(static_cast<double>(v["widthM"]), 0.014, 1.8);
    if (v.hasProperty("thicknessM")) spec.thicknessM = std::clamp(static_cast<double>(v["thicknessM"]), 0.0008, 0.09);
    if (v.hasProperty("archHeightM")) spec.archHeightM = std::clamp(static_cast<double>(v["archHeightM"]), 0.0, 0.12);
    if (v.hasProperty("undercutDepth")) spec.undercutDepth = std::clamp(static_cast<double>(v["undercutDepth"]), 0.0, 0.72);
    if (v.hasProperty("waistCurve")) spec.waistCurve = std::clamp(static_cast<double>(v["waistCurve"]), 0.0, 1.0);
    if (v.hasProperty("edgeTaperRatio")) spec.edgeTaperRatio = std::clamp(static_cast<double>(v["edgeTaperRatio"]), 0.35, 1.2);
    if (v.hasProperty("micDistanceRatio")) spec.micDistanceRatio = std::clamp(static_cast<double>(v["micDistanceRatio"]), 0.25, 3.0);
    if (v.hasProperty("micAngleDeg")) spec.micAngleDeg = std::clamp(static_cast<double>(v["micAngleDeg"]), 0.0, 90.0);
    if (v.hasProperty("micHeightRatio")) spec.micHeightRatio = std::clamp(static_cast<double>(v["micHeightRatio"]), -0.5, 1.5);
    if (v.hasProperty("ribCount")) spec.ribCount = std::clamp(static_cast<int>(v["ribCount"]), 0, 12);
    if (v.hasProperty("ribStiffnessScale")) spec.ribStiffnessScale = std::clamp(static_cast<double>(v["ribStiffnessScale"]), 0.1, 4.0);
    if (v.hasProperty("materialId")) {
        int mid = static_cast<int>(v["materialId"]);
        if (mid >= 0 && mid <= 12) spec.material = ff::getMaterialPreset(static_cast<ff::MaterialId>(mid));
    }
    if (v.hasProperty("youngsModulusGPa")) spec.material.youngsModulusPa = std::clamp(static_cast<double>(v["youngsModulusGPa"]) * 1e9, 1e8, 1.5e12);
    if (v.hasProperty("anisotropyRatio")) spec.material.transverseRatio = std::clamp(static_cast<double>(v["anisotropyRatio"]), 0.03, 1.0);
    if (v.hasProperty("poissonRatio")) spec.material.poissonRatio = std::clamp(static_cast<double>(v["poissonRatio"]), 0.05, 0.47);
    if (v.hasProperty("densityKgM3")) spec.material.densityKgM3 = std::clamp(static_cast<double>(v["densityKgM3"]), 50.0, 25000.0);
    if (v.hasProperty("rayleighAlpha")) spec.material.rayleighAlpha = std::clamp(static_cast<double>(v["rayleighAlpha"]), 0.05, 12.0);
    if (v.hasProperty("cavityEnabled")) spec.cavity.enabled = static_cast<bool>(v["cavityEnabled"]);
    if (v.hasProperty("stringsEnabled")) spec.stringNetwork.enabled = static_cast<bool>(v["stringsEnabled"]);
    if (v.hasProperty("stringCount")) spec.stringNetwork.numDisplayStrings = std::clamp(static_cast<int>(v["stringCount"]), 1, 24);
    if (v.hasProperty("stringMaterial")) spec.stringNetwork.stringMaterial = std::clamp(static_cast<int>(v["stringMaterial"]), 0, 4);
    if (v.hasProperty("stringGaugeMm")) spec.stringNetwork.stringGaugeMm = std::clamp(static_cast<double>(v["stringGaugeMm"]), 0.20, 2.50);
    if (v.hasProperty("stringTensionN")) spec.stringNetwork.stringTensionN = std::clamp(static_cast<double>(v["stringTensionN"]), 15.0, 220.0);
    if (v.hasProperty("bridgeU")) spec.stringNetwork.bridgeU = std::clamp(static_cast<double>(v["bridgeU"]), 0.1, 0.9);
    if (v.hasProperty("bridgeV")) spec.stringNetwork.bridgeV = std::clamp(static_cast<double>(v["bridgeV"]), 0.1, 0.9);

    if (v.hasProperty("outline") && v["outline"].isArray()) {
        spec.outlineRadii.clear();
        for (const auto& el : *v["outline"].getArray()) {
            spec.outlineRadii.push_back(std::clamp(static_cast<double>(el), 0.25, 1.0));
        }
    }
    if (v.hasProperty("outlineMirror")) spec.outlineMirror = static_cast<bool>(v["outlineMirror"]);
    if (v.hasProperty("lathe") && v["lathe"].isArray()) {
        spec.latheRadii.clear();
        for (const auto& el : *v["lathe"].getArray()) {
            spec.latheRadii.push_back(std::clamp(static_cast<double>(el), 0.05, 1.0));
        }
    }
    if (v.hasProperty("latheOpenAngleRad")) spec.latheOpenAngleRad = std::clamp(static_cast<double>(v["latheOpenAngleRad"]), 0.0, 3.14);
    if (v.hasProperty("wallThicknessM")) spec.wallThicknessM = std::clamp(static_cast<double>(v["wallThicknessM"]), 0.0008, 0.09);

    if (v.hasProperty("holes") && v["holes"].isArray()) {
        spec.holes.clear();
        const auto* arr = v["holes"].getArray();
        for (int i = 0; i < arr->size() && i < 4; ++i) {
            const auto& hv = arr->getReference(i);
            if (!hv.isObject()) continue;
            ff::HoleSpec h;
            h.u = std::clamp(static_cast<double>(hv["u"]), 0.05, 0.95);
            h.v = std::clamp(static_cast<double>(hv["v"]), 0.05, 0.95);
            h.radiusM = std::clamp(static_cast<double>(hv["radiusM"]), 0.004, 0.4);
            spec.holes.push_back(h);
        }
    }
    if (v.hasProperty("ribs") && v["ribs"].isArray()) {
        spec.ribs.clear();
        const auto* arr = v["ribs"].getArray();
        for (int i = 0; i < arr->size() && i < 12; ++i) {
            const auto& rv = arr->getReference(i);
            if (!rv.isObject()) continue;
            ff::RibSpec r;
            r.uStart = std::clamp(static_cast<double>(rv["uStart"]), 0.02, 0.98);
            r.vStart = std::clamp(static_cast<double>(rv["vStart"]), 0.02, 0.98);
            r.uEnd = std::clamp(static_cast<double>(rv["uEnd"]), 0.02, 0.98);
            r.vEnd = std::clamp(static_cast<double>(rv["vEnd"]), 0.02, 0.98);
            r.width = rv.hasProperty("width") ? std::clamp(static_cast<double>(rv["width"]), 0.002, 0.06) : 0.014;
            r.height = rv.hasProperty("height") ? std::clamp(static_cast<double>(rv["height"]), 0.002, 0.06) : spec.ribHeightM;
            spec.ribs.push_back(r);
        }
    }
    if (v.hasProperty("support") && v["support"].isObject()) {
        const auto& sv = v["support"];
        if (sv.hasProperty("mode")) {
            spec.support.mode = static_cast<ff::SupportMode>(std::clamp(static_cast<int>(sv["mode"]), 0, 2));
        }
        if (sv.hasProperty("points") && sv["points"].isArray()) {
            spec.support.points.clear();
            const auto* arr = sv["points"].getArray();
            for (int i = 0; i < arr->size() && i < 6; ++i) {
                const auto& pv = arr->getReference(i);
                if (!pv.isObject()) continue;
                ff::ClampPoint cp;
                cp.u = std::clamp(static_cast<double>(pv["u"]), 0.02, 0.98);
                cp.v = std::clamp(static_cast<double>(pv["v"]), 0.02, 0.98);
                cp.radiusM = pv.hasProperty("radiusM") ? std::clamp(static_cast<double>(pv["radiusM"]), 0.005, 0.15) : 0.025;
                spec.support.points.push_back(cp);
            }
        }
    }
    return spec;
}

juce::var FormantForgeProcessor::getFactoryPresetsVar() const {
    auto presets = ff::getFactoryPresets();
    juce::Array<juce::var> arr;
    for (const auto& p : presets) {
        auto* specObj = new juce::DynamicObject();
        specObj->setProperty("presetId", p.id);
        specObj->setProperty("bodyType", static_cast<int>(p.spec.bodyType));
        specObj->setProperty("boundary", static_cast<int>(p.spec.boundary));
        specObj->setProperty("lengthM", p.spec.lengthM);
        specObj->setProperty("widthM", p.spec.widthM);
        specObj->setProperty("thicknessM", p.spec.thicknessM);
        specObj->setProperty("archHeightM", p.spec.archHeightM);
        specObj->setProperty("undercutDepth", p.spec.undercutDepth);
        specObj->setProperty("waistCurve", p.spec.waistCurve);
        specObj->setProperty("edgeTaperRatio", p.spec.edgeTaperRatio);
        specObj->setProperty("micDistanceRatio", p.spec.micDistanceRatio);
        specObj->setProperty("micAngleDeg", p.spec.micAngleDeg);
        specObj->setProperty("micHeightRatio", p.spec.micHeightRatio);
        specObj->setProperty("ribCount", p.spec.ribCount);
        specObj->setProperty("ribStiffnessScale", p.spec.ribStiffnessScale);
        specObj->setProperty("ribHeightM", p.spec.ribHeightM);
        specObj->setProperty("materialId", static_cast<int>(p.spec.material.id));
        specObj->setProperty("youngsModulusGPa", p.spec.material.youngsModulusPa / 1e9);
        specObj->setProperty("anisotropyRatio", p.spec.material.transverseRatio);
        specObj->setProperty("poissonRatio", p.spec.material.poissonRatio);
        specObj->setProperty("densityKgM3", p.spec.material.densityKgM3);
        specObj->setProperty("rayleighAlpha", p.spec.material.rayleighAlpha);
        specObj->setProperty("grainAngleDeg", p.spec.material.grainAngleDeg);
        specObj->setProperty("cavityEnabled", p.spec.cavity.enabled);
        specObj->setProperty("soundholeRadiusM", p.spec.cavity.soundholeRadiusM);
        specObj->setProperty("stringsEnabled", p.spec.stringNetwork.enabled);
        specObj->setProperty("stringCount", p.spec.stringNetwork.numDisplayStrings);
        specObj->setProperty("stringMaterial", p.spec.stringNetwork.stringMaterial);
        specObj->setProperty("stringGaugeMm", p.spec.stringNetwork.stringGaugeMm);
        specObj->setProperty("stringTensionN", p.spec.stringNetwork.stringTensionN);
        specObj->setProperty("bridgeU", p.spec.stringNetwork.bridgeU);
        specObj->setProperty("bridgeV", p.spec.stringNetwork.bridgeV);

        auto* synthObj = new juce::DynamicObject();
        synthObj->setProperty("excitation", static_cast<int>(p.synth.excitation));
        synthObj->setProperty("pitchTracked", p.synth.pitchTracked);
        synthObj->setProperty("strikeU", p.synth.strikeU);
        synthObj->setProperty("strikeV", p.synth.strikeV);
        synthObj->setProperty("hammerHardness", p.synth.hammerHardness);
        synthObj->setProperty("dampingScale", p.synth.dampingScale);
        synthObj->setProperty("brightness", p.synth.brightness);
        synthObj->setProperty("stringMix", p.synth.stringMix);
        synthObj->setProperty("inharmonicity", p.synth.stringInharmonicity);
        synthObj->setProperty("unisonDetune", p.synth.unisonDetune);
        synthObj->setProperty("nonlinearity", p.synth.nonlinearity);
        synthObj->setProperty("stereoWidth", p.synth.stereoWidth);
        synthObj->setProperty("masterGain", p.synth.masterGain);
        synthObj->setProperty("rollRate", p.synth.rollRate);
        synthObj->setProperty("roomType", p.synth.roomType);
        synthObj->setProperty("roomMix", p.synth.roomMix);
        synthObj->setProperty("roomSize", p.synth.roomSize);
        synthObj->setProperty("playMode", p.synth.playMode);
        synthObj->setProperty("samplerRoot", p.synth.samplerRoot);
        synthObj->setProperty("samplerAttack", p.synth.samplerAttack);
        synthObj->setProperty("samplerRelease", p.synth.samplerRelease);
        synthObj->setProperty("samplerLoop", p.synth.samplerLoop);
        synthObj->setProperty("strikeAngle", p.synth.strikeAngle);
        synthObj->setProperty("surfaceTexture", p.synth.surfaceTexture);
        synthObj->setProperty("fxMix", p.synth.fxMix);
        synthObj->setProperty("fxInputGain", p.synth.fxInputGain);
        synthObj->setProperty("fxInputHpf", p.synth.fxInputHpf);
        synthObj->setProperty("physicsMode", p.synth.physicsMode);

        auto* item = new juce::DynamicObject();
        item->setProperty("id", p.id);
        item->setProperty("slug", juce::String(p.slug));
        item->setProperty("name", juce::String(p.name));
        item->setProperty("spec", juce::var(specObj));
        item->setProperty("synth", juce::var(synthObj));
        arr.add(juce::var(item));
    }
    return juce::var(arr);
}

int FormantForgeProcessor::getNumPrograms() {
    return static_cast<int>(ff::getFactoryPresets().size());
}

const juce::String FormantForgeProcessor::getProgramName(int index) {
    return ff::getFactoryPresetByIndex(index).name;
}

void FormantForgeProcessor::setCurrentProgram(int index) {
    currentProgram_ = index;
    const auto preset = ff::getFactoryPresetByIndex(index);
    const auto& descs = ff::getParamDescriptors();
    for (const auto& d : descs) {
        if (auto* p = apvts_.getParameter(d.key)) {
            float val = d.defaultValue;
            switch (d.id) {
                case ff::ParamId::Excitation: val = static_cast<float>(preset.synth.excitation); break;
                case ff::ParamId::StrikeU: val = preset.synth.strikeU; break;
                case ff::ParamId::StrikeV: val = preset.synth.strikeV; break;
                case ff::ParamId::HammerHardness: val = preset.synth.hammerHardness; break;
                case ff::ParamId::Damping: val = preset.synth.dampingScale; break;
                case ff::ParamId::Brightness: val = preset.synth.brightness; break;
                case ff::ParamId::StringMix: val = preset.synth.stringMix; break;
                case ff::ParamId::Inharmonicity: val = preset.synth.stringInharmonicity; break;
                case ff::ParamId::UnisonDetune: val = preset.synth.unisonDetune; break;
                case ff::ParamId::Nonlinearity: val = preset.synth.nonlinearity; break;
                case ff::ParamId::StereoWidth: val = preset.synth.stereoWidth; break;
                case ff::ParamId::MasterGain: val = preset.synth.masterGain; break;
                case ff::ParamId::PitchTracked: val = preset.synth.pitchTracked ? 1.0f : 0.0f; break;
                case ff::ParamId::RollRate: val = preset.synth.rollRate; break;
                case ff::ParamId::RoomType: val = static_cast<float>(preset.synth.roomType); break;
                case ff::ParamId::RoomMix: val = preset.synth.roomMix; break;
                case ff::ParamId::RoomSize: val = preset.synth.roomSize; break;
                case ff::ParamId::PlayMode: val = static_cast<float>(preset.synth.playMode); break;
                case ff::ParamId::SamplerRoot: val = static_cast<float>(preset.synth.samplerRoot); break;
                case ff::ParamId::SamplerAttack: val = preset.synth.samplerAttack; break;
                case ff::ParamId::SamplerRelease: val = preset.synth.samplerRelease; break;
                case ff::ParamId::SamplerLoop: val = preset.synth.samplerLoop ? 1.0f : 0.0f; break;
                case ff::ParamId::StrikeAngle: val = preset.synth.strikeAngle; break;
                case ff::ParamId::SurfaceTexture: val = preset.synth.surfaceTexture; break;
                case ff::ParamId::FxMix: val = preset.synth.fxMix; break;
                case ff::ParamId::FxInputGain: val = preset.synth.fxInputGain; break;
                case ff::ParamId::FxInputHpf: val = preset.synth.fxInputHpf; break;
                case ff::ParamId::PhysicsMode: val = preset.synth.physicsMode ? 1.0f : 0.0f; break;
                default: break;
            }
            p->setValueNotifyingHost(p->convertTo0to1(val));
        }
    }
    requestSpecSolve(preset.spec);
}

void FormantForgeProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        state.setProperty("bodyType", static_cast<int>(activeSpec_.bodyType), nullptr);
        state.setProperty("boundary", static_cast<int>(activeSpec_.boundary), nullptr);
        state.setProperty("lengthM", activeSpec_.lengthM, nullptr);
        state.setProperty("widthM", activeSpec_.widthM, nullptr);
        state.setProperty("thicknessM", activeSpec_.thicknessM, nullptr);
        state.setProperty("archHeightM", activeSpec_.archHeightM, nullptr);
        state.setProperty("waistCurve", activeSpec_.waistCurve, nullptr);
        state.setProperty("edgeTaperRatio", activeSpec_.edgeTaperRatio, nullptr);
        state.setProperty("micDistanceRatio", activeSpec_.micDistanceRatio, nullptr);
        state.setProperty("micAngleDeg", activeSpec_.micAngleDeg, nullptr);
        state.setProperty("micHeightRatio", activeSpec_.micHeightRatio, nullptr);
        state.setProperty("bridgeU", activeSpec_.stringNetwork.bridgeU, nullptr);
        state.setProperty("bridgeV", activeSpec_.stringNetwork.bridgeV, nullptr);
        state.setProperty("ribCount", activeSpec_.ribCount, nullptr);
        state.setProperty("ribStiffnessScale", activeSpec_.ribStiffnessScale, nullptr);
        state.setProperty("materialId", static_cast<int>(activeSpec_.material.id), nullptr);
        state.setProperty("youngsModulusGPa", activeSpec_.material.youngsModulusPa / 1e9, nullptr);
        state.setProperty("anisotropyRatio", activeSpec_.material.transverseRatio, nullptr);
        state.setProperty("cavityEnabled", activeSpec_.cavity.enabled, nullptr);
        state.setProperty("stringsEnabled", activeSpec_.stringNetwork.enabled, nullptr);

        ff::FactoryPreset stateWrap;
        stateWrap.id = currentProgram_;
        stateWrap.name = activeSpec_.presetName;
        stateWrap.spec = activeSpec_;
        state.setProperty("workshopShapeJson", juce::String(ff::serializeInstrumentJson(stateWrap)), nullptr);
        if (compareSlotsJson_.isNotEmpty()) {
            state.setProperty("compareSlotsJson", compareSlotsJson_, nullptr);
        }
    }
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void FormantForgeProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts_.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xml);
        apvts_.replaceState(tree);

        ff::InstrumentSpec spec = ff::getFactoryPresetByIndex(0).spec;
        if (tree.hasProperty("bodyType")) spec.bodyType = static_cast<ff::BodyGeneratorType>(static_cast<int>(tree["bodyType"]));
        if (tree.hasProperty("boundary")) spec.boundary = static_cast<ff::BoundaryCondition>(static_cast<int>(tree["boundary"]));
        if (tree.hasProperty("lengthM")) spec.lengthM = static_cast<double>(tree["lengthM"]);
        if (tree.hasProperty("widthM")) spec.widthM = static_cast<double>(tree["widthM"]);
        if (tree.hasProperty("thicknessM")) spec.thicknessM = static_cast<double>(tree["thicknessM"]);
        if (tree.hasProperty("archHeightM")) spec.archHeightM = static_cast<double>(tree["archHeightM"]);
        if (tree.hasProperty("waistCurve")) spec.waistCurve = static_cast<double>(tree["waistCurve"]);
        if (tree.hasProperty("edgeTaperRatio")) spec.edgeTaperRatio = static_cast<double>(tree["edgeTaperRatio"]);
        if (tree.hasProperty("micDistanceRatio")) spec.micDistanceRatio = static_cast<double>(tree["micDistanceRatio"]);
        if (tree.hasProperty("micAngleDeg")) spec.micAngleDeg = static_cast<double>(tree["micAngleDeg"]);
        if (tree.hasProperty("micHeightRatio")) spec.micHeightRatio = static_cast<double>(tree["micHeightRatio"]);
        if (tree.hasProperty("bridgeU")) spec.stringNetwork.bridgeU = static_cast<double>(tree["bridgeU"]);
        if (tree.hasProperty("bridgeV")) spec.stringNetwork.bridgeV = static_cast<double>(tree["bridgeV"]);
        if (tree.hasProperty("ribCount")) spec.ribCount = static_cast<int>(tree["ribCount"]);
        if (tree.hasProperty("ribStiffnessScale")) spec.ribStiffnessScale = static_cast<double>(tree["ribStiffnessScale"]);
        if (tree.hasProperty("materialId")) spec.material = ff::getMaterialPreset(static_cast<ff::MaterialId>(static_cast<int>(tree["materialId"])));
        if (tree.hasProperty("youngsModulusGPa")) spec.material.youngsModulusPa = static_cast<double>(tree["youngsModulusGPa"]) * 1e9;
        if (tree.hasProperty("anisotropyRatio")) spec.material.transverseRatio = static_cast<double>(tree["anisotropyRatio"]);
        if (tree.hasProperty("cavityEnabled")) spec.cavity.enabled = static_cast<bool>(tree["cavityEnabled"]);
        if (tree.hasProperty("stringsEnabled")) spec.stringNetwork.enabled = static_cast<bool>(tree["stringsEnabled"]);
        if (tree.hasProperty("workshopShapeJson")) {
            ff::FactoryPreset parsed;
            std::string err;
            const std::string shapeStr = tree["workshopShapeJson"].toString().toStdString();
            if (!shapeStr.empty() && ff::parseInstrumentJson(shapeStr, parsed, err)) {
                spec = parsed.spec;
            }
        }
        {
            std::lock_guard<std::mutex> lock(uiStateMutex_);
            compareSlotsJson_ = tree.hasProperty("compareSlotsJson") ? tree["compareSlotsJson"].toString() : juce::String();
        }
        requestSpecSolve(spec);
    }
}

juce::AudioProcessorEditor* FormantForgeProcessor::createEditor() {
    return new FormantForgeEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new FormantForgeProcessor();
}
