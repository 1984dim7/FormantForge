#include "PluginProcessor.hpp"
#include "PluginEditor.hpp"
#include "LicenseManager.hpp"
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
    isLicensed_.store(ff::plugin::LicenseManager::getStatus().licensed, std::memory_order_release);
    const auto& descs = ff::getParamDescriptors();
    static_assert(static_cast<size_t>(ff::ParamId::Count) <= 64, "dirtyParamMask_ is 64-bit");
    for (size_t i = 0; i < descs.size(); ++i) {
        rawParamPtrs_[i] = apvts_.getRawParameterValue(descs[i].key);
        paramKeyToId_[juce::String(descs[i].key)] = static_cast<int>(i);
        apvts_.addParameterListener(descs[i].key, this);
    }

    auto preset0 = ff::getFactoryPresetByIndex(1); // Boot with Bronze Cathedral Bell (strings OFF by default)
    activeSpec_ = preset0.spec;
    latestRequestedSpec_ = preset0.spec;
    pendingSpec_ = preset0.spec;
    femDirty_ = true;

    femThread_ = std::thread([this]() { femWorkerLoop(); });
}

FormantForgeProcessor::~FormantForgeProcessor() {
    for (const auto& d : ff::getParamDescriptors()) {
        apvts_.removeParameterListener(d.key, this);
    }
    {
        std::lock_guard<std::mutex> lock(femMutex_);
        femQuit_ = true;
        femCv_.notify_all();
    }
    if (femThread_.joinable()) {
        femThread_.join();
    }
}

void FormantForgeProcessor::parameterChanged(const juce::String& parameterID, float) {
    if (uiParamWriteDepth_.load(std::memory_order_acquire) == 0) {
        const auto it = paramKeyToId_.find(parameterID);
        if (it != paramKeyToId_.end() && it->second >= 0 && it->second < 64) {
            dirtyParamMask_.fetch_or(1ULL << static_cast<unsigned>(it->second), std::memory_order_release);
        }
    }
}

void FormantForgeProcessor::refreshLicenseStatus(bool licensed) noexcept {
    isLicensed_.store(licensed || !ff::plugin::LicenseManager::isRequired(), std::memory_order_release);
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
            audioEngine_.audioSetSustainPedal(val >= 64);
            break;
        case 74: // MPE Slide / timbre -> excitation position
            audioEngine_.audioSetChannelSlide(midiExpr_.engineChannel(ch), static_cast<float>(val) / 127.0f);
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
    hostSampleRate_ = std::max(sampleRate, 8000.0);
    demoSampleCounter_ = 0;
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
            audioEngine_.audioNoteOn(msg.getNoteNumber(), msg.getFloatVelocity(), -1, engCh);
        } else if (msg.isNoteOff()) {
            audioEngine_.audioNoteOff(msg.getNoteNumber(), engCh);
        } else if (msg.isController()) {
            handleMidiController(msg);
        } else if (msg.isChannelPressure()) {
            audioEngine_.audioSetChannelPressure(engCh, static_cast<float>(msg.getChannelPressureValue()) / 127.0f);
        } else if (msg.isPitchWheel()) {
            // 14-bit wheel -> semitones: +-48 on MPE member channels, +-2 (or RPN 0) otherwise.
            const float norm = (static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            audioEngine_.audioSetChannelPitchBend(engCh, norm * midiExpr_.bendRangeSemis[static_cast<size_t>(midiCh)]);
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            audioEngine_.audioAllNotesOff();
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

    if (ff::plugin::LicenseManager::isRequired() && !isLicensed_.load(std::memory_order_relaxed)) {
        const uint64_t period = static_cast<uint64_t>(std::max(1.0, hostSampleRate_ * 30.0));
        const uint64_t muteLen = static_cast<uint64_t>(std::max(1.0, hostSampleRate_ * 1.5));
        const uint64_t fadeLen = static_cast<uint64_t>(std::max(1.0, hostSampleRate_ * 0.2));
        const uint64_t muteStart = period > muteLen ? (period - muteLen) : 0;
        for (int s = 0; s < numSamples; ++s) {
            const uint64_t pos = (demoSampleCounter_ + static_cast<uint64_t>(s)) % period;
            float g = 1.0f;
            if (pos >= muteStart) {
                const uint64_t into = pos - muteStart;
                if (into < fadeLen) {
                    g = 1.0f - static_cast<float>(into) / static_cast<float>(fadeLen);
                } else if (into >= muteLen - fadeLen) {
                    g = 1.0f - static_cast<float>(muteLen - into) / static_cast<float>(fadeLen);
                } else {
                    g = 0.0f;
                }
            }
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch) {
                buffer.getWritePointer(ch)[s] *= g;
            }
        }
        demoSampleCounter_ += static_cast<uint64_t>(numSamples);
    }
}

