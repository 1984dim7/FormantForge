#include "formant/dsp/AudioEngine.hpp"
#include "formant/common/Types.hpp"
#include <algorithm>
#include <cmath>

namespace ff::dsp {

namespace {
constexpr int kBridgeModes = 8;
// Scales the normalised sum of (im * bridgeGain) before the tanh soft clip.
constexpr float kBridgeVelGain = 3.0f;
constexpr float kMaxBendSemitones = 48.0f; // MPE standard member-channel range
constexpr float kPressureFloor = 0.1f;     // pressure 0 -> 10 % of the note velocity
inline int clampChannel(int c) noexcept { return (c < 0 || c >= kNumExprChannels) ? 0 : c; }
} // namespace

void packModalBankData(const MeshData& mesh,
                       const ModalSnapshot& snapshot,
                       const InstrumentSpec& spec,
                       ModalBankData& outBank) {
    outBank.numModes = std::min(static_cast<int>(snapshot.modes.size()), kMaxModes);
    outBank.numVertices = std::min(static_cast<int>(mesh.vertices.size()), kMaxMeshVertices);

    if (outBank.numModes <= 0 || outBank.numVertices <= 0) {
        outBank.numModes = 0;
        outBank.numVertices = 0;
        outBank.numSpatialSlots = 0;
        return;
    }

    // Determine spatial slots (direct 1:1 if <= kMaxSpatialSlots, else stride downsample)
    const int nv = outBank.numVertices;
    const int nSlots = std::min(nv, kMaxSpatialSlots);
    outBank.numSpatialSlots = nSlots;

    std::array<int, kMaxSpatialSlots> slotToVertex{};
    for (int s = 0; s < nSlots; ++s) {
        int v = (nSlots == nv) ? s : static_cast<int>((static_cast<int64_t>(s) * nv) / nSlots);
        slotToVertex[static_cast<size_t>(s)] = std::clamp(v, 0, nv - 1);
    }

    for (int v = 0; v < nv; ++v) {
        int s = (nSlots == nv) ? v : static_cast<int>((static_cast<int64_t>(v) * nSlots) / nv);
        outBank.vertexToSlot[static_cast<size_t>(v)] = static_cast<uint16_t>(std::clamp(s, 0, nSlots - 1));
    }

    // Build 16x16 UV grid -> nearest spatial slot lookup for continuous (strikeU, strikeV)
    for (int gy = 0; gy < kUvGridSize; ++gy) {
        float tv = static_cast<float>(gy) / static_cast<float>(kUvGridSize - 1);
        for (int gx = 0; gx < kUvGridSize; ++gx) {
            float tu = static_cast<float>(gx) / static_cast<float>(kUvGridSize - 1);
            int bestSlot = 0;
            float bestD2 = 1e9f;
            for (int s = 0; s < nSlots; ++s) {
                int v = slotToVertex[static_cast<size_t>(s)];
                if (v < static_cast<int>(mesh.uvCoords.size())) {
                    float du = mesh.uvCoords[static_cast<size_t>(v)][0] - tu;
                    float dv = mesh.uvCoords[static_cast<size_t>(v)][1] - tv;
                    float d2 = du * du + dv * dv;
                    if (d2 < bestD2) {
                        bestD2 = d2;
                        bestSlot = s;
                    }
                }
            }
            outBank.uvGridToSlot[static_cast<size_t>(gy * kUvGridSize + gx)] = static_cast<uint16_t>(bestSlot);
        }
    }

    int bridgeVert = mesh.findNearestVertex(spec.stringNetwork.bridgeU, spec.stringNetwork.bridgeV);
    outBank.bridgeSlot = outBank.vertexToSlot[static_cast<size_t>(std::clamp(bridgeVert, 0, nv - 1))];

    double freqSum = 0.0;
    int femCount = 0;
    for (int m = 0; m < outBank.numModes; ++m) {
        const auto& mode = snapshot.modes[static_cast<size_t>(m)];
        outBank.freqHz[static_cast<size_t>(m)] = static_cast<float>(mode.frequencyHz);
        outBank.dampingRate[static_cast<size_t>(m)] = static_cast<float>(mode.dampingRate);
        outBank.leftGain[static_cast<size_t>(m)] = mode.leftGain;
        outBank.rightGain[static_cast<size_t>(m)] = mode.rightGain;

        float bGain = 0.25f;
        if (bridgeVert < static_cast<int>(mode.vertexNormalDisp.size())) {
            bGain = mode.vertexNormalDisp[static_cast<size_t>(bridgeVert)];
        }
        outBank.bridgeGain[static_cast<size_t>(m)] = bGain;

        if (!mode.isStatisticalTail && !mode.isCavityMode && femCount < 6) {
            freqSum += mode.frequencyHz;
            femCount++;
        }

        for (int s = 0; s < nSlots; ++s) {
            int v = slotToVertex[static_cast<size_t>(s)];
            float disp = 0.0f;
            if (v < static_cast<int>(mode.vertexNormalDisp.size())) {
                disp = mode.vertexNormalDisp[static_cast<size_t>(v)];
            }
            outBank.spatialGains[static_cast<size_t>(s) * kMaxModes + static_cast<size_t>(m)] = disp;
        }
    }

    outBank.meanFreqHz = (femCount > 0) ? (freqSum / static_cast<double>(femCount)) : 220.0;
    if (outBank.meanFreqHz < 40.0) outBank.meanFreqHz = 220.0;
}

AudioEngine::AudioEngine() {
    for (int i = 0; i < kNumBankSlots; ++i) {
        bankSlots_[static_cast<size_t>(i)] = std::make_unique<ModalBankData>();
    }
    paramBuffers_[0] = SynthParams{};
    paramBuffers_[1] = SynthParams{};
    resetExpression();
}

void AudioEngine::resetExpression() noexcept {
    chanPressure_.fill(-1.0f);
    chanSlide_.fill(-1.0f);
    chanBend_.fill(0.0f);
}

float AudioEngine::quantiseSlide(float slide01) noexcept {
    if (!(slide01 >= 0.0f)) return -1.0f;
    const int gx = std::clamp(static_cast<int>(std::min(slide01, 1.0f) * (kUvGridSize - 1) + 0.5f), 0, kUvGridSize - 1);
    return static_cast<float>(gx) / static_cast<float>(kUvGridSize - 1);
}

// Per-voice expression: the voice's own channel overrides the global (channel 0) value.
void AudioEngine::resolveExpression(const Voice& v, float& pressure, float& slide, float& bend) const noexcept {
    float cp = -1.0f, cs = -1.0f, cb = 0.0f;
    if (v.midiChannel > 0) {
        if (v.latched) {
            cp = v.latchPressure; cs = v.latchSlide; cb = v.latchBend;
        } else {
            const size_t c = static_cast<size_t>(v.midiChannel);
            cp = chanPressure_[c]; cs = chanSlide_[c]; cb = chanBend_[c];
        }
    }
    pressure = (cp >= 0.0f) ? cp : (chanPressure_[0] >= 0.0f ? chanPressure_[0] : 1.0f);
    slide = (cs >= 0.0f) ? cs : chanSlide_[0];
    bend = std::clamp(cb + chanBend_[0], -kMaxBendSemitones, kMaxBendSemitones);
}

// Rotates every modal pole by the pitch ratio (radius kept => decay times unchanged in samples).
void AudioEngine::applyModalBend(Voice& v, float semitones) noexcept {
    v.modalBend = semitones;
    VoiceModalBank& m = v.modal;
    if (std::abs(semitones) < 1e-5f) {
        for (int k = 0; k < m.numModes; ++k) {
            m.cosRot[static_cast<size_t>(k)] = m.baseCos[static_cast<size_t>(k)];
            m.sinRot[static_cast<size_t>(k)] = m.baseSin[static_cast<size_t>(k)];
        }
        return;
    }
    const float ratio = std::exp2(semitones / 12.0f);
    const float maxTheta = 0.92f * 3.14159265f;
    for (int k = 0; k < m.numModes; ++k) {
        const size_t i = static_cast<size_t>(k);
        const float th = m.baseTheta[i] * ratio;
        if (th >= maxTheta) { // pushed past Nyquist: silence the pole
            m.cosRot[i] = 0.0f;
            m.sinRot[i] = 0.0f;
        } else {
            m.cosRot[i] = m.baseDecay[i] * std::cos(th);
            m.sinRot[i] = m.baseDecay[i] * std::sin(th);
        }
    }
}

void AudioEngine::retuneWaveguides(Voice& v) noexcept {
    const float ratio = std::exp2(v.bendSm / 12.0f);
    v.stringA.retune(ratio);
    v.stringB.retune(ratio);
    v.bore.retune(ratio);
    v.appliedBend = v.bendSm;
}

void AudioEngine::prepare(double sampleRate) noexcept {
    sampleRate_ = std::max(sampleRate, 8000.0);
    crossfadeTotal_ = std::max(64, static_cast<int>(0.012 * sampleRate_));
    crossfadeRemaining_ = 0;
    dcInL_ = dcOutL_ = dcInR_ = dcOutR_ = 0.0f;
    sharedBridgeVel_ = 0.0f;
    resetExpression();
    for (auto& v : voices_) {
        v.active = false;
        v.held = false;
        v.sustained = false;
        v.modal.clearState();
        v.stringA.reset();
        v.stringB.reset();
    }
}

ModalBankData& AudioEngine::acquireStagingSlot() noexcept {
    int pub = publishedBankSlot_.load(std::memory_order_acquire);
    for (int i = 0; i < kNumBankSlots; ++i) {
        if (i != pub && i != currentAudioSlot_) {
            stagingSlot_ = i;
            break;
        }
    }
    return *bankSlots_[static_cast<size_t>(stagingSlot_)];
}

void AudioEngine::commitStagingSlot() noexcept {
    publishedBankSlot_.store(stagingSlot_, std::memory_order_release);
}

void AudioEngine::loadModalSnapshot(const MeshData& mesh,
                                    const ModalSnapshot& snapshot,
                                    const InstrumentSpec& spec) noexcept {
    ModalBankData& slot = acquireStagingSlot();
    packModalBankData(mesh, snapshot, spec, slot);
    commitStagingSlot();
}

void AudioEngine::setSynthParams(const SynthParams& params) noexcept {
    int cur = publishedParamIdx_.load(std::memory_order_relaxed);
    int next = 1 - cur;
    paramBuffers_[static_cast<size_t>(next)] = params;
    publishedParamIdx_.store(next, std::memory_order_release);
}

SynthParams AudioEngine::getSynthParams() const noexcept {
    int idx = publishedParamIdx_.load(std::memory_order_acquire);
    return paramBuffers_[static_cast<size_t>(idx)];
}

void AudioEngine::noteOn(int midiNote, float velocity, int explicitVertexId, int midiChannel) noexcept {
    Event e;
    e.type = EventType::NoteOn;
    e.a = midiNote;
    e.b = explicitVertexId;
    e.channel = clampChannel(midiChannel);
    e.value = std::clamp(velocity, 0.02f, 1.0f);
    eventQueue_.push(e);
}

void AudioEngine::noteOff(int midiNote, int midiChannel) noexcept {
    Event e;
    e.type = EventType::NoteOff;
    e.a = midiNote;
    e.channel = clampChannel(midiChannel);
    eventQueue_.push(e);
}

void AudioEngine::setChannelPressure(int midiChannel, float pressure01) noexcept {
    Event e;
    e.type = EventType::ChannelPressure;
    e.channel = clampChannel(midiChannel);
    e.value = std::isfinite(pressure01) ? std::clamp(pressure01, 0.0f, 1.0f) : 0.0f;
    eventQueue_.push(e);
}

void AudioEngine::setChannelSlide(int midiChannel, float slide01) noexcept {
    Event e;
    e.type = EventType::ChannelSlide;
    e.channel = clampChannel(midiChannel);
    e.value = std::isfinite(slide01) ? std::clamp(slide01, 0.0f, 1.0f) : 0.5f;
    eventQueue_.push(e);
}

void AudioEngine::setChannelPitchBend(int midiChannel, float semitones) noexcept {
    Event e;
    e.type = EventType::ChannelPitchBend;
    e.channel = clampChannel(midiChannel);
    e.value = std::isfinite(semitones) ? std::clamp(semitones, -kMaxBendSemitones, kMaxBendSemitones) : 0.0f;
    eventQueue_.push(e);
}

void AudioEngine::strikeVertex(int vertexId, float velocity, int midiNote) noexcept {
    Event e;
    e.type = EventType::StrikeVertex;
    e.a = midiNote;
    e.b = vertexId;
    e.value = std::clamp(velocity, 0.05f, 1.0f);
    eventQueue_.push(e);
}

void AudioEngine::setSustainPedal(bool down) noexcept {
    Event e;
    e.type = EventType::Sustain;
    e.a = down ? 1 : 0;
    eventQueue_.push(e);
}

void AudioEngine::setPitchBend(float semitones) noexcept {
    Event e;
    e.type = EventType::PitchBend;
    e.value = semitones;
    eventQueue_.push(e);
}

void AudioEngine::allNotesOff() noexcept {
    Event e;
    e.type = EventType::AllNotesOff;
    eventQueue_.push(e);
}

void AudioEngine::drainEvents() noexcept {
    Event e;
    while (eventQueue_.pop(e)) {
        switch (e.type) {
            case EventType::NoteOn:
                handleNoteOn(e.a, e.value, e.b, false, e.channel);
                break;
            case EventType::NoteOff:
                handleNoteOff(e.a, e.channel);
                break;
            case EventType::StrikeVertex:
                handleNoteOn(e.a >= 0 ? e.a : 60, e.value, e.b, (e.a < 0));
                break;
            case EventType::Sustain:
                sustainDown_ = (e.a != 0);
                if (!sustainDown_) {
                    for (auto& v : voices_) {
                        if (v.active && !v.held) v.sustained = false;
                    }
                }
                break;
            case EventType::PitchBend:
                pitchBendSemitones_ = std::clamp(e.value, -12.0f, 12.0f);
                break;
            case EventType::ChannelPressure:
                chanPressure_[static_cast<size_t>(e.channel)] = e.value;
                break;
            case EventType::ChannelSlide:
                chanSlide_[static_cast<size_t>(e.channel)] = e.value;
                break;
            case EventType::ChannelPitchBend:
                chanBend_[static_cast<size_t>(e.channel)] = e.value;
                break;
            case EventType::AllNotesOff:
                resetExpression();
                sharedBridgeVel_ = 0.0f;
                for (auto& v : voices_) {
                    v.active = false;
                    v.held = false;
                    v.sustained = false;
                    v.modal.clearState();
                    v.stringA.reset();
                    v.stringB.reset();
                }
                break;
        }
    }
}

void AudioEngine::configureVoiceBank(Voice& v,
                                     const ModalBankData& bank,
                                     const SynthParams& p,
                                     double targetFreq) noexcept {
    double baseRef = std::max(bank.meanFreqHz, 40.0);
    double pitchScale = p.pitchTracked ? (targetFreq / baseRef) : 1.0;
    pitchScale = std::clamp(pitchScale, 0.15, 6.0);
    v.pitchScale = static_cast<float>(pitchScale);

    // Resolve spatial slot from explicit vertexId or continuous UV grid
    int slot = 0;
    if (v.strikeVertex >= 0 && v.strikeVertex < bank.numVertices) {
        slot = bank.vertexToSlot[static_cast<size_t>(v.strikeVertex)];
    } else {
        const float strikeU = (v.slideU >= 0.0f) ? v.slideU : p.strikeU; // CC74 slide overrides U
        int gx = std::clamp(static_cast<int>(strikeU * (kUvGridSize - 1) + 0.5f), 0, kUvGridSize - 1);
        int gy = std::clamp(static_cast<int>(p.strikeV * (kUvGridSize - 1) + 0.5f), 0, kUvGridSize - 1);
        slot = bank.uvGridToSlot[static_cast<size_t>(gy * kUvGridSize + gx)];
    }
    slot = std::clamp(slot, 0, std::max(bank.numSpatialSlots - 1, 0));

    const float* spatialRow = &bank.spatialGains[static_cast<size_t>(slot) * kMaxModes];
    double dt = 1.0 / sampleRate_;
    double nyquist = sampleRate_ * 0.46;
    double dampMult = std::clamp(static_cast<double>(p.dampingScale), 0.12, 4.0);
    double brightTilt = (static_cast<double>(p.brightness) - 0.5) * 2.0;

    double maxAbsG = 1e-6;
    int validCount = 0;
    for (int m = 0; m < bank.numModes && validCount < kMaxModes; ++m) {
        double f = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (f < 22.0 || f > nyquist) continue;
        double g = std::abs(static_cast<double>(spatialRow[m])) *
                   (std::abs(static_cast<double>(bank.leftGain[static_cast<size_t>(m)])) +
                    std::abs(static_cast<double>(bank.rightGain[static_cast<size_t>(m)])));
        maxAbsG = std::max(maxAbsG, g);
        validCount++;
    }
    double normGain = 0.075 / maxAbsG;

    v.bridgeW.fill(0.0f);
    float maxBridge = 1e-9f;
    for (int m = 0, cnt = 0; m < bank.numModes && cnt < kBridgeModes; ++m) {
        double f = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (f < 22.0 || f > nyquist) continue;
        maxBridge = std::max(maxBridge, std::abs(bank.bridgeGain[static_cast<size_t>(m)]));
        cnt++;
    }

    int outIdx = 0;
    for (int m = 0; m < bank.numModes && outIdx < kMaxModes; ++m) {
        double f = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (f < 22.0 || f > nyquist) continue;

        double omega = kTwoPi * f;
        double dRate = static_cast<double>(bank.dampingRate[static_cast<size_t>(m)]) *
                       dampMult * std::pow(pitchScale, 0.45);
        dRate = std::clamp(dRate, 0.14, omega * 0.25);

        double decay = std::exp(-dRate * dt);
        double c = decay * std::cos(omega * dt);
        double s = decay * std::sin(omega * dt);

        double freqRatio = std::max(f / std::max(targetFreq, 40.0), 0.25);
        double tilt = std::clamp(std::pow(freqRatio, 0.36 * brightTilt), 0.15, 3.5);
        double velScale = normGain * tilt / std::sqrt(std::max(f / 440.0, 0.35));

        double sp = static_cast<double>(spatialRow[m]);
        if (p.stringMix > 0.01f) {
            sp = sp * (1.0 - 0.5 * p.stringMix) +
                 static_cast<double>(bank.bridgeGain[static_cast<size_t>(m)]) * (0.5 * p.stringMix);
        }

        double gl = sp * static_cast<double>(bank.leftGain[static_cast<size_t>(m)]) * velScale;
        double gr = sp * static_cast<double>(bank.rightGain[static_cast<size_t>(m)]) * velScale;

        float mid = 0.5f * static_cast<float>(gl + gr);
        float side = 0.5f * static_cast<float>(gl - gr) * p.stereoWidth;
        float avgMag = 0.5f * (std::abs(static_cast<float>(gl)) + std::abs(static_cast<float>(gr)));
        float sign = (gl + gr) >= 0.0 ? 1.0f : -1.0f;

        if (outIdx < kBridgeModes) {
            v.bridgeW[static_cast<size_t>(outIdx)] = bank.bridgeGain[static_cast<size_t>(m)] / maxBridge;
        }

        v.modal.baseCos[static_cast<size_t>(outIdx)] = static_cast<float>(c);
        v.modal.baseSin[static_cast<size_t>(outIdx)] = static_cast<float>(s);
        v.modal.baseTheta[static_cast<size_t>(outIdx)] = static_cast<float>(omega * dt);
        v.modal.baseDecay[static_cast<size_t>(outIdx)] = static_cast<float>(decay);
        v.modal.cosRot[static_cast<size_t>(outIdx)] = static_cast<float>(c);
        v.modal.sinRot[static_cast<size_t>(outIdx)] = static_cast<float>(s);
        v.modal.excGain[static_cast<size_t>(outIdx)] = sign * std::max(avgMag, 1e-6f);

        float invExc = 1.0f / std::max(avgMag, 1e-6f);
        v.modal.outL[static_cast<size_t>(outIdx)] = (mid + side) * invExc * sign;
        v.modal.outR[static_cast<size_t>(outIdx)] = (mid - side) * invExc * sign;
        outIdx++;
    }

    v.modal.numModes = outIdx;
    int padded = (outIdx + 3) & ~3;
    for (int k = outIdx; k < padded && k < kMaxModes; ++k) {
        v.modal.baseCos[static_cast<size_t>(k)] = 0.0f;
        v.modal.baseSin[static_cast<size_t>(k)] = 0.0f;
        v.modal.cosRot[static_cast<size_t>(k)] = 0.0f;
        v.modal.sinRot[static_cast<size_t>(k)] = 0.0f;
        v.modal.excGain[static_cast<size_t>(k)] = 0.0f;
        v.modal.outL[static_cast<size_t>(k)] = 0.0f;
        v.modal.outR[static_cast<size_t>(k)] = 0.0f;
        v.modal.re[static_cast<size_t>(k)] = 0.0f;
        v.modal.im[static_cast<size_t>(k)] = 0.0f;
    }
    applyModalBend(v, v.modalBend); // re-apply live MPE pitch bend on top of the fresh base poles
}

void AudioEngine::handleNoteOn(int midiNote, float velocity, int explicitVertexId, bool forceFixedPitch,
                               int midiChannel) noexcept {
    const ModalBankData& bank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
    if (bank.numModes <= 0) return;

    // Steal inactive or lowest-energy oldest voice
    Voice* chosen = nullptr;
    for (auto& v : voices_) {
        if (!v.active) { chosen = &v; break; }
    }
    if (!chosen) {
        uint64_t oldest = UINT64_MAX;
        for (auto& v : voices_) {
            if (v.age < oldest) { oldest = v.age; chosen = &v; }
        }
    }
    if (!chosen) return;

    const SynthParams p = getSynthParams();
    SynthParams effP = p;
    if (forceFixedPitch) effP.pitchTracked = false;

    double targetFreq = 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0 + pitchBendSemitones_) / 12.0);

    chosen->active = true;
    chosen->held = !forceFixedPitch;
    chosen->sustained = sustainDown_;
    chosen->midiNote = midiNote;
    chosen->strikeVertex = explicitVertexId;
    chosen->velocity = velocity;
    chosen->age = ++voiceCounter_;
    chosen->energy = velocity;
    chosen->breathEnv = 0.0f;
    chosen->bowEnv = 0.0f;
    chosen->rollHand = 1; // first stroke was the lead hand; next re-trigger is the other hand
    chosen->rollTimer = (p.rollRate > HammerExciter::kRollThresholdHz) ? 1.0f / p.rollRate : 0.0f;
    chosen->bankSlotIndex = currentAudioSlot_;
    chosen->modal.clearState();

    // MPE: bind voice to its channel and start from that channel's current expression (no glide).
    chosen->midiChannel = clampChannel(midiChannel);
    chosen->latched = false;
    chosen->latchPressure = -1.0f;
    chosen->latchSlide = -1.0f;
    chosen->latchBend = 0.0f;
    {
        float pr = 1.0f, sl = -1.0f, bd = 0.0f;
        resolveExpression(*chosen, pr, sl, bd);
        chosen->pressureTarget = chosen->pressureSm = pr;
        chosen->bendTarget = chosen->bendSm = bd;
        chosen->modalBend = bd;
        chosen->appliedBend = 0.0f;
        chosen->slideU = (explicitVertexId < 0) ? quantiseSlide(sl) : -1.0f;
    }

    configureVoiceBank(*chosen, bank, effP, targetFreq);

    if (p.excitation == ExcitationType::Hammer) {
        chosen->hammer.trigger(velocity, p.hammerHardness, p.rollRate);
        chosen->pluckRemaining = 0.0f;
    } else if (p.excitation == ExcitationType::Pluck) {
        chosen->hammer.cancel();
        chosen->pluckRemaining = velocity * 1.55f;
        chosen->pluckDecay = 0.78f + 0.15f * (1.0f - p.hammerHardness);
    } else {
        chosen->hammer.cancel();
        chosen->pluckRemaining = 0.0f;
        chosen->bowEnv = 0.0f;
        chosen->breathEnv = 0.0f;
    }

    chosen->stringA.reset();
    chosen->stringB.reset();
    chosen->bore.reset();
    if (p.excitation == ExcitationType::AirJet || p.excitation == ExcitationType::SingleReed) {
        bool isReed = (p.excitation == ExcitationType::SingleReed);
        chosen->bore.configure(targetFreq, sampleRate_, isReed, p.dampingScale);
    } else if (p.stringMix > 0.001f) {
        double detuneRatio = std::pow(2.0, (p.unisonDetune * 6.5) / 1200.0);
        chosen->stringA.configure(targetFreq, sampleRate_, p.stringInharmonicity, p.dampingScale);
        chosen->stringB.configure(targetFreq * detuneRatio, sampleRate_, p.stringInharmonicity, p.dampingScale);
    }
    if (std::abs(chosen->bendSm) > 1e-6f) retuneWaveguides(*chosen);

    if (explicitVertexId >= 0) {
        lastStrikeVertex_ = explicitVertexId;
        strikeFlash_ = 1.0f;
    }
}

