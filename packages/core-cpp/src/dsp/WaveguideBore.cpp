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

    int i0 = static_cast<int>(rPos);
    float f = rPos - static_cast<float>(i0);
    float y0 = buf[static_cast<size_t>(i0 & (WaveguideBore::kMaxDelay - 1))];
    float y1 = buf[static_cast<size_t>((i0 + 1) & (WaveguideBore::kMaxDelay - 1))];
    return y0 + f * (y1 - y0);
}

} // namespace

void WaveguideBore::configure(double freqHz,
                              double sampleRate,
                              bool isReed,
                              float dampingScale) noexcept {
    double f = std::clamp(freqHz, 35.0, sampleRate * 0.35);
    double lpPhaseDelay = 0.38;

    if (isReed) {
        // Closed-open reed bore: half period with open-bell sign inversion -> f0, 3f0, 5f0
        double period = (sampleRate / (2.0 * f)) - lpPhaseDelay;
        boreDelaySamples = static_cast<float>(std::clamp(period, 4.0, static_cast<double>(kMaxDelay - 8)));
        jetDelaySamples = 4.0f;
    } else {
        // Open-open flute bore: full round-trip period -> exact f0, 2f0, 3f0
        double totalPeriod = (sampleRate / f) - lpPhaseDelay;
        boreDelaySamples = static_cast<float>(std::clamp(totalPeriod, 4.0, static_cast<double>(kMaxDelay - 8)));
        jetDelaySamples = 4.0f;
    }

    baseBoreDelaySamples = boreDelaySamples;

    double baseLoss = isReed ? 0.968 : 0.986;
    double dampPow = std::clamp(static_cast<double>(dampingScale), 0.15, 3.0);
    lossGain = static_cast<float>(std::clamp(std::pow(baseLoss, 0.25 + 0.25 * dampPow), 0.85, 0.992));
    dampingCoeff = std::clamp(0.24f + 0.20f * dampingScale * static_cast<float>(f / 1200.0), 0.14f, 0.72f);
}

void WaveguideBore::retune(float freqRatio) noexcept {
    const float r = std::isfinite(freqRatio) ? std::clamp(freqRatio, 0.05f, 20.0f) : 1.0f;
    const float d = (baseBoreDelaySamples + kPhaseOffset) / r - kPhaseOffset;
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
        jetDc += 0.004f * (embouchureIn - jetDc);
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
    float radDc = radiated - dcIn + 0.996f * dcOut;
    dcIn = radiated;
    dcOut = radDc;
    return std::clamp(radDc, -1.0f, 1.0f);
}

} // namespace ff::dsp
