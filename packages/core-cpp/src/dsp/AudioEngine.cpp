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

    // Build orthonormal tangent basis (n, t1, t2) and 1-ring neighbor list per spatial slot (zero dynamic alloc)
    std::array<Vec3, kMaxSpatialSlots> slotT1{};
    std::array<Vec3, kMaxSpatialSlots> slotT2{};
    std::array<std::array<int, 4>, kMaxSpatialSlots> slotNbr{};
    std::array<int, kMaxSpatialSlots> slotNbrCount{};
    std::array<int, kMaxMeshVertices> vertexToExactSlot{};
    vertexToExactSlot.fill(-1);

    for (int s = 0; s < nSlots; ++s) {
        int v = slotToVertex[static_cast<size_t>(s)];
        vertexToExactSlot[static_cast<size_t>(v)] = s;
        Vec3 n = (v < static_cast<int>(mesh.normals.size()))
            ? mesh.normals[static_cast<size_t>(v)].normalized()
            : Vec3{0.0, 1.0, 0.0};
        Vec3 ref = (std::abs(n.y) > 0.9) ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
        Vec3 t1 = ref.cross(n).normalized();
        Vec3 t2 = n.cross(t1).normalized();
        slotT1[static_cast<size_t>(s)] = t1;
        slotT2[static_cast<size_t>(s)] = t2;
    }

    auto pushNbr = [&](int s, int nbrVert) {
        if (s < 0 || s >= nSlots || nbrVert < 0 || nbrVert >= nv) return;
        int& cnt = slotNbrCount[static_cast<size_t>(s)];
        for (int i = 0; i < cnt; ++i) {
            if (slotNbr[static_cast<size_t>(s)][static_cast<size_t>(i)] == nbrVert) return;
        }
        if (cnt < 4) {
            slotNbr[static_cast<size_t>(s)][static_cast<size_t>(cnt++)] = nbrVert;
        }
    };
    for (const auto& st : mesh.surfaceTriangles) {
        for (int e = 0; e < 3; ++e) {
            int va = st.v[e];
            int vb = st.v[(e + 1) % 3];
            if (va >= 0 && va < nv && vb >= 0 && vb < nv) {
                if (vertexToExactSlot[static_cast<size_t>(va)] >= 0) {
                    pushNbr(vertexToExactSlot[static_cast<size_t>(va)], vb);
                }
                if (vertexToExactSlot[static_cast<size_t>(vb)] >= 0) {
                    pushNbr(vertexToExactSlot[static_cast<size_t>(vb)], va);
                }
            }
        }
    }

    const bool isThinShell = (mesh.topology == MeshTopologyKind::ThinShellAndRibs);
    outBank.surfaceRoughness = std::clamp(spec.material.roughness, 0.02f, 1.0f);
    outBank.surfaceHardness = static_cast<float>(std::clamp(
        (std::log10(std::max(spec.material.youngsModulusPa, 1.0e8)) - 8.5) / 3.0, 0.05, 1.0));
    outBank.bodyYoungsModulusPa = static_cast<float>(spec.material.youngsModulusPa);
    outBank.bodyPoissonRatio = static_cast<float>(spec.material.poissonRatio);
    outBank.isAxisymmetric = (spec.bodyType == BodyGeneratorType::RevolvedBell ||
                              spec.bodyType == BodyGeneratorType::LatheBody ||
                              spec.bodyType == BodyGeneratorType::TubularBore) ? 1 : 0;

    double freqSum = 0.0;
    int femCount = 0;
    float maxGlobalG = 1e-4f;
    float maxPhysG = 1e-6f;
    for (int m = 0; m < outBank.numModes; ++m) {
        const auto& mode = snapshot.modes[static_cast<size_t>(m)];
        outBank.freqHz[static_cast<size_t>(m)] = static_cast<float>(mode.frequencyHz);
        outBank.dampingRate[static_cast<size_t>(m)] = static_cast<float>(mode.dampingRate);
        outBank.leftGain[static_cast<size_t>(m)] = mode.leftGain;
        outBank.rightGain[static_cast<size_t>(m)] = mode.rightGain;
        const float eigScale = std::max(static_cast<float>(mode.eigenvectorScale), 1e-6f);
        outBank.eigenvectorScale[static_cast<size_t>(m)] = eigScale;
        const uint8_t flags = (mode.isCavityMode ? kModeFlagCavity : 0u) |
                              (mode.isStatisticalTail ? kModeFlagTail : 0u);
        outBank.modeFlags[static_cast<size_t>(m)] = flags;

        float bGain = 0.25f;
        if (bridgeVert < static_cast<int>(mode.vertexNormalDisp.size())) {
            bGain = mode.vertexNormalDisp[static_cast<size_t>(bridgeVert)];
        }
        outBank.bridgeGain[static_cast<size_t>(m)] = bGain;

        if (!mode.isStatisticalTail && !mode.isCavityMode && femCount < 6) {
            freqSum += mode.frequencyHz;
            femCount++;
        }

        const float radWeight = std::abs(mode.leftGain) + std::abs(mode.rightGain);
        for (int s = 0; s < nSlots; ++s) {
            int v = slotToVertex[static_cast<size_t>(s)];
            float disp = 0.0f;
            if (v < static_cast<int>(mode.vertexNormalDisp.size())) {
                disp = mode.vertexNormalDisp[static_cast<size_t>(v)];
            }

            float gt1 = 0.0f;
            float gt2 = 0.0f;
            if (v < static_cast<int>(mode.vertexDisp3D.size())) {
                const auto& u3 = mode.vertexDisp3D[static_cast<size_t>(v)];
                Vec3 uVec{u3.x, u3.y, u3.z};
                gt1 = static_cast<float>(uVec.dot(slotT1[static_cast<size_t>(s)]));
                gt2 = static_cast<float>(uVec.dot(slotT2[static_cast<size_t>(s)]));
            }
            if (isThinShell && v < static_cast<int>(mode.vertexNormalDisp.size()) && slotNbrCount[static_cast<size_t>(s)] > 0) {
                // Glancing impact excites local bending-slope gradient dw/dt along nodal lines.
                const Vec3& p0 = mesh.vertices[static_cast<size_t>(v)];
                double slope1 = 0.0, slope2 = 0.0;
                const int cnt = slotNbrCount[static_cast<size_t>(s)];
                for (int ni = 0; ni < cnt; ++ni) {
                    int nb = slotNbr[static_cast<size_t>(s)][static_cast<size_t>(ni)];
                    if (nb >= static_cast<int>(mode.vertexNormalDisp.size())) continue;
                    Vec3 dp = mesh.vertices[static_cast<size_t>(nb)] - p0;
                    double dist = std::max(dp.norm(), 0.008);
                    double dw = static_cast<double>(mode.vertexNormalDisp[static_cast<size_t>(nb)] - disp);
                    double grad = dw / dist;
                    slope1 += grad * (dp.dot(slotT1[static_cast<size_t>(s)]) / dist);
                    slope2 += grad * (dp.dot(slotT2[static_cast<size_t>(s)]) / dist);
                }
                const double scale = 0.045 / static_cast<double>(cnt);
                gt1 += static_cast<float>(slope1 * scale);
                gt2 += static_cast<float>(slope2 * scale);
            }

            const size_t idx = static_cast<size_t>(s) * kMaxModes + static_cast<size_t>(m);
            outBank.spatialGains[idx] = disp;
            outBank.spatialGainsT1[idx] = std::clamp(gt1, -1.5f, 1.5f);
            outBank.spatialGainsT2[idx] = std::clamp(gt2, -1.5f, 1.5f);

            if (mode.frequencyHz >= 22.0 && mode.frequencyHz <= 19000.0) {
                const float gN = std::abs(disp) * radWeight;
                const float gT = 0.45f * std::hypot(outBank.spatialGainsT1[idx], outBank.spatialGainsT2[idx]) * radWeight;
                maxGlobalG = std::max(maxGlobalG, std::max(gN, gT));
                if ((flags & kModeFlagTail) == 0) {
                    const float s2 = eigScale * eigScale;
                    maxPhysG = std::max(maxPhysG, s2 * std::abs(disp) * radWeight);
                }
            }
        }
    }

    outBank.globalMaxGain = std::max(maxGlobalG, 1e-4f);
    outBank.physGlobalMaxGain = std::max(maxPhysG, 1e-6f);
    outBank.meanFreqHz = (femCount > 0) ? (freqSum / static_cast<double>(femCount)) : 220.0;
    if (outBank.meanFreqHz < 40.0) outBank.meanFreqHz = 220.0;
}

AudioEngine::AudioEngine() {
    for (int i = 0; i < kNumBankSlots; ++i) {
        bankSlots_[static_cast<size_t>(i)] = std::make_unique<ModalBankData>();
    }
    samplerSlots_[0] = std::make_unique<SamplerBuffer>();
    samplerSlots_[1] = std::make_unique<SamplerBuffer>();
    captureVoice_ = std::make_unique<Voice>();
    fxBankL_ = std::make_unique<VoiceModalBank>();
    fxBankR_ = std::make_unique<VoiceModalBank>();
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
    if (v.useStringC) v.stringC.retune(ratio);
    v.bore.retune(ratio);
    v.appliedBend = v.bendSm;
}

void AudioEngine::prepare(double sampleRate) noexcept {
    sampleRate_ = std::max(sampleRate, 8000.0);
    crossfadeTotal_ = std::max(64, static_cast<int>(0.012 * sampleRate_));
    crossfadeRemaining_ = 0;
    dcInL_ = dcOutL_ = dcInR_ = dcOutR_ = 0.0f;
    limiterEnv_ = 0.0f;
    sharedBridgeVel_ = 0.0f;
    bridgeRawSum_ = 0.0f;
    waveRing_.fill(0.0f);
    waveWritePos_ = 0;
    space_.prepare(sampleRate_);
    resetExpression();
    fxConfigSlot_ = -1;
    fxMidiNote_ = 60;
    fxLastNote_ = -1;
    fxHpfInL_ = fxHpfOutL_ = fxHpfInR_ = fxHpfOutR_ = 0.0f;
    if (fxBankL_) fxBankL_->clearState();
    if (fxBankR_) fxBankR_->clearState();
    for (auto& v : voices_) {
        v.active = false;
        v.held = false;
        v.sustained = false;
        v.ownBridge = 0.0f;
        v.isSamplerVoice = false;
        v.samplePos = 0.0;
        v.envGain = 0.0f;
        v.useStringC = false;
        v.hammerHpIn = v.hammerHpOut = v.hammerLpState = 0.0f;
        v.scrapeRemaining = 0.0f;
        v.scrapeHpIn = v.scrapeHpOut = v.scrapeLpState = 0.0f;
        v.scrapeTickDelay = v.scrapeTickGain = 0.0f;
        v.modal.clearState();
        v.stringA.reset();
        v.stringB.reset();
        v.stringC.reset();
    }
}