float AudioEngine::voiceStringEnergy(int midiNote) const noexcept {
    for (const auto& v : voices_) {
        if (v.active && v.midiNote == midiNote) {
            return v.stringA.loopEnergy() + v.stringB.loopEnergy();
        }
    }
    return 0.0f;
}

void AudioEngine::silenceVoice(int midiNote) noexcept {
    for (auto& v : voices_) {
        if (v.active && v.midiNote == midiNote) {
            v.modal.clearState();
            v.stringA.reset();
            v.stringB.reset();
            v.hammer.cancel();
            v.pluckRemaining = 0.0f;
        }
    }
}

void AudioEngine::handleNoteOff(int midiNote, int midiChannel) noexcept {
    for (auto& v : voices_) {
        if (!v.active || v.midiNote != midiNote) continue;
        if (midiChannel != 0 && v.midiChannel != 0 && v.midiChannel != midiChannel) continue;
        v.held = false;
        if (!sustainDown_) v.sustained = false;
        if (v.midiChannel > 0 && !v.latched) {
            // Freeze the per-channel expression for the release tail, then recycle the channel.
            const size_t c = static_cast<size_t>(v.midiChannel);
            v.latched = true;
            v.latchPressure = chanPressure_[c];
            v.latchSlide = chanSlide_[c];
            v.latchBend = chanBend_[c];
            bool channelBusy = false;
            for (const auto& o : voices_) {
                if (o.active && o.held && o.midiChannel == v.midiChannel) channelBusy = true;
            }
            if (!channelBusy) {
                chanPressure_[c] = -1.0f;
                chanSlide_[c] = -1.0f;
                chanBend_[c] = 0.0f;
            }
        }
    }
}

