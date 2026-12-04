#include "formant/dsp/WaveguideBore.hpp"
#include <algorithm>
#include <cmath>

namespace ff::dsp {

namespace {

inline float readFractional(const std::array<float, WaveguideBore::kMaxDelay>& buf,
                            int writePos,
                            float delaySamples) noexcept {
    float rPos = static_cast<float>(writePos) - delaySamples;
    while (rPos < 0.0f) rPos += static_cast<float>(WaveguideBore::kMaxDelay);

    const int i0 = static_cast<int>(std::floor(rPos));
    const float d = rPos - static_cast<float>(i0);

    auto readAt = [&](int idx) -> float {
        return buf[static_cast<size_t>(idx & (WaveguideBore::kMaxDelay - 1))];
    };

    // 3rd-order Lagrange interpolation centered around [i0, i0+1]:
    // evaluates exactly to buf[i0] at d == 0 and buf[i0+1] at d == 1.
    const float ym1 = readAt(i0 - 1);
    const float z0  = readAt(i0);
    const float z1  = readAt(i0 + 1);
    const float z2  = readAt(i0 + 2);

    const float dm1 = d - 1.0f;
    const float dm2 = d - 2.0f;
    const float dp1 = d + 1.0f;
    return (-d * dm1 * dm2 / 6.0f) * ym1
         + (dp1 * dm1 * dm2 / 2.0f) * z0
         + (-dp1 * d * dm2 / 2.0f) * z1
         + (dp1 * d * dm1 / 6.0f) * z2;
}

} // namespace

void WaveguideBore::configure(double freqHz,
                              double sampleRate,
                              bool isReed,
                              float dampingScale) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double f = std::clamp(freqHz, 35.0, sr * 0.35);

    const double baseLoss = isReed ? 0.968 : 0.986;
    const double dampPow = std::clamp(static_cast<double>(dampingScale), 0.15, 3.0);
    lossGain = static_cast<float>(std::clamp(std::pow(baseLoss, 0.25 + 0.25 * dampPow), 0.85, 0.992));
    dampingCoeff = std::clamp(0.24f + 0.20f * dampingScale * static_cast<float>(f / 1200.0), 0.14f, 0.72f);

    const double omega0 = 2.0 * 3.14159265358979323846 * f / sr;
    const double c = static_cast<double>(dampingCoeff);
    const double lpPhaseDelay = std::atan2(c * std::sin(omega0), 1.0 - c * std::cos(omega0)) / std::max(omega0, 1e-9);
    phaseOffset = static_cast<float>(lpPhaseDelay);

    if (isReed) {
        // Closed-open reed bore: half period with open-bell sign inversion -> f0, 3f0, 5f0
        const double period = (sr / (2.0 * f)) - lpPhaseDelay;
        boreDelaySamples = static_cast<float>(std::clamp(period, 4.0, static_cast<double>(kMaxDelay - 8)));
        jetDelaySamples = 4.0f;
    } else {
        // Open-open flute bore: full round-trip period -> exact f0, 2f0, 3f0
        const double totalPeriod = (sr / f) - lpPhaseDelay;
        boreDelaySamples = static_cast<float>(std::clamp(totalPeriod, 4.0, static_cast<double>(kMaxDelay - 8)));
        jetDelaySamples = 4.0f;
    }

    baseBoreDelaySamples = boreDelaySamples;

    const double wc30 = 2.0 * 3.14159265358979323846 * 30.0 / sr;
    dcR = static_cast<float>(std::exp(-wc30));
    jetDcK = static_cast<float>(1.0 - std::exp(-wc30));
}

void WaveguideBore::retune(float freqRatio) noexcept {
    const float r = std::isfinite(freqRatio) ? std::clamp(freqRatio, 0.05f, 20.0f) : 1.0f;
    const float d = (baseBoreDelaySamples + phaseOffset) / r - phaseOffset;
    boreDelaySamples = std::clamp(d, 4.0f, static_cast<float>(kMaxDelay - 8));
}

float WaveguideBore::processSample(bool isReed,
                                    float breathEnv,
                                    float focusOrStiffness,
                                    float noiseSample,
                                    float wallFeedback) noexcept {
    float boreDelayed = readFractional(boreBuf, writePos, boreDelaySamples);

    // Passive 1-pole reflection lowpass filter at open bore termination
    lpState = lpState + (1.0f - dampingCoeff) * (boreDelayed - lpState);
    float reflected = lpState * lossGain;
    float fb = std::clamp(wallFeedback, -0.015f, 0.015f);

    float nextWave = 0.0f;
    float radiated = 0.0f;

    if (!isReed) {
        // AirJet (Flute): gentle cubic saturation sustaining cleanly on fundamental f0
        float embouchureIn = reflected + noiseSample * (0.025f * breathEnv + 0.002f) + fb;
        jetDc += jetDcK * (embouchureIn - jetDc);
        float jetAc = embouchureIn - jetDc;

        float x = std::clamp(jetAc * 1.15f, -1.05f, 1.05f);
        float jetNonlin = x - 0.333333f * x * x * x;
        float jetGain = breathEnv * (0.26f + 0.14f * focusOrStiffness);

        nextWave = std::clamp(0.84f * reflected + jetGain * jetNonlin + noiseSample * (0.015f * breathEnv), -1.2f, 1.2f);
        radiated = 0.65f * reflected + 0.35f * nextWave;
    } else {
        // SingleReed (Clarinet): open bell reflects inverted wave (-reflected)
        float pMinus = -reflected;
        float mouthP = breathEnv * (0.76f + 0.28f * focusOrStiffness)
                     + noiseSample * (0.018f * breathEnv);
        float dp = mouthP - pMinus;
        float rTable = std::clamp(0.24f + (0.42f + 0.28f * focusOrStiffness) * std::abs(dp), 0.20f, 0.95f);
        nextWave = std::clamp(mouthP - rTable * dp + fb, -1.2f, 1.2f);
        radiated = (0.65f * reflected + 0.35f * nextWave) * 1.45f;
    }

    prevOut = nextWave;
    boreBuf[static_cast<size_t>(writePos)] = nextWave;
    writePos = (writePos + 1) & (kMaxDelay - 1);

    // Local DC blocker on radiated pressure
    float radDc = radiated - dcIn + dcR * dcOut;
    dcIn = radiated;
    dcOut = radDc;
    return std::clamp(radDc, -1.0f, 1.0f);
}

} // namespace ff::dsp
