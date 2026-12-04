#include "formant/dsp/AcousticSpace.hpp"
#include <algorithm>
#include <cmath>

namespace ff::dsp {

namespace {
constexpr float kSpeedOfSound = 343.0f;
constexpr float kInvSqrt8 = 0.35355339059f; // Exact 1/sqrt(8) unitary Hadamard normalization
} // namespace

AcousticSpace::AcousticSpace() noexcept
    : bufs_(std::make_unique<DelayBuffers>()) {}

void AcousticSpace::prepare(double sampleRate) noexcept {
    sampleRate_ = std::max(sampleRate, 8000.0);
    curRoomType_ = -1;
    curRoomSize_ = -1.0f;
    curRoomDecay_ = -2.0f;
    reset();
    configure(static_cast<int>(RoomType::RecitalStudio), 1.0f);
}

void AcousticSpace::reset() noexcept {
    if (bufs_) {
        bufs_->erBufL.fill(0.0f);
        bufs_->erBufR.fill(0.0f);
        for (int c = 0; c < kFdnCh; ++c) {
            bufs_->fdnBuf[static_cast<size_t>(c)].fill(0.0f);
        }
    }
    erWritePos_ = 0;
    erLpL_ = 0.0f;
    erLpR_ = 0.0f;
    for (int c = 0; c < kFdnCh; ++c) {
        fdnWrite_[static_cast<size_t>(c)] = 0;
        fdnLp_[static_cast<size_t>(c)] = 0.0f;
    }
}

void AcousticSpace::configure(int roomType, float roomSize, float roomDecay) noexcept {
    const int rType = std::clamp(roomType, 0, 7);
    const float rSize = std::clamp(std::isfinite(roomSize) ? roomSize : 1.0f, 0.5f, 2.0f);
    const bool useContinuous = (roomDecay >= 0.0f);
    const float rDecay = useContinuous ? std::clamp(std::isfinite(roomDecay) ? roomDecay : 0.45f, 0.0f, 1.0f) : -1.0f;
    if (rType == curRoomType_ && std::abs(rSize - curRoomSize_) < 1e-4f && std::abs(rDecay - curRoomDecay_) < 1e-4f) return;

    curRoomType_ = rType;
    curRoomSize_ = rSize;
    curRoomDecay_ = rDecay;

    // Room physical dimensions (width, depth, height in meters) & RT60 [s]
    struct RoomDims {
        float width;
        float depth;
        float height;
        float rt60;
        float wallAbsorb; // higher = warmer / darker reflections
        float erScale;
        float fdnScale;
    };
    constexpr std::array<RoomDims, 8> kProfiles = {{
        { 3.0f,  3.0f,  2.5f, 0.10f, 0.90f, 0.00f, 0.00f }, // 0: Anechoic Chamber (Dry Direct)
        { 4.8f,  3.8f,  2.8f, 0.48f, 0.42f, 0.52f, 0.24f }, // 1: Wooden Workshop
        { 9.5f,  7.2f,  4.2f, 1.05f, 0.34f, 0.44f, 0.36f }, // 2: Recital Studio
        { 22.0f, 14.0f, 10.0f, 1.95f, 0.28f, 0.36f, 0.48f }, // 3: Concert Hall
        { 34.0f, 18.0f, 16.0f, 3.20f, 0.16f, 0.28f, 0.58f }, // 4: Stone Cathedral
        { 2.8f,  2.4f,  2.4f, 0.22f, 0.74f, 0.38f, 0.14f }, // 5: Recording Booth (foam-damped)
        { 3.4f,  2.6f,  2.6f, 0.95f, 0.09f, 0.62f, 0.46f }, // 6: Tiled Bathroom (bright ceramic)
        { 18.0f, 12.0f, 8.5f, 1.75f, 0.12f, 0.40f, 0.50f }  // 7: Concrete Warehouse
    }};

    const RoomDims& baseProf = kProfiles[static_cast<size_t>(rType)];
    const float sr = static_cast<float>(sampleRate_);
    float W = baseProf.width * rSize;
    float D = baseProf.depth * rSize;
    float H = baseProf.height * rSize;
    float wallAbsorb = baseProf.wallAbsorb;
    float erScale = baseProf.erScale;
    float fdnScale = baseProf.fdnScale;
    float rt60 = std::max(0.08f, baseProf.rt60 * (0.65f + 0.35f * rSize));
    float directDist = std::clamp(1.2f * rSize, 0.6f, 4.5f);

    if (useContinuous && rType > 0) {
        struct WallMat {
            float absorb;
            float er;
            float fdn;
            float rtMult;
        };
        auto resolveWallMat = [](int rt) noexcept -> WallMat {
            switch (rt) {
                case 5:  return { 0.74f, 0.36f, 0.16f, 0.42f }; // Foam / Absorptive
                case 1:
                case 3:  return { 0.38f, 0.46f, 0.36f, 0.92f }; // Wood / Timber
                case 2:  return { 0.32f, 0.44f, 0.38f, 1.00f }; // Studio / Treated Plaster
                case 7:  return { 0.14f, 0.44f, 0.50f, 1.30f }; // Concrete / Steel
                case 4:
                case 6:
                default: return { 0.10f, 0.48f, 0.56f, 1.55f }; // Stone / Tile
            }
        };
        const WallMat wm = resolveWallMat(rType);
        const float sizeNorm = std::clamp((rSize - 0.5f) / 1.5f, 0.0f, 1.0f);
        W = 2.6f * std::pow(13.0f, sizeNorm);
        D = W * (0.72f + 0.12f * rDecay);
        H = std::clamp(2.3f + (W * 0.34f) * (0.55f + 0.90f * rDecay), 2.2f, 18.0f);
        wallAbsorb = wm.absorb;
        erScale = wm.er;
        fdnScale = wm.fdn;
        rt60 = std::clamp((0.18f + 2.6f * std::pow(rDecay, 1.4f)) * (0.55f + 0.75f * sizeNorm) * wm.rtMult, 0.10f, 4.8f);
        directDist = std::clamp(0.75f + 2.8f * sizeNorm, 0.6f, 4.5f);
    }

    // 6 first-order Image-Source early reflection path differences:
    // 0: Floor, 1: Left wall, 2: Right wall, 3: Ceiling / lid, 4: Rear wall, 5: Front wall
    const std::array<float, 6> pathL = {{
        1.15f,
        W * 0.48f,
        W * 0.68f,
        H * 0.72f,
        D * 0.62f,
        D * 0.85f
    }};
    const std::array<float, 6> pathR = {{
        1.20f,
        W * 0.66f,
        W * 0.46f,
        H * 0.75f,
        D * 0.65f,
        D * 0.82f
    }};
    const std::array<float, 6> panBiasL = {{ 0.50f, 0.78f, 0.24f, 0.52f, 0.62f, 0.38f }};

    const float reflBase = 1.0f - wallAbsorb * 0.45f;
    for (int i = 0; i < 6; ++i) {
        const float dL = std::max(0.15f, pathL[static_cast<size_t>(i)] - directDist * 0.35f);
        const float dR = std::max(0.15f, pathR[static_cast<size_t>(i)] - directDist * 0.35f);
        const int sampL = std::clamp(static_cast<int>((dL / kSpeedOfSound) * sr), 4, kMaxErSamples - 4);
        const int sampR = std::clamp(static_cast<int>((dR / kSpeedOfSound) * sr), 4, kMaxErSamples - 4);
        const float atten = reflBase / (1.0f + 0.14f * std::max(dL, dR));
        const float pb = panBiasL[static_cast<size_t>(i)];
        erTaps_[static_cast<size_t>(i)] = {
            sampL,
            sampR,
            atten * pb * 0.42f,
            atten * (1.0f - pb) * 0.42f
        };
    }

    const float rawErDamp = std::clamp(wallAbsorb, 0.08f, 0.82f);
    const float rawFdnAir = std::clamp(0.16f + wallAbsorb * 0.50f, 0.10f, 0.76f);
    const float srScale = 48000.0f / sr;
    erDampCoeff_ = std::pow(rawErDamp, srScale);
    fdnAirCoeff_ = std::pow(rawFdnAir, srScale);
    erMixWeight_ = erScale;
    fdnMixWeight_ = fdnScale;

    // 8 mutually prime delay lengths scaled by room dimensions (mean free path L_mfp = 4V / S)
    const float mfp = (2.0f * W * D * H) / std::max(1.0f, W * D + W * H + D * H);
    const float baseSec = std::clamp(mfp / kSpeedOfSound, 0.008f, 0.065f);
    constexpr std::array<float, kFdnCh> kRatios = {{ 0.61f, 0.73f, 0.89f, 1.03f, 1.19f, 1.37f, 1.57f, 1.79f }};

    for (int c = 0; c < kFdnCh; ++c) {
        const float delaySec = baseSec * kRatios[static_cast<size_t>(c)];
        const int dSamples = std::clamp(static_cast<int>(delaySec * sr) | 1, 31, kMaxFdnSamples - 8);
        fdnDelay_[static_cast<size_t>(c)] = dSamples;

        // Exact RT60 amplitude decay per round-trip: g = 10^(-3 * T_delay / RT60)
        const double g = std::pow(10.0, -3.0 * (static_cast<double>(dSamples) / sampleRate_) / static_cast<double>(rt60));
        // Clamp strictly < 1.0 so orthogonal Hadamard matrix remains strictly contractive (passive)
        fdnGain_[static_cast<size_t>(c)] = static_cast<float>(std::clamp(g, 0.10, 0.9935));
    }
}

void AcousticSpace::processSample(float inL, float inR, float wetMix, float& outL, float& outR) noexcept {
    const float mix = std::clamp(wetMix, 0.0f, 1.0f);
    if (curRoomType_ <= 0 || mix < 0.001f || !bufs_) {
        outL = inL;
        outR = inR;
        return;
    }

    auto flushDenorm = [](float x) noexcept -> float {
        return (std::abs(x) < 1e-24f) ? 0.0f : x;
    };

    // 1. Write input into Image-Source Early Reflection buffer
    bufs_->erBufL[static_cast<size_t>(erWritePos_)] = flushDenorm(inL);
    bufs_->erBufR[static_cast<size_t>(erWritePos_)] = flushDenorm(inR);

    float sumErL = 0.0f;
    float sumErR = 0.0f;
    for (int i = 0; i < 6; ++i) {
        const ErTap& t = erTaps_[static_cast<size_t>(i)];
        const int rL = (erWritePos_ - t.delayL) & (kMaxErSamples - 1);
        const int rR = (erWritePos_ - t.delayR) & (kMaxErSamples - 1);
        sumErL += bufs_->erBufL[static_cast<size_t>(rL)] * t.gainL;
        sumErR += bufs_->erBufR[static_cast<size_t>(rR)] * t.gainR;
    }
    erWritePos_ = (erWritePos_ + 1) & (kMaxErSamples - 1);

    // Wall reflection absorption lowpass
    erLpL_ = flushDenorm(erLpL_ + (1.0f - erDampCoeff_) * (sumErL - erLpL_));
    erLpR_ = flushDenorm(erLpR_ + (1.0f - erDampCoeff_) * (sumErR - erLpR_));

    // 2. Read 8 delay lines + apply air-absorption lowpass + decay gain
    std::array<float, kFdnCh> x{};
    for (int c = 0; c < kFdnCh; ++c) {
        const size_t cu = static_cast<size_t>(c);
        const int wp = fdnWrite_[cu];
        const int rp = (wp - fdnDelay_[cu] + kMaxFdnSamples) & (kMaxFdnSamples - 1);
        const float raw = bufs_->fdnBuf[cu][static_cast<size_t>(rp)];
        fdnLp_[cu] = flushDenorm(fdnLp_[cu] + (1.0f - fdnAirCoeff_) * (raw - fdnLp_[cu]));
        x[cu] = fdnLp_[cu] * fdnGain_[cu];
    }

    // 3. Unitary 8-point Fast Walsh-Hadamard Transform (norm-preserving orthogonal scattering)
    for (int i = 0; i < 8; i += 2) {
        const float a = x[static_cast<size_t>(i)];
        const float b = x[static_cast<size_t>(i + 1)];
        x[static_cast<size_t>(i)] = a + b;
        x[static_cast<size_t>(i + 1)] = a - b;
    }
    for (int i = 0; i < 8; i += 4) {
        for (int j = 0; j < 2; ++j) {
            const float a = x[static_cast<size_t>(i + j)];
            const float b = x[static_cast<size_t>(i + j + 2)];
            x[static_cast<size_t>(i + j)] = a + b;
            x[static_cast<size_t>(i + j + 2)] = a - b;
        }
    }
    for (int j = 0; j < 4; ++j) {
        const float a = x[static_cast<size_t>(j)];
        const float b = x[static_cast<size_t>(j + 4)];
        x[static_cast<size_t>(j)] = (a + b) * kInvSqrt8;
        x[static_cast<size_t>(j + 4)] = (a - b) * kInvSqrt8;
    }

    // Inject stereo dry + early reflections into orthogonal FDN tanks
    const float injL = (inL + erLpL_ * 0.5f) * 0.32f;
    const float injR = (inR + erLpR_ * 0.5f) * 0.32f;
    for (int c = 0; c < kFdnCh; ++c) {
        const size_t cu = static_cast<size_t>(c);
        const float inj = (c & 1) ? injR : injL;
        float nxt = x[cu] + inj;
        if (!std::isfinite(nxt)) nxt = 0.0f;
        nxt = flushDenorm(std::clamp(nxt, -4.0f, 4.0f));
        bufs_->fdnBuf[cu][static_cast<size_t>(fdnWrite_[cu])] = nxt;
        fdnWrite_[cu] = (fdnWrite_[cu] + 1) & (kMaxFdnSamples - 1);
    }

    // Balanced stereo extraction from odd/even FDN channels
    const float fdnOutL = (x[0] - x[2] + x[4] - x[6]) * 0.42f;
    const float fdnOutR = (x[1] - x[3] + x[5] - x[7]) * 0.42f;

    const float spaceL = erLpL_ * erMixWeight_ + fdnOutL * fdnMixWeight_;
    const float spaceR = erLpR_ * erMixWeight_ + fdnOutR * fdnMixWeight_;

    const float dryGain = 1.0f - 0.18f * mix;
    outL = inL * dryGain + spaceL * mix;
    outR = inR * dryGain + spaceR * mix;
}

} // namespace ff::dsp