void FormantForgeProcessor::femWorkerLoop() {
    while (true) {
        ff::InstrumentSpec spec;
        bool custom = false;
        bool doSolve = false;
        bool doCapture = false;
        uint64_t solveReqId = 0;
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
                solveReqId = pendingSolveReqId_;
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
            std::string solveErr;
            if (custom && !meshBytes.empty()) {
                ok = ff::loadObjOrStlFromMemory(meshBytes.data(), meshBytes.size(),
                                                meshName.toStdString(), spec.lengthM, 7,
                                                spec.boundary, mesh, solveErr);
            } else {
                mesh = ff::buildParametricInstrumentMesh(spec);
            }

            if (ok && !mesh.vertices.empty()) {
                ff::ModalSnapshot snap = ff::SparseFemSolver::solve(mesh, spec);
                audioEngine_.loadModalSnapshot(mesh, snap, spec);

                juce::var payload = serializeSolutionVar(mesh, snap, spec, solveReqId);
                {
                    std::lock_guard<std::mutex> lock(uiStateMutex_);
                    activeSpec_ = spec;
                    solvedMeshPayload_ = std::move(payload);
                }
                solvedRevision_.fetch_add(1, std::memory_order_release);
            } else {
                auto* errObj = new juce::DynamicObject();
                errObj->setProperty("reqId", static_cast<double>(solveReqId));
                errObj->setProperty("error", juce::String(solveErr.empty() ? "Failed to build or load 3D mesh." : solveErr));
                {
                    std::lock_guard<std::mutex> lock(uiStateMutex_);
                    solvedMeshPayload_ = juce::var(errObj);
                }
                solvedRevision_.fetch_add(1, std::memory_order_release);
            }
        }

        if (doCapture) {
            const bool captured = audioEngine_.captureSweetSpot(capRoot, capVel) > 0;
            const auto& sb = audioEngine_.getPublishedSamplerBuffer();
            const bool valid = captured && sb.valid && sb.numFrames > 0;
            juce::MemoryBlock wav;
            if (valid) {
                const uint32_t frames = static_cast<uint32_t>(sb.numFrames);
                const uint32_t sampleRate = static_cast<uint32_t>(std::max(8000, static_cast<int>(std::lround(sb.sampleRate))));
                const uint32_t dataBytes = frames * 2u * 4u;

                juce::MemoryOutputStream out;
                out.write("RIFF", 4);
                out.writeInt(static_cast<int>(36u + dataBytes));
                out.write("WAVE", 4);
                out.write("fmt ", 4);
                out.writeInt(16);
                out.writeShort(3);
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
                wav = out.getMemoryBlock();
            }
            {
                std::lock_guard<std::mutex> lock(samplerExportMutex_);
                capturedWavCache_ = std::move(wav);
                capturedValidCache_ = valid;
                capturedFramesCache_ = valid ? sb.numFrames : 0;
                capturedSampleRateCache_ = valid ? sb.sampleRate : 48000.0;
                lastCaptureRootNote_ = capRoot;
                lastCaptureVelocity_ = capVel;
            }
            auto* obj = new juce::DynamicObject();
            obj->setProperty("ok", valid);
            obj->setProperty("frames", valid ? sb.numFrames : 0);
            obj->setProperty("sampleRate", static_cast<double>(valid ? sb.sampleRate : 48000.0));
            obj->setProperty("rootNote", valid ? sb.rootNote : capRoot);
            obj->setProperty("durationSec",
                             (valid && sb.sampleRate > 0.0f)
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
    std::lock_guard<std::mutex> lock(samplerExportMutex_);
    return capturedWavCache_;
}

void FormantForgeProcessor::getCapturedMeta(bool& outValid, int& outFrames, double& outSampleRate) const {
    std::lock_guard<std::mutex> lock(samplerExportMutex_);
    outValid = capturedValidCache_;
    outFrames = capturedFramesCache_;
    outSampleRate = capturedSampleRateCache_;
}

void FormantForgeProcessor::requestSpecSolve(const ff::InstrumentSpec& spec, uint64_t reqId) {
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        latestRequestedSpec_ = spec;
        savedIsCustomMesh_ = false;
        savedCustomMeshBytes_.clear();
        savedCustomMeshName_.clear();
    }
    std::lock_guard<std::mutex> lock(femMutex_);
    pendingSpec_ = spec;
    pendingSolveReqId_ = reqId;
    hasCustomMesh_ = false;
    femDirty_ = true;
    femCv_.notify_one();
}

void FormantForgeProcessor::requestCustomMeshSolve(std::vector<uint8_t> bytes,
                                                   const juce::String& filename,
                                                   const ff::InstrumentSpec& spec,
                                                   uint64_t reqId) {
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        latestRequestedSpec_ = spec;
        savedIsCustomMesh_ = !bytes.empty();
        savedCustomMeshBytes_ = bytes;
        savedCustomMeshName_ = filename;
    }
    std::lock_guard<std::mutex> lock(femMutex_);
    pendingSpec_ = spec;
    pendingSolveReqId_ = reqId;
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
        struct UiWriteScope {
            std::atomic<int>& depth;
            explicit UiWriteScope(std::atomic<int>& d) : depth(d) {
                depth.fetch_add(1, std::memory_order_acq_rel);
            }
            ~UiWriteScope() {
                depth.fetch_sub(1, std::memory_order_acq_rel);
            }
        } guard{uiParamWriteDepth_};
        const float norm = param->convertTo0to1(value);
        param->setValueNotifyingHost(norm);
    }
}