void AudioEngine::triggerSurfaceScrape(Voice& v,
                                       const ModalBankData& bank,
                                       const SynthParams& p,
                                       float velocity,
                                       double sampleRate) noexcept {
    const float tex = std::clamp(p.surfaceTexture, 0.0f, 1.0f);
    const float rough = std::clamp(bank.surfaceRoughness, 0.02f, 1.0f);
    const float hard = std::clamp(bank.surfaceHardness, 0.05f, 1.0f);
    const float sr = static_cast<float>(std::max(sampleRate, 8000.0));
    const float scrapeDur = 0.0055f + 0.015f * (0.4f + 0.6f * rough) * (1.0f - 0.45f * hard);
    v.scrapeRemaining = velocity * (0.28f + 0.58f * rough) * (0.25f + 0.75f * tex);
    v.scrapeDecay = std::exp(-3.2f / (scrapeDur * sr));
    v.scrapeHpIn = 0.0f;
    v.scrapeHpOut = 0.0f;
    v.scrapeLpState = 0.0f;
    v.scrapeTickDelay = scrapeDur * 0.65f;
    v.scrapeTickGain = velocity * (0.10f + 0.16f * hard) * (0.35f + 0.65f * p.hammerHardness);
}

void AudioEngine::stepSurfaceScrape(Voice& v,
                                    const ModalBankData& bank,
                                    const SynthParams& p,
                                    float hammerForce,
                                    float dt,
                                    float& outDirectL,
                                    float& outDirectR,
                                    float& outBodyTap) noexcept {
    outDirectL = 0.0f;
    outDirectR = 0.0f;
    outBodyTap = 0.0f;

    const float angleSin = std::sin(std::clamp(p.strikeAngle, 0.0f, 85.0f) * kPiF / 180.0f);
    const float tex = std::clamp(p.surfaceTexture, 0.0f, 1.0f);
    const float grazeDrive = hammerForce * angleSin * tex * (0.14f + 0.42f * bank.surfaceRoughness);
    const float env = v.scrapeRemaining + grazeDrive;
    const bool tickActive = (v.scrapeTickGain > 1e-5f);

    if (env <= 1e-5f && !tickActive) return;

    v.noiseRng ^= v.noiseRng << 13;
    v.noiseRng ^= v.noiseRng >> 17;
    v.noiseRng ^= v.noiseRng << 5;
    const float white = (static_cast<float>(v.noiseRng & 0xFFFFu) / 32768.0f) - 1.0f;

    // Micro-asperity filter: glassy/metallic resonance on stiff solids, warmer fibrous friction on wood
    const float lpAlpha = 0.18f + 0.70f * std::clamp(bank.surfaceHardness, 0.05f, 1.0f);
    v.scrapeLpState += lpAlpha * (white - v.scrapeLpState);
    const float hp = v.scrapeLpState - v.scrapeHpIn + 0.86f * v.scrapeHpOut;
    v.scrapeHpIn = v.scrapeLpState;
    v.scrapeHpOut = hp;

    float directTex = hp * env * 0.34f;
    float bodyTex = hp * env * (0.16f + 0.14f * p.hammerHardness);

    if (tickActive) {
        v.scrapeTickDelay -= dt;
        if (v.scrapeTickDelay <= 0.0f) {
            bodyTex += v.scrapeTickGain * 0.45f;
            directTex += v.scrapeTickGain * 0.18f;
            v.scrapeTickGain = 0.0f;
        }
    }

    const float pan = std::clamp((p.strikeU - 0.5f) * 0.7f * p.stereoWidth, -0.45f, 0.45f);
    outDirectL = directTex * (0.5f - pan * 0.5f);
    outDirectR = directTex * (0.5f + pan * 0.5f);
    outBodyTap = bodyTex;
    v.scrapeRemaining *= v.scrapeDecay;
}

void AudioEngine::applyNonlinearCascade(VoiceModalBank& modal, float nonlin) noexcept {
    if (nonlin <= 0.001f || modal.numModes < 8) return;
    const int nLow = std::min(modal.numModes, 4);
    float lowE = 0.0f;
    for (int k = 0; k < nLow; ++k) {
        const size_t i = static_cast<size_t>(k);
        lowE += modal.re[i] * modal.re[i] + modal.im[i] * modal.im[i];
    }
    if (lowE <= 1e-10f) return;

    // Strictly bounded low->high quadratic coupling with matching small passive damping on low modes
    const float drive = std::tanh(lowE * 14.0f) * nonlin * 0.015f;
    const float drain = 1.0f - std::min(0.00075f, drive * 0.045f);
    for (int k = 0; k < nLow; ++k) {
        const size_t i = static_cast<size_t>(k);
        modal.re[i] *= drain;
        modal.im[i] *= drain;
    }
    const int hiEnd = std::min(modal.numModes, 28);
    for (int m = 6; m < hiEnd; ++m) {
        const size_t i = static_cast<size_t>(m);
        const float cross = modal.im[static_cast<size_t>(m & 3)] * modal.re[static_cast<size_t>((m + 1) & 3)] +
                            0.25f * modal.im[static_cast<size_t>((m + 2) & 3)];
        const float sgn = (m & 1) ? 1.0f : -1.0f;
        const float inj = std::clamp(drive * cross * sgn * std::abs(modal.excGain[i]), -0.006f, 0.006f);
        modal.re[i] += inj;
    }
}

const SamplerBuffer& AudioEngine::getPublishedSamplerBuffer() const noexcept {
    int idx = publishedSamplerSlot_.load(std::memory_order_acquire);
    return *samplerSlots_[static_cast<size_t>(idx)];
}