void AudioEngine::processBlock(float* outL, float* outR, int numFrames) noexcept {
    if (!outL || !outR || numFrames <= 0) return;

    // Check if FEM background worker published a new ModalBankData slot
    int latestSlot = publishedBankSlot_.load(std::memory_order_acquire);
    if (latestSlot != currentAudioSlot_) {
        currentAudioSlot_ = latestSlot;
        crossfadeRemaining_ = crossfadeTotal_;
        const ModalBankData& newBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
        const SynthParams curP = getSynthParams();
        for (auto& v : voices_) {
            if (v.active && newBank.numModes > 0) {
                double f = 440.0 * std::pow(2.0, (static_cast<double>(v.midiNote) - 69.0 + pitchBendSemitones_) / 12.0);
                configureVoiceBank(v, newBank, curP, f);
                v.bankSlotIndex = currentAudioSlot_;
            }
        }
    }

    drainEvents();

    const SynthParams p = getSynthParams();

    // MPE: resolve per-voice expression targets once per block; re-aim excitation position on CC74.
    const float pressK = 1.0f - std::exp(-1.0f / (0.004f * static_cast<float>(sampleRate_)));
    const float bendK = 1.0f - std::exp(-1.0f / (0.005f * static_cast<float>(sampleRate_)));
    {
        const ModalBankData& curBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
        for (auto& v : voices_) {
            if (!v.active || v.modal.numModes <= 0) continue;
            float pr = 1.0f, sl = -1.0f, bd = 0.0f;
            resolveExpression(v, pr, sl, bd);
            v.pressureTarget = pr;
            v.bendTarget = bd;
            if (v.strikeVertex < 0 && curBank.numModes > 0) {
                const float newU = quantiseSlide(sl);
                if (newU != v.slideU) {
                    v.slideU = newU;
                    const double f = 440.0 * std::pow(2.0, (static_cast<double>(v.midiNote) - 69.0 + pitchBendSemitones_) / 12.0);
                    configureVoiceBank(v, curBank, p, f);
                }
            }
        }
    }

    std::fill(outL, outL + numFrames, 0.0f);
    std::fill(outR, outR + numFrames, 0.0f);

    const double dt = 1.0 / sampleRate_;
    const float masterGain = std::clamp(p.masterGain, 0.0f, 2.0f);
    const float stringMix = std::clamp(p.stringMix, 0.0f, 1.0f);
    const float bodyDirectMix = 1.0f - 0.62f * stringMix;
    const float nonlin = std::clamp(p.nonlinearity, 0.0f, 1.0f);

    Voice* loudestVoice = nullptr;
    float maxVoiceEnergy = 0.0f;
    int activeCount = 0;

    std::array<float, kMaxVoices> voiceEnergyAccum{};
    // Previous-sample own bridge contribution per voice (excluded from its own injection so the
    // string->body->bridge->string self-loop cannot become regenerative).
    std::array<float, kMaxVoices> ownBridgePrev{};
    for (size_t i = 0; i < voices_.size(); ++i) ownBridgePrev[i] = voices_[i].ownBridge;
    for (auto& v : voices_) {
        if (v.active && v.modal.numModes > 0) activeCount++;
    }

    const bool isWind = (p.excitation == ExcitationType::AirJet || p.excitation == ExcitationType::SingleReed);
    const bool isReed = (p.excitation == ExcitationType::SingleReed);
    const float rollRateHz = std::clamp(std::isfinite(p.rollRate) ? p.rollRate : 0.0f, 0.0f, 18.0f);
    const bool rolling = rollRateHz > static_cast<float>(HammerExciter::kRollThresholdHz) &&
                         (p.excitation == ExcitationType::Hammer || p.excitation == ExcitationType::Pluck);

    // Sample-outer / voice-inner so every voice sees the previous sample's shared bridge velocity.
    for (int n = 0; n < numFrames; ++n) {
        float fadeGain = 1.0f;
        if (crossfadeRemaining_ > 0) {
            fadeGain = 1.0f - static_cast<float>(crossfadeRemaining_) / static_cast<float>(crossfadeTotal_);
            crossfadeRemaining_--;
        }

        const float bridgeVelPrev = sharedBridgeVel_;
        float bridgeAccum = 0.0f;
        std::array<float, kMaxVoices> ownNow{};

        for (size_t vi = 0; vi < voices_.size(); ++vi) {
            Voice& v = voices_[vi];
            if (!v.active || v.modal.numModes <= 0) continue;

            const bool damped = (!v.held && !v.sustained);

            v.pressureSm += (v.pressureTarget - v.pressureSm) * pressK;
            const float pressureGain = kPressureFloor + (1.0f - kPressureFloor) * std::clamp(v.pressureSm, 0.0f, 1.0f);
            if (v.bendSm != v.bendTarget) {
                v.bendSm += (v.bendTarget - v.bendSm) * bendK;
                if (std::abs(v.bendTarget - v.bendSm) < 1e-4f) v.bendSm = v.bendTarget;
                retuneWaveguides(v);
            }
            if (v.modalBend != v.bendSm && (n & 31) == 0) applyModalBend(v, v.bendSm);

            float force = 0.0f;
            float directStrL = 0.0f;
            float directStrR = 0.0f;
            float bodyInputForce = 0.0f;

            if (isWind) {
                float targetBreath = (v.held || v.sustained) ? v.velocity * pressureGain : 0.0f;
                v.breathEnv += (targetBreath - v.breathEnv) * (targetBreath > v.breathEnv ? 0.0045f : 0.0018f);

                // Deterministic lock-free xorshift32 noise in [-1, 1]
                v.noiseRng ^= v.noiseRng << 13;
                v.noiseRng ^= v.noiseRng >> 17;
                v.noiseRng ^= v.noiseRng << 5;
                float noise = (static_cast<float>(v.noiseRng & 0xFFFFu) / 32768.0f) - 1.0f;

                float wallFb = (v.modal.numModes > 0) ? (v.modal.im[0] * 0.015f * stringMix) : 0.0f;
                float boreOut = v.bore.processSample(isReed, v.breathEnv, p.hammerHardness, noise, wallFb);

                // Radiated air column + coupled 3D tube wall resonance
                bodyInputForce = boreOut * (0.20f + 0.45f * stringMix);
                directStrL = boreOut * (0.44f - 0.14f * stringMix);
                directStrR = boreOut * (0.44f - 0.14f * stringMix);
            } else {
                // Dual-mallet tremolo roll: re-trigger Hammer/Pluck at rollRate Hz while the note is held.
                if (rolling && v.held) {
                    v.rollTimer -= static_cast<float>(dt);
                    if (v.rollTimer <= 0.0f) {
                        v.noiseRng ^= v.noiseRng << 13;
                        v.noiseRng ^= v.noiseRng >> 17;
                        v.noiseRng ^= v.noiseRng << 5;
                        const float jitter = (static_cast<float>(v.noiseRng & 0xFFFFu) / 32768.0f) - 1.0f; // [-1,1]
                        v.rollHand ^= 1u;
                        // Left/right hands differ in strength; small random humanisation of level and timing.
                        const float handGain = (v.rollHand ? 0.80f : 0.95f) * (1.0f + 0.06f * jitter);
                        const float rollVel = std::clamp(v.velocity * handGain, 0.05f, 1.0f);
                        if (p.excitation == ExcitationType::Hammer) {
                            v.hammer.trigger(rollVel, p.hammerHardness, 0.0f);
                        } else {
                            v.pluckRemaining = rollVel * 1.55f;
                            v.pluckDecay = 0.78f + 0.15f * (1.0f - p.hammerHardness);
                        }
                        v.rollTimer = (1.0f / rollRateHz) * (1.0f + 0.07f * jitter);
                    }
                } else if (!rolling) {
                    v.rollTimer = 0.0f;
                }
                if (p.excitation == ExcitationType::Hammer) {
                    force = v.hammer.step(dt);
                } else if (p.excitation == ExcitationType::Pluck) {
                    if (v.pluckRemaining > 1e-5f) {
                        force = v.pluckRemaining;
                        v.pluckRemaining *= v.pluckDecay;
                    }
                } else {
                    float bodyVel = 0.0f;
                    int bowModes = std::min(v.modal.numModes, 4);
                    for (int bm = 0; bm < bowModes; ++bm) {
                        bodyVel += (v.modal.im[static_cast<size_t>(bm)] - v.modal.re[static_cast<size_t>(bm)]) * 24.0f;
                    }
                    // Deterministic rosin micro-texture kicks off stick-slip self-oscillation
                    float rosin = 0.04f * std::sin(static_cast<float>(n) * 0.37f + v.age * 1.1f);
                    force = computeBowForce(v.velocity * pressureGain, p.hammerHardness, bodyVel + rosin, v.bowEnv, v.held);
                }

                bodyInputForce = force * bodyDirectMix;

                if (stringMix > 0.001f) {
                    float bodyFb = (v.modal.numModes > 0) ? (v.modal.im[0] * 0.012f) : 0.0f;
                    // Passive scattering junction: shared bridge velocity (stringMix-weighted)
                    // is injected into every voice's string, giving sympathetic resonance.
                    const float sympVel = std::clamp(bridgeVelPrev - ownBridgePrev[vi], -1.0f, 1.0f) * stringMix;
                    float sA = v.stringA.processSample(force * 0.45f, bodyFb, damped, sympVel);
                    float sB = v.stringB.processSample(force * 0.45f, -bodyFb, damped, sympVel);
                    float bridgeForce = 0.5f * (sA + sB);

                    bodyInputForce += bridgeForce * stringMix * 0.25f;
                    directStrL = (0.64f * sA + 0.36f * sB) * stringMix * 0.20f;
                    directStrR = (0.36f * sA + 0.64f * sB) * stringMix * 0.20f;
                }
            }

            float ampSq = v.modal.im[0] * v.modal.im[0] + v.modal.re[0] * v.modal.re[0];
            float pitchShift = (nonlin > 0.001f) ? std::min(ampSq * nonlin * 0.06f, 0.015f) : 0.0f;

            float bL = 0.0f, bR = 0.0f;
            v.modal.stepSample(bodyInputForce, pitchShift, bL, bR, voiceEnergyAccum[vi]);

            const int nb = std::min(v.modal.numModes, kBridgeModes);
            float vAcc = 0.0f;
            for (int k = 0; k < nb; ++k) {
                vAcc += v.modal.im[static_cast<size_t>(k)] * v.bridgeW[static_cast<size_t>(k)];
            }
            bridgeAccum += vAcc;
            ownNow[vi] = vAcc * kBridgeVelGain;

            outL[n] += (bL + directStrL) * fadeGain;
            outR[n] += (bR + directStrR) * fadeGain;
        }

        float bv = std::tanh(bridgeAccum * kBridgeVelGain);
        sharedBridgeVel_ = std::isfinite(bv) ? bv : 0.0f;
        for (size_t i = 0; i < voices_.size(); ++i) {
            // own share of the tanh-bounded sum (linearised), bounded to [-1, 1]
            ownBridgePrev[i] = std::clamp(ownNow[i] * (1.0f - bv * bv), -1.0f, 1.0f);
        }
    }

    for (size_t vi = 0; vi < voices_.size(); ++vi) {
        voices_[vi].ownBridge = ownBridgePrev[vi];
    }

    for (size_t vi = 0; vi < voices_.size(); ++vi) {
        Voice& v = voices_[vi];
        if (!v.active || v.modal.numModes <= 0) continue;
        if (v.modalBend != v.bendSm) applyModalBend(v, v.bendSm);
        v.energy = voiceEnergyAccum[vi] / static_cast<float>(numFrames);
        if (v.energy > maxVoiceEnergy) {
            maxVoiceEnergy = v.energy;
            loudestVoice = &v;
        }
        if (!v.held && !v.sustained && !v.hammer.busy() && v.pluckRemaining < 1e-4f && v.breathEnv < 1e-4f && v.energy < 1e-9f) {
            v.active = false;
        }
    }

    // DC blocker (~12 Hz) + soft limiter + NaN guard + peak meter
    float blockPeak = 0.0f;
    const float dcR = 0.9982f;
    for (int n = 0; n < numFrames; ++n) {
        float lRaw = outL[n] * masterGain;
        float rRaw = outR[n] * masterGain;
        if (!std::isfinite(lRaw)) lRaw = 0.0f;
        if (!std::isfinite(rRaw)) rRaw = 0.0f;

        float lDc = lRaw - dcInL_ + dcR * dcOutL_;
        dcInL_ = lRaw;
        dcOutL_ = lDc;

        float rDc = rRaw - dcInR_ + dcR * dcOutR_;
        dcInR_ = rRaw;
        dcOutR_ = rDc;

        float l = 0.94f * std::tanh(lDc);
        float r = 0.94f * std::tanh(rDc);
        outL[n] = l;
        outR[n] = r;
        blockPeak = std::max(blockPeak, std::max(std::abs(l), std::abs(r)));
    }

    // Publish lock-free visual telemetry into inactive double-buffer slot
    int curVis = visPublishedIdx_.load(std::memory_order_relaxed);
    int writeVis = 1 - curVis;
    VisualTelemetry& vt = visBuffers_[static_cast<size_t>(writeVis)];
    vt.activeVoices = activeCount;
    vt.peakLevel = blockPeak;
    vt.lastStrikeVertex = lastStrikeVertex_;
    strikeFlash_ = std::max(0.0f, strikeFlash_ - 0.015f * (static_cast<float>(numFrames) / 128.0f));
    vt.strikeFlash = strikeFlash_;

    if (loudestVoice && loudestVoice->modal.numModes > 0) {
        int cnt = std::min(loudestVoice->modal.numModes, kVisualModeCount);
        vt.activeModeCount = cnt;
        for (int m = 0; m < cnt; ++m) {
            float re = loudestVoice->modal.re[static_cast<size_t>(m)];
            float im = loudestVoice->modal.im[static_cast<size_t>(m)];
            vt.modeEnergy[static_cast<size_t>(m)] = std::sqrt(re * re + im * im);
        }
        for (int m = cnt; m < kVisualModeCount; ++m) {
            vt.modeEnergy[static_cast<size_t>(m)] = 0.0f;
        }
    } else {
        vt.activeModeCount = 0;
        vt.modeEnergy.fill(0.0f);
    }
    visPublishedIdx_.store(writeVis, std::memory_order_release);
}

void AudioEngine::readVisualTelemetry(VisualTelemetry& out) const noexcept {
    int idx = visPublishedIdx_.load(std::memory_order_acquire);
    out = visBuffers_[static_cast<size_t>(idx)];
}

} // namespace ff::dsp