void FormantForgeProcessor::beginParamGesture(int paramId) {
    const auto& descs = ff::getParamDescriptors();
    if (paramId < 0 || paramId >= static_cast<int>(descs.size())) return;
    if (auto* param = apvts_.getParameter(descs[static_cast<size_t>(paramId)].key)) {
        param->beginChangeGesture();
    }
}

void FormantForgeProcessor::endParamGesture(int paramId) {
    const auto& descs = ff::getParamDescriptors();
    if (paramId < 0 || paramId >= static_cast<int>(descs.size())) return;
    if (auto* param = apvts_.getParameter(descs[static_cast<size_t>(paramId)].key)) {
        param->endChangeGesture();
    }
}

juce::var FormantForgeProcessor::getAllParamsVar() const {
    auto* obj = new juce::DynamicObject();
    const auto& descs = ff::getParamDescriptors();
    for (size_t i = 0; i < descs.size(); ++i) {
        if (rawParamPtrs_[i] != nullptr) {
            const float val = rawParamPtrs_[i]->load(std::memory_order_relaxed);
            if (descs[i].isBoolean) {
                obj->setProperty(descs[i].key, val >= 0.5f);
            } else {
                obj->setProperty(descs[i].key, val);
            }
        }
    }
    return juce::var(obj);
}

juce::var FormantForgeProcessor::consumeDirtyParamsVar() {
    const uint64_t mask = dirtyParamMask_.exchange(0ULL, std::memory_order_acq_rel);
    if (mask == 0ULL) return {};
    auto* obj = new juce::DynamicObject();
    const auto& descs = ff::getParamDescriptors();
    for (size_t i = 0; i < descs.size() && i < 64; ++i) {
        if ((mask & (1ULL << static_cast<unsigned>(i))) != 0ULL && rawParamPtrs_[i] != nullptr) {
            const float val = rawParamPtrs_[i]->load(std::memory_order_relaxed);
            if (descs[i].isBoolean) {
                obj->setProperty(descs[i].key, val >= 0.5f);
            } else {
                obj->setProperty(descs[i].key, val);
            }
        }
    }
    return juce::var(obj);
}

juce::var FormantForgeProcessor::getLatestSpecVar() const {
    ff::FactoryPreset wrap;
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        wrap.id = currentProgram_;
        wrap.name = latestRequestedSpec_.presetName;
        wrap.spec = latestRequestedSpec_;
    }
    const juce::var parsed = juce::JSON::parse(juce::String(ff::serializeInstrumentJson(wrap)));
    return parsed.isObject() ? parsed["spec"] : juce::var();
}