int AudioEngine::captureSweetSpot(int rootNote, float velocity) noexcept {
    const int bankIdx = publishedBankSlot_.load(std::memory_order_acquire);
    const ModalBankData& bank = *bankSlots_[static_cast<size_t>(bankIdx)];
    if (bank.numModes <= 0 || !captureVoice_) return 0;

    const SynthParams baseP = getSynthParams();
    SynthParams effP = baseP;
    effP.playMode = 0;
    effP.roomMix = 0.0f;

    const int clampedRoot = std::clamp(rootNote, 24, 108);
    const float vel = std::clamp(std::isfinite(velocity) ? velocity : 0.90f, 0.1f, 1.0f);
    const double targetFreq = 440.0 * std::pow(2.0, (static_cast<double>(clampedRoot) - 69.0) / 12.0);
    const double sr = std::max(sampleRate_, 8000.0);
    const double dt = 1.0 / sr;

    Voice& cv = *captureVoice_;
    cv.active = true;
    cv.held = true;
    cv.sustained = false;
    cv.midiNote = clampedRoot;
    cv.strikeVertex = -1;
    cv.velocity = vel;
    cv.pressureTarget = cv.pressureSm = 1.0f;
    cv.bendTarget = cv.bendSm = 0.0f;
    cv.modalBend = 0.0f;
    cv.appliedBend = 0.0f;
    cv.slideU = -1.0f;
    cv.noiseRng = 0x5A17C0DEu;
    cv.breathEnv = 0.0f;
    cv.bowEnv = 0.0f;
    cv.modal.clearState();
    configureVoiceBank(cv, bank, effP, targetFreq);

    if (effP.excitation == ExcitationType::Hammer) {
        cv.hammer.trigger(vel, effP.hammerHardness, effP.rollRate);
        cv.pluckRemaining = 0.0f;
        cv.scrapeRemaining = 0.0f;
        cv.scrapeTickGain = 0.0f;
    } else if (effP.excitation == ExcitationType::Pluck) {
        cv.hammer.cancel();
        if (effP.stringMix <= 0.05f) {
            // Stringless solid/shell body: physical pick scrape transient + gentle tangential tap
            triggerSurfaceScrape(cv, bank, effP, vel, sr);
            cv.pluckRemaining = vel * (0.14f + 0.14f * effP.hammerHardness);
            cv.pluckDecay = 0.72f + 0.16f * (1.0f - effP.hammerHardness);
        } else {
            cv.scrapeRemaining = 0.0f;
            cv.scrapeTickGain = 0.0f;
            cv.pluckRemaining = vel * 1.55f;
            cv.pluckDecay = 0.78f + 0.15f * (1.0f - effP.hammerHardness);
        }
    } else {
        cv.hammer.cancel();
        cv.pluckRemaining = 0.0f;
        cv.scrapeRemaining = 0.0f;
        cv.scrapeTickGain = 0.0f;
    }

    cv.stringA.reset();
    cv.stringB.reset();
    cv.stringC.reset();
    cv.useStringC = false;
    cv.hammerHpIn = cv.hammerHpOut = cv.hammerLpState = 0.0f;
    cv.bore.reset();

    const bool isWind = (effP.excitation == ExcitationType::AirJet || effP.excitation == ExcitationType::SingleReed);
    const bool isReed = (effP.excitation == ExcitationType::SingleReed);
    if (isWind) {
        cv.bore.configure(targetFreq, sr, isReed, effP.dampingScale);
    } else if (effP.stringMix > 0.001f) {
        if (effP.excitation == ExcitationType::Hammer) {
            float pianoInharm = std::clamp(
                effP.stringInharmonicity * static_cast<float>(0.65 + 0.55 * std::clamp((targetFreq - 120.0) / 1400.0, 0.0, 1.4)),
                0.0f, 1.0f);
            double detunePos = std::pow(2.0, (effP.unisonDetune * 6.5) / 1200.0);
            double detuneNeg = std::pow(2.0, (-effP.unisonDetune * 5.3) / 1200.0);
            cv.stringA.configure(targetFreq, sr, pianoInharm, effP.dampingScale * 3.8f);
            cv.stringB.configure(targetFreq * detunePos, sr, pianoInharm, effP.dampingScale * 0.58f);
            if (clampedRoot >= 42) {
                cv.useStringC = true;
                cv.stringC.configure(targetFreq * detuneNeg, sr, pianoInharm, effP.dampingScale * 0.54f);
            }
        } else {
            double detuneRatio = std::pow(2.0, (effP.unisonDetune * 6.5) / 1200.0);
            cv.stringA.configure(targetFreq, sr, effP.stringInharmonicity, effP.dampingScale * 1.15f);
            cv.stringB.configure(targetFreq * detuneRatio, sr, effP.stringInharmonicity, effP.dampingScale * 0.68f);
            if (effP.excitation == ExcitationType::Pluck) {
                const float pluckPos = std::clamp(effP.strikeU * 0.45f + 0.08f, 0.08f, 0.42f);
                cv.stringA.triggerPluck(vel * 0.82f, effP.hammerHardness, pluckPos, cv.noiseRng);
                cv.stringB.triggerPluck(vel * 0.56f, effP.hammerHardness * 0.85f,
                                        std::clamp(pluckPos + 0.03f, 0.08f, 0.45f), cv.noiseRng);
                cv.pluckRemaining = vel * 0.25f;
            }
        }
    }

    const int curSlot = publishedSamplerSlot_.load(std::memory_order_acquire);
    const int writeSlot = 1 - curSlot;
    SamplerBuffer& dst = *samplerSlots_[static_cast<size_t>(writeSlot)];
    dst.valid = false;
    dst.sampleRate = sr;
    dst.rootNote = clampedRoot;

    const int maxFrames = std::clamp(static_cast<int>(sr * 2.5), 1024, kSamplerMaxFrames);
    const int minFrames = std::min(maxFrames, static_cast<int>(sr * 0.40));
    const int windReleaseAt = static_cast<int>(sr * 1.65);
    const bool continuousExciter = isWind || (effP.excitation == ExcitationType::Bow);

    const float stringMix = std::clamp(effP.stringMix, 0.0f, 1.0f);
    const float bodyDirectMix = (effP.excitation == ExcitationType::Pluck && stringMix > 0.05f)
        ? ((1.0f - stringMix) * 0.50f + 0.02f)
        : ((effP.excitation == ExcitationType::Hammer && stringMix > 0.05f)
            ? ((1.0f - stringMix) * 0.72f + 0.06f)
            : (1.0f - 0.62f * stringMix));
    const float nonlin = std::clamp(effP.nonlinearity, 0.0f, 1.0f);
    const float masterGain = std::clamp(effP.masterGain, 0.05f, 1.5f);

    float capDcInL = 0.0f, capDcOutL = 0.0f, capDcInR = 0.0f, capDcOutR = 0.0f;
    const float dcR = 0.9982f;
    float maxAbs = 1e-6f;
    double winSq = 0.0;
    int captured = 0;

    for (int n = 0; n < maxFrames; ++n) {
        if (continuousExciter && n >= windReleaseAt) cv.held = false;

        float force = 0.0f;
        float directStrL = 0.0f;
        float directStrR = 0.0f;
        float bodyInputForce = 0.0f;

        if (isWind) {
            float targetBreath = cv.held ? vel : 0.0f;
            cv.breathEnv += (targetBreath - cv.breathEnv) * (targetBreath > cv.breathEnv ? 0.0045f : 0.0018f);
            cv.noiseRng ^= cv.noiseRng << 13;
            cv.noiseRng ^= cv.noiseRng >> 17;
            cv.noiseRng ^= cv.noiseRng << 5;
            float noise = (static_cast<float>(cv.noiseRng & 0xFFFFu) / 32768.0f) - 1.0f;
            float wallFb = (cv.modal.numModes > 0) ? (cv.modal.im[0] * 0.015f * stringMix) : 0.0f;
            float boreOut = cv.bore.processSample(isReed, cv.breathEnv, effP.hammerHardness, noise, wallFb);
            bodyInputForce = boreOut * (0.20f + 0.45f * stringMix);
            directStrL = boreOut * (0.44f - 0.14f * stringMix);
            directStrR = directStrL;
        } else {
            if (effP.excitation == ExcitationType::Hammer) {
                float modalContactVel = 0.0f;
                const int nContact = std::min(cv.modal.numModes, 16);
                for (int cm = 0; cm < nContact; ++cm) {
                    modalContactVel += cv.modal.im[static_cast<size_t>(cm)] * cv.modal.excGain[static_cast<size_t>(cm)];
                }
                force = cv.hammer.step(dt, static_cast<double>(modalContactVel * 14.0f));
            } else if (effP.excitation == ExcitationType::Pluck) {
                if (cv.pluckRemaining > 1e-5f) {
                    force = cv.pluckRemaining;
                    cv.pluckRemaining *= cv.pluckDecay;
                }
            } else {
                float bodyVel = 0.0f;
                int bowModes = std::min(cv.modal.numModes, 4);
                for (int bm = 0; bm < bowModes; ++bm) {
                    bodyVel += (cv.modal.im[static_cast<size_t>(bm)] - cv.modal.re[static_cast<size_t>(bm)]) * 24.0f;
                }
                float rosin = 0.04f * std::sin(static_cast<float>(n) * 0.37f + 1.1f);
                force = computeBowForce(vel, effP.hammerHardness, bodyVel + rosin, cv.bowEnv, cv.held);
            }
            float texL = 0.0f, texR = 0.0f, texBody = 0.0f;
            stepSurfaceScrape(cv, bank, effP,
                              effP.excitation == ExcitationType::Hammer ? force : 0.0f,
                              static_cast<float>(dt), texL, texR, texBody);
            bodyInputForce = force * bodyDirectMix + texBody;
            directStrL += texL;
            directStrR += texR;

            if (stringMix > 0.001f) {
                float strIn = force * 0.45f;
                if (effP.excitation == ExcitationType::Pluck) {
                    strIn = 0.0f;
                } else if (effP.excitation == ExcitationType::Hammer) {
                    float hDrive = force - cv.hammerHpIn + 0.96f * cv.hammerHpOut;
                    cv.hammerHpIn = force;
                    cv.hammerHpOut = hDrive;
                    cv.hammerLpState += 0.10f * (hDrive - cv.hammerLpState);
                    float velBright = 0.18f + 0.82f * vel * vel;
                    strIn = (velBright * hDrive + (1.0f - velBright) * cv.hammerLpState) * 1.65f;
                }
                const bool strDamped = !cv.held && !(effP.excitation == ExcitationType::Hammer && clampedRoot >= 88);
                float sA = cv.stringA.processSample(strIn, 0.0f, strDamped, 0.0f);
                float sB = cv.stringB.processSample(strIn, 0.0f, strDamped, 0.0f);
                float sC = cv.useStringC ? cv.stringC.processSample(strIn, 0.0f, strDamped, 0.0f) : 0.0f;
                float bridgeForce = cv.useStringC ? (0.44f * sA + 0.30f * sB + 0.26f * sC) : (0.62f * sA + 0.38f * sB);
                const float bridgeToBody = (effP.excitation == ExcitationType::Pluck) ? 3.40f
                    : ((effP.excitation == ExcitationType::Hammer && stringMix > 0.05f) ? 2.10f : 0.95f);
                const float directStrMix = (effP.excitation == ExcitationType::Pluck) ? 1.05f
                    : ((effP.excitation == ExcitationType::Hammer && stringMix > 0.05f) ? 0.72f : 0.48f);
                bodyInputForce += bridgeForce * stringMix * bridgeToBody;
                if (cv.useStringC) {
                    directStrL += (0.46f * sA + 0.36f * sB + 0.18f * sC) * stringMix * directStrMix;
                    directStrR += (0.46f * sA + 0.18f * sB + 0.36f * sC) * stringMix * directStrMix;
                } else {
                    directStrL += (0.64f * sA + 0.36f * sB) * stringMix * directStrMix;
                    directStrR += (0.36f * sA + 0.64f * sB) * stringMix * directStrMix;
                }
            }
        }

        float ampSq = cv.modal.im[0] * cv.modal.im[0] + cv.modal.re[0] * cv.modal.re[0];
        float pitchShift = (nonlin > 0.001f) ? std::min(ampSq * nonlin * 0.06f, 0.015f) : 0.0f;
        float bL = 0.0f, bR = 0.0f, dummyE = 0.0f;
        cv.modal.stepSample(bodyInputForce, pitchShift, bL, bR, dummyE);
        applyNonlinearCascade(cv.modal, nonlin);

        float rawL = (bL + directStrL) * masterGain;
        float rawR = (bR + directStrR) * masterGain;
        if (!std::isfinite(rawL)) rawL = 0.0f;
        if (!std::isfinite(rawR)) rawR = 0.0f;

        float dcL = rawL - capDcInL + dcR * capDcOutL;
        capDcInL = rawL; capDcOutL = dcL;
        float dcRVal = rawR - capDcInR + dcR * capDcOutR;
        capDcInR = rawR; capDcOutR = dcRVal;

        dst.left[static_cast<size_t>(n)] = dcL;
        dst.right[static_cast<size_t>(n)] = dcRVal;
        maxAbs = std::max(maxAbs, std::max(std::abs(dcL), std::abs(dcRVal)));
        winSq += 0.5 * (static_cast<double>(dcL) * dcL + static_cast<double>(dcRVal) * dcRVal);
        captured = n + 1;

        if ((n & 1023) == 1023) {
            const float winRms = static_cast<float>(std::sqrt(winSq / 1024.0));
            winSq = 0.0;
            if (n >= minFrames && winRms < maxAbs * 0.00025f) {
                break;
            }
        }
    }

    const float norm = (maxAbs > 1e-5f) ? (0.86f / maxAbs) : 0.0f;
    const int fadeLen = std::min(256, captured / 4);
    for (int i = 0; i < captured; ++i) {
        float g = norm;
        if (i >= captured - fadeLen && fadeLen > 0) {
            g *= static_cast<float>(captured - i) / static_cast<float>(fadeLen);
        }
        dst.left[static_cast<size_t>(i)] *= g;
        dst.right[static_cast<size_t>(i)] *= g;
    }

    dst.numFrames = captured;
    dst.loopStart = std::clamp(static_cast<int>(captured * 0.25), 32, std::max(33, captured - 64));
    dst.loopEnd = std::clamp(static_cast<int>(captured * 0.82), dst.loopStart + 32, std::max(dst.loopStart + 33, captured - 4));
    dst.valid = (captured >= 64);
    cv.active = false;

    publishedSamplerSlot_.store(writeSlot, std::memory_order_release);
    return captured;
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

void AudioEngine::setPhysicalHammerSpec(const PhysicalHammerSpec& spec) noexcept {
    int cur = activePhysHammerIndex_.load(std::memory_order_relaxed);
    int next = 1 - cur;
    physHammerBuffers_[static_cast<size_t>(next)] = spec;
    activePhysHammerIndex_.store(next, std::memory_order_release);
    useExplicitPhysHammer_.store(true, std::memory_order_release);
}

void AudioEngine::clearPhysicalHammerSpec() noexcept {
    useExplicitPhysHammer_.store(false, std::memory_order_release);
}

PhysicalHammerSpec AudioEngine::resolvePhysicalHammerSpec(const ModalBankData& bank,
                                                          float velocity,
                                                          float hardness) const noexcept {
    const double bodyE = (bank.bodyYoungsModulusPa > 1.0e4f)
        ? static_cast<double>(bank.bodyYoungsModulusPa) : 6.9e10;
    const double bodyNu = (bank.bodyPoissonRatio > 0.0f && bank.bodyPoissonRatio < 0.49f)
        ? static_cast<double>(bank.bodyPoissonRatio) : 0.33;

    if (useExplicitPhysHammer_.load(std::memory_order_acquire)) {
        const int idx = activePhysHammerIndex_.load(std::memory_order_acquire);
        PhysicalHammerSpec spec = physHammerBuffers_[static_cast<size_t>(idx)];
        if (spec.bodyYoungsModulusPa <= 0.0) spec.bodyYoungsModulusPa = bodyE;
        if (spec.bodyPoissonRatio <= 0.0 || spec.bodyPoissonRatio >= 0.49) spec.bodyPoissonRatio = bodyNu;
        return spec;
    }

    const double v = std::clamp(static_cast<double>(velocity), 0.01, 1.0);
    const double h = std::clamp(static_cast<double>(hardness), 0.0, 1.0);
    PhysicalHammerSpec spec;
    spec.massKg = 0.010;
    spec.tipRadiusM = 0.006;
    spec.youngsModulusPa = 5.0e7 * std::pow(4000.0, h);
    spec.poissonRatio = 0.30;
    spec.impactSpeedMs = 0.1 + 2.9 * v;
    spec.bodyYoungsModulusPa = bodyE;
    spec.bodyPoissonRatio = bodyNu;
    return spec;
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

void AudioEngine::drainEvents(bool fxMode) noexcept {
    Event e;
    while (eventQueue_.pop(e)) {
        switch (e.type) {
            case EventType::NoteOn:
                if (fxMode) {
                    fxMidiNote_ = std::clamp(e.a, 24, 108);
                    if (e.b >= 0) {
                        handleNoteOn(e.a, e.value, e.b, false, e.channel);
                    }
                } else {
                    handleNoteOn(e.a, e.value, e.b, false, e.channel);
                }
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
                limiterEnv_ = 0.0f;
                sharedBridgeVel_ = 0.0f;
                bridgeRawSum_ = 0.0f;
                waveRing_.fill(0.0f);
                waveWritePos_ = 0;
                space_.reset();
                for (auto& v : voices_) {
                    v.active = false;
                    v.held = false;
                    v.sustained = false;
                    v.ownBridge = 0.0f;
                    v.isSamplerVoice = false;
                    v.samplePos = 0.0;
                    v.envGain = 0.0f;
                    v.useStringC = false;
                    v.hammerHpIn = v.hammerHpOut = v.hammerLpState = 0.0f;
                    v.modal.clearState();
                    v.stringA.reset();
                    v.stringB.reset();
                    v.stringC.reset();
                }
                break;
        }
    }
}

void AudioEngine::configureVoiceBank(Voice& v,
                                     const ModalBankData& bank,
                                     const SynthParams& p,
                                     double targetFreq) noexcept {
    const bool phys = p.physicsMode;
    double baseRef = std::max(bank.meanFreqHz, 40.0);
    // For string-driven instruments (guitar, harp, piano), strings track pitch while the 3D wooden
    // body preserves its true fixed acoustic formants (Helmholtz A0, T(1,1), B(1,1)) across all notes.
    const bool hasCoupledStrings = (p.stringMix > 0.05f &&
                                    p.excitation != ExcitationType::AirJet &&
                                    p.excitation != ExcitationType::SingleReed);
    double pitchScale = (!phys && !hasCoupledStrings && p.pitchTracked) ? (targetFreq / baseRef) : 1.0;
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

    // 3D directional coupling vector from strikeAngle & strike position
    const float strikeU = (v.slideU >= 0.0f) ? v.slideU : p.strikeU; // CC74 slide overrides U
    const float alpha = std::clamp(p.strikeAngle, 0.0f, 85.0f) * kPiF / 180.0f;
    const double wN = std::cos(static_cast<double>(alpha));
    const double wT = std::sin(static_cast<double>(alpha));
    double wT1 = 0.0;
    double wT2 = 0.0;
    if (phys) {
        // Uncolored physical strike orientation along primary tangent axis (no UV pseudo-azimuth).
        wT1 = wT;
        wT2 = 0.0;
    } else {
        const double beta = kTwoPi * (static_cast<double>(strikeU) + 0.37 * static_cast<double>(p.strikeV));
        wT1 = wT * std::cos(beta);
        wT2 = wT * std::sin(beta);
    }

    const size_t slotOff = static_cast<size_t>(slot) * kMaxModes;
    const float* spatialRowN = &bank.spatialGains[slotOff];
    const float* spatialRowT1 = &bank.spatialGainsT1[slotOff];
    const float* spatialRowT2 = &bank.spatialGainsT2[slotOff];

    double dt = 1.0 / sampleRate_;
    double nyquist = sampleRate_ * 0.46;
    double dampMult = std::clamp(static_cast<double>(p.dampingScale), 0.12, 4.0) * (hasCoupledStrings ? 1.9 : 1.0);
    double brightTilt = (static_cast<double>(p.brightness) - 0.5) * 2.0;

    double localMaxAbsG = 1e-6;
    int validCount = 0;
    for (int m = 0; m < bank.numModes && validCount < kMaxModes; ++m) {
        double f = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (f < 22.0 || f > nyquist) continue;
        double spEff = wN * static_cast<double>(spatialRowN[m]) +
                       wT1 * static_cast<double>(spatialRowT1[m]) +
                       wT2 * static_cast<double>(spatialRowT2[m]);
        double g = std::abs(spEff) *
                   (std::abs(static_cast<double>(bank.leftGain[static_cast<size_t>(m)])) +
                    std::abs(static_cast<double>(bank.rightGain[static_cast<size_t>(m)])));
        localMaxAbsG = std::max(localMaxAbsG, g);
        validCount++;
    }
    // Global body-level normalization preserves genuine quiet/nodal zones while guarding against silent lockups.
    const double globalNorm = std::max(static_cast<double>(bank.globalMaxGain), 1e-4);
    const double refAbsG = 0.88 * globalNorm + 0.12 * std::max(localMaxAbsG, 1e-4);
    double normGain = 0.058 / refAbsG;

    v.bridgeW.fill(0.0f);
    float maxBridge = 1e-9f;
    for (int m = 0, cnt = 0; m < bank.numModes && cnt < kBridgeModes; ++m) {
        double f = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (f < 22.0 || f > nyquist) continue;
        maxBridge = std::max(maxBridge, std::abs(bank.bridgeGain[static_cast<size_t>(m)]));
        cnt++;
    }

    const double physNorm = 0.08 / std::max(static_cast<double>(bank.physGlobalMaxGain), 1e-6);
    const double omegaRef = kTwoPi * 440.0;

    int outIdx = 0;
    double prevRawFreq = -1.0;
    for (int m = 0; m < bank.numModes && outIdx < kMaxModes; ++m) {
        if (phys && (bank.modeFlags[static_cast<size_t>(m)] & kModeFlagTail) != 0) continue;
        double rawF = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
        if (rawF < 22.0 || rawF > nyquist) continue;

        double f = rawF;
        if (!phys && bank.isAxisymmetric && !hasCoupledStrings && prevRawFreq > 20.0) {
            // Subtle axial-asymmetry doublet beating ("waa-waa" shimmer) for bells and crystal bowls.
            if (std::abs(rawF - prevRawFreq) / std::max(rawF, 1.0) < 0.008) {
                f = std::min(nyquist * 0.98, rawF * ((outIdx & 1) ? 1.0026 : 0.9978));
            }
        }
        prevRawFreq = rawF;

        double omega = kTwoPi * f;
        double dRate = static_cast<double>(bank.dampingRate[static_cast<size_t>(m)]);
        if (phys) {
            dRate = std::clamp(dRate, 1e-4, omega * 0.25);
        } else {
            dRate *= dampMult * std::pow(pitchScale, 0.45);
            if (hasCoupledStrings) {
                double bodyZeta = 0.028 * dampMult; // Q ~= 14..18 -> realistic wood radiation & no howling
                double minBodyDRate = omega * std::clamp(bodyZeta, 0.014, 0.095);
                dRate = std::max(dRate, minBodyDRate);
            }
            dRate = std::clamp(dRate, 0.14, omega * 0.25);
        }

        double decay = std::exp(-dRate * dt);
        double c = decay * std::cos(omega * dt);
        double s = decay * std::sin(omega * dt);

        double sp = wN * static_cast<double>(spatialRowN[m]) +
                    wT1 * static_cast<double>(spatialRowT1[m]) +
                    wT2 * static_cast<double>(spatialRowT2[m]);
        if (p.stringMix > 0.01f) {
            sp = sp * (1.0 - 0.5 * p.stringMix) +
                 static_cast<double>(bank.bridgeGain[static_cast<size_t>(m)]) * (0.5 * p.stringMix);
        }

        if (outIdx < kBridgeModes) {
            v.bridgeW[static_cast<size_t>(outIdx)] = bank.bridgeGain[static_cast<size_t>(m)] / maxBridge;
        }

        v.modal.baseCos[static_cast<size_t>(outIdx)] = static_cast<float>(c);
        v.modal.baseSin[static_cast<size_t>(outIdx)] = static_cast<float>(s);
        v.modal.baseTheta[static_cast<size_t>(outIdx)] = static_cast<float>(omega * dt);
        v.modal.baseDecay[static_cast<size_t>(outIdx)] = static_cast<float>(decay);
        v.modal.cosRot[static_cast<size_t>(outIdx)] = static_cast<float>(c);
        v.modal.sinRot[static_cast<size_t>(outIdx)] = static_cast<float>(s);

        if (phys) {
            const double S = std::max(static_cast<double>(bank.eigenvectorScale[static_cast<size_t>(m)]), 1e-6);
            const double phi = S * sp;
            const double exc = physNorm * phi * (omegaRef / omega);
            const double radScale = S * (omega / omegaRef);
            const double stateToQ = dt / (physNorm * omegaRef);
            v.modal.excGain[static_cast<size_t>(outIdx)] = static_cast<float>(exc);
            v.modal.outL[static_cast<size_t>(outIdx)] = static_cast<float>(radScale * static_cast<double>(bank.leftGain[static_cast<size_t>(m)]));
            v.modal.outR[static_cast<size_t>(outIdx)] = static_cast<float>(radScale * static_cast<double>(bank.rightGain[static_cast<size_t>(m)]));
            v.modal.physDispW[static_cast<size_t>(outIdx)] = static_cast<float>(phi * stateToQ);
            v.modal.physVelW[static_cast<size_t>(outIdx)] = static_cast<float>(phi * omega * stateToQ);
        } else {
            double freqRatio = std::max(f / std::max(targetFreq, 40.0), 0.25);
            double tilt = std::clamp(std::pow(freqRatio, 0.36 * brightTilt), 0.15, 3.5);
            double velScale = normGain * tilt / std::sqrt(std::max(f / 440.0, 0.35));
            if (hasCoupledStrings) {
                // Normalize driven steady-state resonator gain so no single body mode screams (+30dB) on C/F
                velScale *= (1.0 - decay) * 38.0;
            }

            double gl = sp * static_cast<double>(bank.leftGain[static_cast<size_t>(m)]) * velScale;
            double gr = sp * static_cast<double>(bank.rightGain[static_cast<size_t>(m)]) * velScale;

            float mid = 0.5f * static_cast<float>(gl + gr);
            float side = 0.5f * static_cast<float>(gl - gr) * p.stereoWidth;
            float avgMag = 0.5f * (std::abs(static_cast<float>(gl)) + std::abs(static_cast<float>(gr)));
            float sign = (gl + gr) >= 0.0 ? 1.0f : -1.0f;

            v.modal.excGain[static_cast<size_t>(outIdx)] = sign * std::max(avgMag, 1e-6f);

            float invExc = 1.0f / std::max(avgMag, 1e-6f);
            v.modal.outL[static_cast<size_t>(outIdx)] = (mid + side) * invExc * sign;
            v.modal.outR[static_cast<size_t>(outIdx)] = (mid - side) * invExc * sign;
            v.modal.physDispW[static_cast<size_t>(outIdx)] = 0.0f;
            v.modal.physVelW[static_cast<size_t>(outIdx)] = 0.0f;
        }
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
        v.modal.physDispW[static_cast<size_t>(k)] = 0.0f;
        v.modal.physVelW[static_cast<size_t>(k)] = 0.0f;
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
    if (forceFixedPitch || p.playMode == 1) effP.pitchTracked = false;

    const int effNote = (p.playMode == 1 && explicitVertexId < 0) ? p.samplerRoot : midiNote;
    double targetFreq = 440.0 * std::pow(2.0, (static_cast<double>(effNote) - 69.0 + pitchBendSemitones_) / 12.0);

    chosen->active = true;
    chosen->held = !forceFixedPitch;
    chosen->sustained = sustainDown_;
    bridgeRawSum_ -= chosen->ownBridge;
    chosen->ownBridge = 0.0f;
    chosen->midiNote = midiNote;
    chosen->strikeVertex = explicitVertexId;
    chosen->velocity = velocity;
    chosen->age = ++voiceCounter_;
    chosen->energy = velocity;
    chosen->breathEnv = 0.0f;
    chosen->bowEnv = 0.0f;
    chosen->isSamplerVoice = false;
    chosen->samplePos = 0.0;
    chosen->sampleRateRatio = 1.0;
    chosen->envGain = 0.0f;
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
        if (p.playMode == 1 && explicitVertexId < 0) {
            // Mode 1 (Spatial Percussion): sweep strike location across surface (Edge -> Center -> Rim)
            const float mappedU = std::clamp((static_cast<float>(midiNote) - 36.0f) / 48.0f, 0.06f, 0.94f);
            chosen->slideU = quantiseSlide(mappedU);
            effP.hammerHardness = std::clamp(p.hammerHardness * (0.75f + 0.50f * mappedU), 0.05f, 1.0f);
        } else {
            chosen->slideU = (explicitVertexId < 0) ? quantiseSlide(sl) : -1.0f;
        }
    }

    // Mode 2 (Forge -> Sampler): playback captured sweet-spot buffer across all 88 keys
    const SamplerBuffer& sb = *samplerSlots_[static_cast<size_t>(currentSamplerSlot_)];
    if (p.playMode == 2 && sb.valid && sb.numFrames >= 64) {
        chosen->isSamplerVoice = true;
        chosen->samplePos = 0.0;
        const double semiDelta = static_cast<double>(midiNote - p.samplerRoot) + pitchBendSemitones_;
        chosen->sampleRateRatio = (sb.sampleRate / std::max(sampleRate_, 8000.0)) * std::pow(2.0, semiDelta / 12.0);
        const float atkSamps = std::max(1.0f, std::clamp(p.samplerAttack, 0.001f, 0.5f) * static_cast<float>(sampleRate_));
        const float relSamps = std::max(16.0f, std::clamp(p.samplerRelease, 0.02f, 3.0f) * static_cast<float>(sampleRate_));
        chosen->envAttackStep = 1.0f / atkSamps;
        chosen->envReleaseMul = std::exp(-5.5f / relSamps);
        chosen->envGain = (atkSamps <= 2.0f) ? 1.0f : 0.0f;
        chosen->hammer.cancel();
        chosen->pluckRemaining = 0.0f;
        chosen->stringA.reset();
        chosen->stringB.reset();
        chosen->stringC.reset();
        chosen->useStringC = false;
        chosen->bore.reset();
        return;
    }

    configureVoiceBank(*chosen, bank, effP, targetFreq);

    if (p.excitation == ExcitationType::Hammer) {
        if (p.physicsMode) {
            chosen->hammer.triggerPhysical(resolvePhysicalHammerSpec(bank, velocity, p.hammerHardness));
        } else {
            chosen->hammer.trigger(velocity, p.hammerHardness, p.rollRate);
        }
        chosen->pluckRemaining = 0.0f;
        chosen->scrapeRemaining = 0.0f;
        chosen->scrapeTickGain = 0.0f;
    } else if (p.excitation == ExcitationType::Pluck) {
        chosen->hammer.cancel();
        if (p.stringMix <= 0.05f) {
            if (p.physicsMode) {
                chosen->scrapeRemaining = 0.0f;
                chosen->scrapeTickGain = 0.0f;
            } else {
                triggerSurfaceScrape(*chosen, bank, effP, velocity, sampleRate_);
            }
            chosen->pluckRemaining = velocity * (0.14f + 0.14f * p.hammerHardness);
            chosen->pluckDecay = 0.72f + 0.16f * (1.0f - p.hammerHardness);
        } else {
            chosen->scrapeRemaining = 0.0f;
            chosen->scrapeTickGain = 0.0f;
            chosen->pluckRemaining = velocity * 1.55f;
            chosen->pluckDecay = 0.78f + 0.15f * (1.0f - p.hammerHardness);
        }
    } else {
        chosen->hammer.cancel();
        chosen->pluckRemaining = 0.0f;
        chosen->scrapeRemaining = 0.0f;
        chosen->scrapeTickGain = 0.0f;
        chosen->bowEnv = 0.0f;
        chosen->breathEnv = 0.0f;
    }

    chosen->stringA.reset();
    chosen->stringB.reset();
    chosen->stringC.reset();
    chosen->useStringC = false;
    chosen->hammerHpIn = 0.0f;
    chosen->hammerHpOut = 0.0f;
    chosen->hammerLpState = 0.0f;
    chosen->bore.reset();
    if (p.excitation == ExcitationType::AirJet || p.excitation == ExcitationType::SingleReed) {
        bool isReed = (p.excitation == ExcitationType::SingleReed);
        chosen->bore.configure(targetFreq, sampleRate_, isReed, p.dampingScale);
    } else if (p.stringMix > 0.001f) {
        if (p.excitation == ExcitationType::Hammer) {
            // Concert Grand Trichord Unison & Weinreich Double Decay:
            // Pitch-dependent stiffness stretching + prompt vertical polarization (stringA, faster decay)
            // vs parallel horizontal polarization (stringB, stringC, slower aftersound tail).
            float pianoInharm = std::clamp(
                p.stringInharmonicity * static_cast<float>(0.65 + 0.55 * std::clamp((targetFreq - 120.0) / 1400.0, 0.0, 1.4)),
                0.0f, 1.0f);
            double detunePos = std::pow(2.0, (p.unisonDetune * 6.5) / 1200.0);
            double detuneNeg = std::pow(2.0, (-p.unisonDetune * 5.3) / 1200.0);
            chosen->stringA.configure(targetFreq, sampleRate_, pianoInharm, p.dampingScale * 3.8f);
            chosen->stringB.configure(targetFreq * detunePos, sampleRate_, pianoInharm, p.dampingScale * 0.58f);
            if (midiNote >= 42) {
                chosen->useStringC = true;
                chosen->stringC.configure(targetFreq * detuneNeg, sampleRate_, pianoInharm, p.dampingScale * 0.54f);
            }
        } else {
            // Orthogonal dual-polarization string coupling (Guitar / Bowed Strings):
            double detuneRatio = std::pow(2.0, (p.unisonDetune * 6.5) / 1200.0);
            chosen->stringA.configure(targetFreq, sampleRate_, p.stringInharmonicity, p.dampingScale * 1.15f);
            chosen->stringB.configure(targetFreq * detuneRatio, sampleRate_, p.stringInharmonicity, p.dampingScale * 0.68f);
            if (p.excitation == ExcitationType::Pluck) {
                const float pluckPos = std::clamp(p.strikeU * 0.45f + 0.08f, 0.08f, 0.42f);
                chosen->stringA.triggerPluck(velocity * 0.82f, p.hammerHardness, pluckPos, chosen->noiseRng);
                chosen->stringB.triggerPluck(velocity * 0.56f, p.hammerHardness * 0.85f,
                                             std::clamp(pluckPos + 0.03f, 0.08f, 0.45f), chosen->noiseRng);
                // Subtle pick-on-body transient rather than raw impulse dominating the string
                chosen->pluckRemaining = velocity * 0.25f;
            }
        }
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
            return v.stringA.loopEnergy() + v.stringB.loopEnergy()
                 + (v.useStringC ? v.stringC.loopEnergy() : 0.0f);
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
            v.stringC.reset();
            v.hammer.cancel();
            v.pluckRemaining = 0.0f;
            v.scrapeRemaining = 0.0f;
            v.scrapeTickGain = 0.0f;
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

    // Check if FEM or Sweet-Spot Sampler worker published a new slot
    int latestSlot = publishedBankSlot_.load(std::memory_order_acquire);
    if (latestSlot != currentAudioSlot_) {
        currentAudioSlot_ = latestSlot;
        crossfadeRemaining_ = crossfadeTotal_;
        const ModalBankData& newBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
        const SynthParams curP = getSynthParams();
        for (auto& v : voices_) {
            if (v.active && !v.isSamplerVoice && newBank.numModes > 0) {
                double f = 440.0 * std::pow(2.0, (static_cast<double>(v.midiNote) - 69.0 + pitchBendSemitones_) / 12.0);
                configureVoiceBank(v, newBank, curP, f);
                v.bankSlotIndex = currentAudioSlot_;
            }
        }
    }
    int latestSampSlot = publishedSamplerSlot_.load(std::memory_order_acquire);
    if (latestSampSlot != currentSamplerSlot_) {
        currentSamplerSlot_ = latestSampSlot;
    }

    drainEvents();

    const SamplerBuffer& activeSampler = *samplerSlots_[static_cast<size_t>(currentSamplerSlot_)];
    const SynthParams p = getSynthParams();

    // MPE: resolve per-voice expression targets once per block; re-aim excitation position on CC74.
    const float pressK = 1.0f - std::exp(-1.0f / (0.004f * static_cast<float>(sampleRate_)));
    const float bendK = 1.0f - std::exp(-1.0f / (0.005f * static_cast<float>(sampleRate_)));
    {
        const ModalBankData& curBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
        for (auto& v : voices_) {
            if (!v.active) continue;
            if (!v.isSamplerVoice && v.modal.numModes <= 0) continue;
            float pr = 1.0f, sl = -1.0f, bd = 0.0f;
            resolveExpression(v, pr, sl, bd);
            v.pressureTarget = pr;
            v.bendTarget = bd;
            if (!v.isSamplerVoice && v.strikeVertex < 0 && curBank.numModes > 0) {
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
    const float bodyDirectMix = (p.excitation == ExcitationType::Pluck && stringMix > 0.05f)
        ? ((1.0f - stringMix) * 0.50f + 0.02f)
        : ((p.excitation == ExcitationType::Hammer && stringMix > 0.05f)
            ? ((1.0f - stringMix) * 0.72f + 0.06f)
            : (1.0f - 0.62f * stringMix));
    const bool phys = p.physicsMode;
    const float nonlin = phys ? 0.0f : std::clamp(p.nonlinearity, 0.0f, 1.0f);

    Voice* loudestVoice = nullptr;
    float maxVoiceEnergy = 0.0f;
    int activeCount = 0;

    std::array<float, kMaxVoices> voiceEnergyAccum{};
    // Previous-sample own bridge contribution per voice (excluded from its own injection so the
    // string->body->bridge->string self-loop cannot become regenerative).
    std::array<float, kMaxVoices> ownBridgePrev{};
    for (size_t i = 0; i < voices_.size(); ++i) ownBridgePrev[i] = voices_[i].ownBridge;
    for (auto& v : voices_) {
        if (v.active && (v.isSamplerVoice || v.modal.numModes > 0)) activeCount++;
    }

    const bool isWind = (p.excitation == ExcitationType::AirJet || p.excitation == ExcitationType::SingleReed);
    const bool isReed = (p.excitation == ExcitationType::SingleReed);
    const float rollRateHz = std::clamp(std::isfinite(p.rollRate) ? p.rollRate : 0.0f, 0.0f, 18.0f);
    const bool rolling = rollRateHz > static_cast<float>(HammerExciter::kRollThresholdHz) &&
                         (p.excitation == ExcitationType::Hammer || p.excitation == ExcitationType::Pluck);

    // Sample-outer / voice-inner so every voice sees the previous sample's exact other-voices bridge velocity.
    const ModalBankData& activeBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];
    float bridgeRawSumPrev = bridgeRawSum_;
    for (int n = 0; n < numFrames; ++n) {
        float fadeGain = 1.0f;
        if (crossfadeRemaining_ > 0) {
            fadeGain = 1.0f - static_cast<float>(crossfadeRemaining_) / static_cast<float>(crossfadeTotal_);
            crossfadeRemaining_--;
        }

        float bridgeAccum = 0.0f;
        std::array<float, kMaxVoices> ownNow{};

        for (size_t vi = 0; vi < voices_.size(); ++vi) {
            Voice& v = voices_[vi];
            if (!v.active) continue;
            if (!v.isSamplerVoice && v.modal.numModes <= 0) continue;

            const bool damped = (!v.held && !v.sustained);

            v.pressureSm += (v.pressureTarget - v.pressureSm) * pressK;
            const float pressureGain = kPressureFloor + (1.0f - kPressureFloor) * std::clamp(v.pressureSm, 0.0f, 1.0f);
            if (v.bendSm != v.bendTarget) {
                v.bendSm += (v.bendTarget - v.bendSm) * bendK;
                if (std::abs(v.bendTarget - v.bendSm) < 1e-4f) v.bendSm = v.bendTarget;
                if (!v.isSamplerVoice) retuneWaveguides(v);
            }

            // Forge -> Sampler cubic-interpolated playback with optional equal-power loop crossfade
            if (v.isSamplerVoice) {
                if (!activeSampler.valid || activeSampler.numFrames < 64) {
                    v.active = false;
                    continue;
                }
                if (damped) {
                    v.envGain *= v.envReleaseMul;
                } else if (v.envGain < 1.0f) {
                    v.envGain = std::min(1.0f, v.envGain + v.envAttackStep);
                }

                const double step = std::max(0.05, v.sampleRateRatio * std::exp2(static_cast<double>(v.bendSm) / 12.0));
                const bool doLoop = p.samplerLoop && !damped && (activeSampler.loopEnd > activeSampler.loopStart + 64);
                if (doLoop && v.samplePos >= static_cast<double>(activeSampler.loopEnd)) {
                    const double loopLen = static_cast<double>(activeSampler.loopEnd - activeSampler.loopStart);
                    v.samplePos -= loopLen * std::floor((v.samplePos - activeSampler.loopStart) / loopLen);
                }
                if (v.samplePos >= static_cast<double>(activeSampler.numFrames - 2)) {
                    v.active = false;
                    continue;
                }

                auto readCubicStereo = [&](double pos, float& outSampleL, float& outSampleR) {
                    const int maxIdx = activeSampler.numFrames - 1;
                    const int i1 = std::clamp(static_cast<int>(pos), 0, maxIdx);
                    const float t = static_cast<float>(pos - static_cast<double>(i1));
                    const int i0 = std::max(0, i1 - 1);
                    const int i2 = std::min(maxIdx, i1 + 1);
                    const int i3 = std::min(maxIdx, i1 + 2);
                    auto interp = [&](const std::array<float, kSamplerMaxFrames>& arr) -> float {
                        const float y0 = arr[static_cast<size_t>(i0)];
                        const float y1 = arr[static_cast<size_t>(i1)];
                        const float y2 = arr[static_cast<size_t>(i2)];
                        const float y3 = arr[static_cast<size_t>(i3)];
                        const float c0 = y1;
                        const float c1 = 0.5f * (y2 - y0);
                        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
                        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                        return ((c3 * t + c2) * t + c1) * t + c0;
                    };
                    outSampleL = interp(activeSampler.left);
                    outSampleR = interp(activeSampler.right);
                };

                float sL = 0.0f, sR = 0.0f;
                readCubicStereo(v.samplePos, sL, sR);
                if (doLoop) {
                    const int loopLenI = activeSampler.loopEnd - activeSampler.loopStart;
                    const int xfade = std::min(1024, loopLenI / 3);
                    const double distToEnd = static_cast<double>(activeSampler.loopEnd) - v.samplePos;
                    if (xfade > 16 && distToEnd >= 0.0 && distToEnd < static_cast<double>(xfade)) {
                        const float alpha = 0.5f * (1.0f - std::cos(3.14159265f * (1.0f - static_cast<float>(distToEnd) / static_cast<float>(xfade))));
                        float wrapL = 0.0f, wrapR = 0.0f;
                        readCubicStereo(v.samplePos - static_cast<double>(loopLenI), wrapL, wrapR);
                        sL = sL * (1.0f - alpha) + wrapL * alpha;
                        sR = sR * (1.0f - alpha) + wrapR * alpha;
                    }
                }

                const float amp = v.velocity * pressureGain * v.envGain * fadeGain;
                const float mid = 0.5f * (sL + sR);
                const float side = 0.5f * (sL - sR) * p.stereoWidth;
                const float finalL = (mid + side) * amp;
                const float finalR = (mid - side) * amp;
                outL[n] += finalL;
                outR[n] += finalR;
                voiceEnergyAccum[vi] += 0.5f * (finalL * finalL + finalR * finalR);
                v.samplePos += step;
                continue;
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
                            if (phys) {
                                v.hammer.triggerPhysical(resolvePhysicalHammerSpec(activeBank, rollVel, p.hammerHardness));
                            } else {
                                v.hammer.trigger(rollVel, p.hammerHardness, 0.0f);
                            }
                        } else if (p.stringMix <= 0.05f) {
                            if (!phys) triggerSurfaceScrape(v, activeBank, p, rollVel, sampleRate_);
                            v.pluckRemaining = rollVel * (0.14f + 0.14f * p.hammerHardness);
                            v.pluckDecay = 0.72f + 0.16f * (1.0f - p.hammerHardness);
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
                    if (phys && v.hammer.physicalMode) {
                        constexpr double kPhysForceRefN = 50.0;
                        constexpr double kInvPhysForceRefN = 1.0 / kPhysForceRefN;
                        double bodyDispM = 0.0;
                        double bodyVelMs = 0.0;
                        for (int cm = 0; cm < v.modal.numModes; ++cm) {
                            const size_t idx = static_cast<size_t>(cm);
                            bodyDispM += static_cast<double>(v.modal.im[idx]) * static_cast<double>(v.modal.physDispW[idx]);
                            bodyVelMs += static_cast<double>(v.modal.re[idx]) * static_cast<double>(v.modal.physVelW[idx]);
                        }
                        bodyDispM *= kPhysForceRefN;
                        bodyVelMs *= kPhysForceRefN;
                        const double forceN = v.hammer.stepPhysical(dt, bodyDispM, bodyVelMs);
                        force = static_cast<float>(std::clamp(forceN * kInvPhysForceRefN, 0.0, 50.0));
                    } else {
                        float modalContactVel = 0.0f;
                        const int nContact = std::min(v.modal.numModes, 16);
                        for (int cm = 0; cm < nContact; ++cm) {
                            modalContactVel += v.modal.im[static_cast<size_t>(cm)] * v.modal.excGain[static_cast<size_t>(cm)];
                        }
                        force = v.hammer.step(dt, static_cast<double>(modalContactVel * 14.0f));
                    }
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

                float texL = 0.0f, texR = 0.0f, texBody = 0.0f;
                if (!phys) {
                    stepSurfaceScrape(v, activeBank, p,
                                      p.excitation == ExcitationType::Hammer ? force : 0.0f,
                                      static_cast<float>(dt), texL, texR, texBody);
                }
                bodyInputForce = force * bodyDirectMix + texBody;
                directStrL += texL;
                directStrR += texR;

                if (stringMix > 0.001f) {
                    // Passive wooden body damps/radiates energy without injecting positive self-feedback back.
                    const float bodyFb = 0.0f;
                    // Exact other-voices-only bridge velocity (zero self-leakage on single voice).
                    const float otherRaw = bridgeRawSumPrev - ownBridgePrev[vi];
                    const float sympVel = std::tanh(otherRaw * kBridgeVelGain) * stringMix;

                    float strIn = force * 0.45f;
                    if (p.excitation == ExcitationType::Pluck) {
                        strIn = 0.0f; // seeded physically via triggerPluck()
                    } else if (p.excitation == ExcitationType::Hammer) {
                        // DC-blocked hammer pulse + Stulov velocity-dependent felt warmth filter
                        float hDrive = force - v.hammerHpIn + 0.96f * v.hammerHpOut;
                        v.hammerHpIn = force;
                        v.hammerHpOut = hDrive;
                        v.hammerLpState += 0.10f * (hDrive - v.hammerLpState);
                        float velBright = 0.18f + 0.82f * v.velocity * v.velocity;
                        strIn = (velBright * hDrive + (1.0f - velBright) * v.hammerLpState) * 1.65f;
                    }

                    // Undamped treble top octave on concert grand piano (MIDI >= 88 has no felt dampers)
                    const bool strDamped = damped && !(p.excitation == ExcitationType::Hammer && v.midiNote >= 88);
                    float sA = v.stringA.processSample(strIn, bodyFb, strDamped, sympVel);
                    float sB = v.stringB.processSample(strIn, bodyFb, strDamped, sympVel);
                    float sC = v.useStringC ? v.stringC.processSample(strIn, bodyFb, strDamped, sympVel) : 0.0f;

                    float bridgeForce = v.useStringC
                        ? (0.44f * sA + 0.30f * sB + 0.26f * sC)
                        : (0.62f * sA + 0.38f * sB);

                    const float bridgeToBody = (p.excitation == ExcitationType::Pluck) ? 3.40f
                        : ((p.excitation == ExcitationType::Hammer && stringMix > 0.05f) ? 2.10f : 0.95f);
                    const float directStrMix = (p.excitation == ExcitationType::Pluck) ? 1.05f
                        : ((p.excitation == ExcitationType::Hammer && stringMix > 0.05f) ? 0.72f : 0.48f);
                    bodyInputForce += bridgeForce * stringMix * bridgeToBody;
                    if (v.useStringC) {
                        directStrL += (0.46f * sA + 0.36f * sB + 0.18f * sC) * stringMix * directStrMix;
                        directStrR += (0.46f * sA + 0.18f * sB + 0.36f * sC) * stringMix * directStrMix;
                    } else {
                        directStrL += (0.64f * sA + 0.36f * sB) * stringMix * directStrMix;
                        directStrR += (0.36f * sA + 0.64f * sB) * stringMix * directStrMix;
                    }
                }
            }

            float ampSq = v.modal.im[0] * v.modal.im[0] + v.modal.re[0] * v.modal.re[0];
            float pitchShift = (nonlin > 0.001f) ? std::min(ampSq * nonlin * 0.06f, 0.015f) : 0.0f;

            float bL = 0.0f, bR = 0.0f;
            v.modal.stepSample(bodyInputForce, pitchShift, bL, bR, voiceEnergyAccum[vi]);
            if (!phys) {
                applyNonlinearCascade(v.modal, nonlin);
            }

            const int nb = std::min(v.modal.numModes, kBridgeModes);
            float vAcc = 0.0f;
            for (int k = 0; k < nb; ++k) {
                vAcc += v.modal.im[static_cast<size_t>(k)] * v.bridgeW[static_cast<size_t>(k)];
            }
            bridgeAccum += vAcc;
            ownNow[vi] = vAcc;

            outL[n] += (bL + directStrL) * fadeGain;
            outR[n] += (bR + directStrR) * fadeGain;
        }

        float bv = std::tanh(bridgeAccum * kBridgeVelGain);
        sharedBridgeVel_ = std::isfinite(bv) ? bv : 0.0f;
        bridgeRawSumPrev = std::isfinite(bridgeAccum) ? bridgeAccum : 0.0f;
        for (size_t i = 0; i < voices_.size(); ++i) {
            ownBridgePrev[i] = std::isfinite(ownNow[i]) ? ownNow[i] : 0.0f;
        }
    }

    bridgeRawSum_ = bridgeRawSumPrev;
    for (size_t vi = 0; vi < voices_.size(); ++vi) {
        voices_[vi].ownBridge = ownBridgePrev[vi];
    }

    for (size_t vi = 0; vi < voices_.size(); ++vi) {
        Voice& v = voices_[vi];
        if (!v.active) continue;
        if (v.isSamplerVoice) {
            v.energy = voiceEnergyAccum[vi] / static_cast<float>(numFrames);
            if (v.energy > maxVoiceEnergy) {
                maxVoiceEnergy = v.energy;
                loudestVoice = &v;
            }
            if (!v.held && !v.sustained && v.envGain < 1e-5f) {
                v.active = false;
            }
            continue;
        }
        if (v.modal.numModes <= 0) continue;
        if (v.modalBend != v.bendSm) applyModalBend(v, v.bendSm);
        v.energy = voiceEnergyAccum[vi] / static_cast<float>(numFrames);
        if (v.energy > maxVoiceEnergy) {
            maxVoiceEnergy = v.energy;
            loudestVoice = &v;
        }
        if (!v.held && !v.sustained && !v.hammer.busy() && v.pluckRemaining < 1e-4f && v.scrapeRemaining < 1e-4f && v.breathEnv < 1e-4f && v.energy < 1e-9f) {
            v.active = false;
        }
    }

    // 3D Acoustic Room & Space Simulation (Image-Source Early Reflections + Passive 8ch FDN)
    space_.configure(p.roomType, p.roomSize);
    const float roomWet = phys ? 0.0f : std::clamp(p.roomMix, 0.0f, 1.0f);

    // DC blocker (~12 Hz) + transparent zero-overshoot peak limiter + NaN guard
    float blockPeak = 0.0f;
    const float dcR = 0.9982f;
    const float limRel = 1.0f - std::exp(-1.0f / (0.090f * static_cast<float>(sampleRate_)));
    constexpr float limThresh = 0.72f;
    constexpr float limCeiling = 0.92f;
    for (int n = 0; n < numFrames; ++n) {
        float dryL = outL[n] * masterGain;
        float dryR = outR[n] * masterGain;
        if (!std::isfinite(dryL)) dryL = 0.0f;
        if (!std::isfinite(dryR)) dryR = 0.0f;

        float l = 0.0f;
        float r = 0.0f;
        if (phys) {
            l = std::clamp(dryL, -0.999f, 0.999f);
            r = std::clamp(dryR, -0.999f, 0.999f);
        } else {
            float lRaw = dryL, rRaw = dryR;
            space_.processSample(dryL, dryR, roomWet, lRaw, rRaw);

            float lDc = lRaw - dcInL_ + dcR * dcOutL_;
            dcInL_ = lRaw;
            dcOutL_ = lDc;

            float rDc = rRaw - dcInR_ + dcR * dcOutR_;
            dcInR_ = rRaw;
            dcOutR_ = rDc;

            const float absPeak = std::max(std::abs(lDc), std::abs(rDc));
            if (absPeak > limiterEnv_) {
                limiterEnv_ = absPeak;
            } else {
                limiterEnv_ += limRel * (absPeak - limiterEnv_);
            }

            float limGain = 1.0f;
            if (limiterEnv_ > limThresh) {
                const float over = limiterEnv_ - limThresh;
                const float head = limCeiling - limThresh;
                const float compressed = limThresh + head * (over / (over + head));
                limGain = compressed / limiterEnv_;
            }

            l = std::clamp(lDc * limGain, -0.95f, 0.95f);
            r = std::clamp(rDc * limGain, -0.95f, 0.95f);
        }
        outL[n] = l;
        outR[n] = r;
        waveRing_[static_cast<size_t>(waveWritePos_ & 255)] = 0.5f * (l + r);
        waveWritePos_ = (waveWritePos_ + 1) & 255;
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

    // Trigger-locked oscilloscope window: scan oldest 128 samples in 256-sample ring for rising zero-crossing
    int trigStart = (waveWritePos_ - 256) & 255;
    for (int s = 1; s < 128; ++s) {
        float prev = waveRing_[static_cast<size_t>((trigStart + s - 1) & 255)];
        float cur = waveRing_[static_cast<size_t>((trigStart + s) & 255)];
        if (prev <= 0.0f && cur > 0.0f) {
            trigStart = (trigStart + s) & 255;
            break;
        }
    }
    for (int i = 0; i < kVisualWaveSamples; ++i) {
        vt.waveform[static_cast<size_t>(i)] = waveRing_[static_cast<size_t>((trigStart + i) & 255)];
    }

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

void AudioEngine::configureFxBanks(const ModalBankData& bank, const SynthParams& p) noexcept {
    if (!fxBankL_ || !fxBankR_ || bank.numModes <= 0) return;

    const double baseRef = std::max(bank.meanFreqHz, 40.0);
    const double effNote = static_cast<double>(std::clamp(fxMidiNote_, 24, 108)) + static_cast<double>(pitchBendSemitones_);
    const double targetFreq = 440.0 * std::pow(2.0, (effNote - 69.0) / 12.0);
    const double pitchScale = p.pitchTracked ? std::clamp(targetFreq / baseRef, 0.15, 6.0) : 1.0;

    const float alpha = std::clamp(p.strikeAngle, 0.0f, 85.0f) * kPiF / 180.0f;
    const double wN = std::cos(static_cast<double>(alpha));
    const double wT = std::sin(static_cast<double>(alpha));
    const double dt = 1.0 / sampleRate_;
    const double nyquist = sampleRate_ * 0.46;
    const double dampMult = std::clamp(static_cast<double>(p.dampingScale), 0.12, 4.0);
    const double brightTilt = (static_cast<double>(p.brightness) - 0.5) * 2.0;
    const double globalNorm = std::max(static_cast<double>(bank.globalMaxGain), 1e-4);

    auto configureOne = [&](VoiceModalBank& dst, float uOffset) {
        const float uPos = std::clamp(p.strikeU + uOffset, 0.02f, 0.98f);
        const int gx = std::clamp(static_cast<int>(uPos * (kUvGridSize - 1) + 0.5f), 0, kUvGridSize - 1);
        const int gy = std::clamp(static_cast<int>(p.strikeV * (kUvGridSize - 1) + 0.5f), 0, kUvGridSize - 1);
        const int slot = std::clamp(static_cast<int>(bank.uvGridToSlot[static_cast<size_t>(gy * kUvGridSize + gx)]),
                                    0, std::max(bank.numSpatialSlots - 1, 0));

        const double beta = kTwoPi * (static_cast<double>(uPos) + 0.37 * static_cast<double>(p.strikeV));
        const double wT1 = wT * std::cos(beta);
        const double wT2 = wT * std::sin(beta);
        const size_t slotOff = static_cast<size_t>(slot) * kMaxModes;
        const float* rowN = &bank.spatialGains[slotOff];
        const float* rowT1 = &bank.spatialGainsT1[slotOff];
        const float* rowT2 = &bank.spatialGainsT2[slotOff];

        int outIdx = 0;
        double prevRawFreq = -1.0;
        for (int m = 0; m < bank.numModes && outIdx < kMaxModes; ++m) {
            const double rawF = static_cast<double>(bank.freqHz[static_cast<size_t>(m)]) * pitchScale;
            if (rawF < 22.0 || rawF > nyquist) continue;

            double f = rawF;
            if (bank.isAxisymmetric && prevRawFreq > 20.0 &&
                std::abs(rawF - prevRawFreq) / std::max(rawF, 1.0) < 0.008) {
                f = std::min(nyquist * 0.98, rawF * ((outIdx & 1) ? 1.0026 : 0.9978));
            }
            prevRawFreq = rawF;

            const double omega = kTwoPi * f;
            double dRate = static_cast<double>(bank.dampingRate[static_cast<size_t>(m)]) *
                           dampMult * std::pow(pitchScale, 0.45);
            dRate = std::clamp(dRate, 0.35, omega * 0.25);

            const double decay = std::exp(-dRate * dt);
            const double c = decay * std::cos(omega * dt);
            const double s = decay * std::sin(omega * dt);

            const double freqRatio = std::max(f / std::max(targetFreq, 40.0), 0.25);
            const double tilt = std::clamp(std::pow(freqRatio, 0.36 * brightTilt), 0.15, 3.5);
            // Balanced transient punch + bounded steady-state gain across Q=20..3000 materials
            const double qComp = std::sqrt(std::clamp((1.0 - decay) * 1800.0, 0.04, 1.0));
            const double steadyScale = (0.042 / globalNorm) * qComp * tilt / std::sqrt(std::max(f / 440.0, 0.35));

            const double sp = wN * static_cast<double>(rowN[m]) +
                              wT1 * static_cast<double>(rowT1[m]) +
                              wT2 * static_cast<double>(rowT2[m]);
            const double gl = sp * static_cast<double>(bank.leftGain[static_cast<size_t>(m)]) * steadyScale;
            const double gr = sp * static_cast<double>(bank.rightGain[static_cast<size_t>(m)]) * steadyScale;

            const float mid = 0.5f * static_cast<float>(gl + gr);
            const float side = 0.5f * static_cast<float>(gl - gr) * p.stereoWidth;
            const float avgMag = 0.5f * (std::abs(static_cast<float>(gl)) + std::abs(static_cast<float>(gr)));
            const float sign = (gl + gr) >= 0.0 ? 1.0f : -1.0f;

            const size_t oi = static_cast<size_t>(outIdx);
            dst.baseCos[oi] = static_cast<float>(c);
            dst.baseSin[oi] = static_cast<float>(s);
            dst.baseTheta[oi] = static_cast<float>(omega * dt);
            dst.baseDecay[oi] = static_cast<float>(decay);
            dst.cosRot[oi] = static_cast<float>(c);
            dst.sinRot[oi] = static_cast<float>(s);
            dst.excGain[oi] = sign * std::max(avgMag, 1e-6f);
            const float invExc = 1.0f / std::max(avgMag, 1e-6f);
            dst.outL[oi] = (mid + side) * invExc * sign;
            dst.outR[oi] = (mid - side) * invExc * sign;
            outIdx++;
        }

        dst.numModes = outIdx;
        const int padded = (outIdx + 3) & ~3;
        for (int k = outIdx; k < padded && k < kMaxModes; ++k) {
            const size_t ki = static_cast<size_t>(k);
            dst.baseCos[ki] = dst.baseSin[ki] = dst.cosRot[ki] = dst.sinRot[ki] = 0.0f;
            dst.excGain[ki] = dst.outL[ki] = dst.outR[ki] = dst.re[ki] = dst.im[ki] = 0.0f;
        }
    };

    configureOne(*fxBankL_, -0.045f);
    configureOne(*fxBankR_, +0.045f);
}

void AudioEngine::processEffectBlock(const float* inL,
                                       const float* inR,
                                       float* outL,
                                       float* outR,
                                       int numFrames) noexcept {
    if (!outL || !outR || numFrames <= 0) return;

    int latestSlot = publishedBankSlot_.load(std::memory_order_acquire);
    if (latestSlot != currentAudioSlot_) {
        currentAudioSlot_ = latestSlot;
        crossfadeRemaining_ = crossfadeTotal_;
    }

    drainEvents(true);

    const SynthParams p = getSynthParams();
    const ModalBankData& activeBank = *bankSlots_[static_cast<size_t>(currentAudioSlot_)];

    if (activeBank.numModes > 0 &&
        (fxConfigSlot_ != currentAudioSlot_ ||
         fxLastStrikeU_ != p.strikeU ||
         fxLastStrikeV_ != p.strikeV ||
         fxLastAngle_ != p.strikeAngle ||
         fxLastDamp_ != p.dampingScale ||
         fxLastBright_ != p.brightness ||
         fxLastWidth_ != p.stereoWidth ||
         fxLastNote_ != fxMidiNote_ ||
         fxLastPitchTracked_ != p.pitchTracked ||
         std::abs(fxLastBend_ - pitchBendSemitones_) > 1e-4f)) {
        configureFxBanks(activeBank, p);
        fxConfigSlot_ = currentAudioSlot_;
        fxLastStrikeU_ = p.strikeU;
        fxLastStrikeV_ = p.strikeV;
        fxLastAngle_ = p.strikeAngle;
        fxLastDamp_ = p.dampingScale;
        fxLastBright_ = p.brightness;
        fxLastWidth_ = p.stereoWidth;
        fxLastNote_ = fxMidiNote_;
        fxLastPitchTracked_ = p.pitchTracked;
        fxLastBend_ = pitchBendSemitones_;
    }

    space_.configure(p.roomType, p.roomSize);
    const float roomWet = std::clamp(p.roomMix, 0.0f, 1.0f);
    const float wetMix = std::clamp(p.fxMix, 0.0f, 1.0f);
    const float dryMix = 1.0f - wetMix;
    const float drive = std::clamp(p.fxInputGain, 0.0f, 2.0f) * 1.45f;
    const float masterGain = std::clamp(p.masterGain, 0.0f, 2.0f);
    const bool phys = p.physicsMode;
    const float nonlin = phys ? 0.0f : std::clamp(p.nonlinearity, 0.0f, 1.0f);

    const float wc = std::clamp(kTwoPiF * std::clamp(p.fxInputHpf, 20.0f, 2000.0f) / static_cast<float>(sampleRate_), 0.001f, 0.9f);
    const float hpfAlpha = 1.0f / (1.0f + wc);

    const float dcR = 0.9982f;
    const float limRel = 1.0f - std::exp(-1.0f / (0.090f * static_cast<float>(sampleRate_)));
    constexpr float limThresh = 0.72f;
    constexpr float limCeiling = 0.92f;
    float blockPeak = 0.0f;

    // Step any explicit 3D mesh-click preview voices concurrently so users can still tap the body in FX mode
    const double dt = 1.0 / sampleRate_;
    for (int n = 0; n < numFrames; ++n) {
        const float dryInL = (inL && std::isfinite(inL[n])) ? inL[n] : 0.0f;
        const float dryInR = (inR && std::isfinite(inR[n])) ? inR[n] : dryInL;

        const float hpL = hpfAlpha * (fxHpfOutL_ + dryInL - fxHpfInL_);
        fxHpfInL_ = dryInL;
        fxHpfOutL_ = hpL;

        const float hpR = hpfAlpha * (fxHpfOutR_ + dryInR - fxHpfInR_);
        fxHpfInR_ = dryInR;
        fxHpfOutR_ = hpR;

        const float excL = std::tanh(hpL * drive);
        const float excR = std::tanh(hpR * drive);

        float resL_a = 0.0f, resR_a = 0.0f, eAccumL = 0.0f;
        float resL_b = 0.0f, resR_b = 0.0f, eAccumR = 0.0f;
        if (fxBankL_ && fxBankL_->numModes > 0) {
            const float aSq = fxBankL_->im[0] * fxBankL_->im[0] + fxBankL_->re[0] * fxBankL_->re[0];
            const float psL = (nonlin > 0.001f) ? std::min(aSq * nonlin * 0.05f, 0.012f) : 0.0f;
            fxBankL_->stepSample(excL, psL, resL_a, resR_a, eAccumL);
            applyNonlinearCascade(*fxBankL_, nonlin);
        }
        if (fxBankR_ && fxBankR_->numModes > 0) {
            const float aSq = fxBankR_->im[0] * fxBankR_->im[0] + fxBankR_->re[0] * fxBankR_->re[0];
            const float psR = (nonlin > 0.001f) ? std::min(aSq * nonlin * 0.05f, 0.012f) : 0.0f;
            fxBankR_->stepSample(excR, psR, resL_b, resR_b, eAccumR);
            applyNonlinearCascade(*fxBankR_, nonlin);
        }

        // Cross-blend left and right resonator outputs + active 3D preview clicks
        float prevL = 0.0f, prevR = 0.0f;
        for (auto& v : voices_) {
            if (!v.active || v.modal.numModes <= 0) continue;
            float f = (p.excitation == ExcitationType::Hammer) ? v.hammer.step(dt) : 0.0f;
            if (p.excitation == ExcitationType::Pluck && v.pluckRemaining > 1e-5f) {
                f = v.pluckRemaining;
                v.pluckRemaining *= v.pluckDecay;
            }
            float bL = 0.0f, bR = 0.0f, ePrev = 0.0f;
            v.modal.stepSample(f, 0.0f, bL, bR, ePrev);
            prevL += bL;
            prevR += bR;
        }

        float wetL = std::tanh(((0.65f * resL_a + 0.35f * resL_b) + prevL) * masterGain * 0.9f);
        float wetR = std::tanh(((0.35f * resR_a + 0.65f * resR_b) + prevR) * masterGain * 0.9f);
        if (!std::isfinite(wetL)) wetL = 0.0f;
        if (!std::isfinite(wetR)) wetR = 0.0f;

        float spL = wetL, spR = wetR;
        space_.processSample(wetL, wetR, roomWet, spL, spR);

        // DC-block only the wet resonator signal so dry passthrough at fxMix=0 stays phase/level exact
        const float wDcL = spL - dcInL_ + dcR * dcOutL_;
        dcInL_ = spL; dcOutL_ = wDcL;
        const float wDcR = spR - dcInR_ + dcR * dcOutR_;
        dcInR_ = spR; dcOutR_ = wDcR;

        const float mixL = dryInL * dryMix + wDcL * wetMix;
        const float mixR = dryInR * dryMix + wDcR * wetMix;

        const float absPeak = std::max(std::abs(mixL), std::abs(mixR));
        if (absPeak > limiterEnv_) limiterEnv_ = absPeak;
        else limiterEnv_ += limRel * (absPeak - limiterEnv_);

        float limGain = 1.0f;
        if (limiterEnv_ > limThresh) {
            const float over = limiterEnv_ - limThresh;
            const float head = limCeiling - limThresh;
            limGain = (limThresh + head * (over / (over + head))) / limiterEnv_;
        }

        const float l = std::clamp(mixL * limGain, -0.95f, 0.95f);
        const float r = std::clamp(mixR * limGain, -0.95f, 0.95f);
        outL[n] = l;
        outR[n] = r;
        waveRing_[static_cast<size_t>(waveWritePos_ & 255)] = 0.5f * (l + r);
        waveWritePos_ = (waveWritePos_ + 1) & 255;
        blockPeak = std::max(blockPeak, std::max(std::abs(l), std::abs(r)));
    }

    for (auto& v : voices_) {
        if (!v.active) continue;
        if (!v.held && !v.sustained && !v.hammer.busy() && v.pluckRemaining < 1e-4f) {
            bool anyEnergy = false;
            for (int m = 0; m < std::min(v.modal.numModes, 8); ++m) {
                if (std::abs(v.modal.re[static_cast<size_t>(m)]) > 1e-5f) { anyEnergy = true; break; }
            }
            if (!anyEnergy) v.active = false;
        }
    }

    int curVis = visPublishedIdx_.load(std::memory_order_relaxed);
    int writeVis = 1 - curVis;
    VisualTelemetry& vt = visBuffers_[static_cast<size_t>(writeVis)];
    vt.activeVoices = (fxBankL_ && fxBankL_->numModes > 0) ? 1 : 0;
    vt.peakLevel = blockPeak;
    vt.lastStrikeVertex = lastStrikeVertex_;
    strikeFlash_ = std::max(0.0f, strikeFlash_ - 0.015f * (static_cast<float>(numFrames) / 128.0f));
    vt.strikeFlash = strikeFlash_;

    int trigStart = (waveWritePos_ - 256) & 255;
    for (int s = 1; s < 128; ++s) {
        float prev = waveRing_[static_cast<size_t>((trigStart + s - 1) & 255)];
        float cur = waveRing_[static_cast<size_t>((trigStart + s) & 255)];
        if (prev <= 0.0f && cur > 0.0f) { trigStart = (trigStart + s) & 255; break; }
    }
    for (int i = 0; i < kVisualWaveSamples; ++i) {
        vt.waveform[static_cast<size_t>(i)] = waveRing_[static_cast<size_t>((trigStart + i) & 255)];
    }

    if (fxBankL_ && fxBankL_->numModes > 0) {
        const int cnt = std::min(fxBankL_->numModes, kVisualModeCount);
        vt.activeModeCount = cnt;
        for (int m = 0; m < cnt; ++m) {
            const size_t i = static_cast<size_t>(m);
            const float eL = std::hypot(fxBankL_->re[i], fxBankL_->im[i]);
            const float eR = (fxBankR_ && m < fxBankR_->numModes) ? std::hypot(fxBankR_->re[i], fxBankR_->im[i]) : eL;
            vt.modeEnergy[i] = 0.5f * (eL + eR) * 3.2f;
        }
        for (int m = cnt; m < kVisualModeCount; ++m) vt.modeEnergy[static_cast<size_t>(m)] = 0.0f;
    } else {
        vt.activeModeCount = 0;
        vt.modeEnergy.fill(0.0f);
    }
    visPublishedIdx_.store(writeVis, std::memory_order_release);
}

} // namespace ff::dsp