bool FormantForgeProcessor::copyLatestHostSpecIfNewer(uint64_t& inOutRevision, juce::var& outSpecVar) const {
    const uint64_t rev = hostSpecRevision_.load(std::memory_order_acquire);
    if (rev == inOutRevision || rev == 0) return false;
    outSpecVar = getLatestSpecVar();
    inOutRevision = rev;
    return outSpecVar.isObject();
}

void FormantForgeProcessor::setCompareSlotsJson(const juce::String& json) {
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    compareSlotsJson_ = json;
}

juce::String FormantForgeProcessor::getCompareSlotsJson() const {
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    return compareSlotsJson_;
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
                                                      const ff::InstrumentSpec& spec,
                                                      uint64_t reqId) {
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
    obj->setProperty("boundary", static_cast<int>(spec.boundary));
    obj->setProperty("presetName", juce::String(spec.presetName));
    obj->setProperty("reqId", static_cast<double>(reqId));
    obj->setProperty("stringMaterial", spec.stringNetwork.stringMaterial);
    obj->setProperty("stringGaugeMm", spec.stringNetwork.stringGaugeMm);
    return juce::var(obj);
}

ff::InstrumentSpec FormantForgeProcessor::parseSpecVar(const juce::var& v, const ff::InstrumentSpec& fallback) {
    if (!v.isObject()) return fallback;
    const std::string jsonStr = juce::JSON::toString(v).toStdString();
    return ff::parseFlatSpecJson(jsonStr, fallback);
}

juce::var FormantForgeProcessor::getFactoryPresetsVar() const {
    auto presets = ff::getFactoryPresets();
    juce::Array<juce::var> arr;
    arr.ensureStorageAllocated(static_cast<int>(presets.size()));
    for (const auto& p : presets) {
        const juce::var item = juce::JSON::parse(juce::String(ff::serializeInstrumentJson(p)));
        if (item.isObject()) arr.add(item);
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
                case ff::ParamId::RoomDecay: val = preset.synth.roomDecay; break;
                case ff::ParamId::PlayMode: val = static_cast<float>(preset.synth.playMode); break;
                case ff::ParamId::SamplerRoot: val = static_cast<float>(preset.synth.samplerRoot); break;
                case ff::ParamId::SamplerAttack: val = preset.synth.samplerAttack; break;
                case ff::ParamId::SamplerRelease: val = preset.synth.samplerRelease; break;
                case ff::ParamId::SamplerLoop: val = preset.synth.samplerLoop ? 1.0f : 0.0f; break;
                case ff::ParamId::StrikeAngle: val = preset.synth.strikeAngle; break;
                case ff::ParamId::StrikeAzimuth: val = preset.synth.strikeAzimuth; break;
                case ff::ParamId::SurfaceTexture: val = preset.synth.surfaceTexture; break;
                case ff::ParamId::HandDamping: val = preset.synth.handDamping; break;
                case ff::ParamId::FxMix: val = preset.synth.fxMix; break;
                case ff::ParamId::FxInputGain: val = preset.synth.fxInputGain; break;
                case ff::ParamId::FxInputHpf: val = preset.synth.fxInputHpf; break;
                case ff::ParamId::PhysicsMode: val = preset.synth.physicsMode ? 1.0f : 0.0f; break;
                case ff::ParamId::Count:
                default: break;
            }
            p->setValueNotifyingHost(p->convertTo0to1(val));
        }
    }
    requestSpecSolve(preset.spec);
    dirtyParamMask_.fetch_or((1ULL << descs.size()) - 1ULL, std::memory_order_release);
    hostSpecRevision_.fetch_add(1, std::memory_order_release);
}

void FormantForgeProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        const auto& spec = latestRequestedSpec_;
        state.setProperty("bodyType", static_cast<int>(spec.bodyType), nullptr);
        state.setProperty("boundary", static_cast<int>(spec.boundary), nullptr);
        state.setProperty("lengthM", spec.lengthM, nullptr);
        state.setProperty("widthM", spec.widthM, nullptr);
        state.setProperty("thicknessM", spec.thicknessM, nullptr);
        state.setProperty("archHeightM", spec.archHeightM, nullptr);
        state.setProperty("waistCurve", spec.waistCurve, nullptr);
        state.setProperty("edgeTaperRatio", spec.edgeTaperRatio, nullptr);
        state.setProperty("micDistanceRatio", spec.micDistanceRatio, nullptr);
        state.setProperty("micAngleDeg", spec.micAngleDeg, nullptr);
        state.setProperty("micHeightRatio", spec.micHeightRatio, nullptr);
        state.setProperty("bridgeU", spec.stringNetwork.bridgeU, nullptr);
        state.setProperty("bridgeV", spec.stringNetwork.bridgeV, nullptr);
        state.setProperty("ribCount", spec.ribCount, nullptr);
        state.setProperty("ribStiffnessScale", spec.ribStiffnessScale, nullptr);
        state.setProperty("materialId", static_cast<int>(spec.material.id), nullptr);
        state.setProperty("youngsModulusGPa", spec.material.youngsModulusPa / 1e9, nullptr);
        state.setProperty("anisotropyRatio", spec.material.transverseRatio, nullptr);
        state.setProperty("cavityEnabled", spec.cavity.enabled, nullptr);
        state.setProperty("stringsEnabled", spec.stringNetwork.enabled, nullptr);

        ff::FactoryPreset stateWrap;
        stateWrap.id = currentProgram_;
        stateWrap.name = spec.presetName;
        stateWrap.spec = spec;
        state.setProperty("workshopShapeJson", juce::String(ff::serializeInstrumentJson(stateWrap)), nullptr);
        if (compareSlotsJson_.isNotEmpty()) {
            state.setProperty("compareSlotsJson", compareSlotsJson_, nullptr);
        }
        if (savedIsCustomMesh_ && !savedCustomMeshBytes_.empty()) {
            state.setProperty("customMeshBase64",
                              juce::Base64::toBase64(savedCustomMeshBytes_.data(), savedCustomMeshBytes_.size()),
                              nullptr);
            state.setProperty("customMeshName", savedCustomMeshName_, nullptr);
        }
    }
    {
        std::lock_guard<std::mutex> lock(samplerExportMutex_);
        if (capturedValidCache_) {
            state.setProperty("hasCapturedSampler", true, nullptr);
            state.setProperty("captureRootNote", lastCaptureRootNote_, nullptr);
            state.setProperty("captureVelocity", static_cast<double>(lastCaptureVelocity_), nullptr);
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
        bool restoredCustom = false;
        if (tree.hasProperty("customMeshBase64")) {
            const juce::String b64 = tree["customMeshBase64"].toString();
            const juce::String fname = tree.hasProperty("customMeshName") ? tree["customMeshName"].toString() : juce::String("custom.obj");
            juce::MemoryBlock decoded;
            juce::MemoryOutputStream mos(decoded, false);
            if (b64.isNotEmpty() && juce::Base64::convertFromBase64(mos, b64) && decoded.getSize() > 0) {
                const auto* ptr = static_cast<const uint8_t*>(decoded.getData());
                std::vector<uint8_t> bytes(ptr, ptr + decoded.getSize());
                requestCustomMeshSolve(std::move(bytes), fname, spec);
                restoredCustom = true;
            }
        }
        if (!restoredCustom) {
            requestSpecSolve(spec);
        }
        if (tree.hasProperty("hasCapturedSampler") && static_cast<bool>(tree["hasCapturedSampler"])) {
            const int capRoot = tree.hasProperty("captureRootNote") ? static_cast<int>(tree["captureRootNote"]) : 60;
            const float capVel = tree.hasProperty("captureVelocity") ? static_cast<float>(static_cast<double>(tree["captureVelocity"])) : 0.92f;
            requestCaptureSweetSpot(capRoot, capVel);
        }
        dirtyParamMask_.fetch_or((1ULL << ff::getParamDescriptors().size()) - 1ULL, std::memory_order_release);
        hostSpecRevision_.fetch_add(1, std::memory_order_release);
    }
}

juce::AudioProcessorEditor* FormantForgeProcessor::createEditor() {
    return new FormantForgeEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new FormantForgeProcessor();
}
