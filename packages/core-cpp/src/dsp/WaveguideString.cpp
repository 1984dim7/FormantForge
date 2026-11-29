#include "formant/dsp/WaveguideString.hpp"
#include <algorithm>
#include <cmath>

namespace ff::dsp {

void WaveguideString::configure(double freqHz,
                                double sampleRate,
                                float inharmonicity,
                                float dampingScale) noexcept {
    double f = std::clamp(freqHz, 24.0, sampleRate * 0.42);
    double period = sampleRate / f;

    // 1st-order allpass dispersion filter for piano-string stiffness inharmonicity
    float ap = std::clamp(inharmonicity, 0.0f, 1.0f) * 0.42f;
    apCoeff = ap;
    double apPhaseDelay = (1.0 - ap) / (1.0 + ap);
    double lpPhaseDelay = 0.25;

    delaySamples = static_cast<float>(
        std::clamp(period - apPhaseDelay - lpPhaseDelay, 4.0, static_cast<double>(kMaxDelay - 8)));
    baseDelaySamples = delaySamples;
    phaseOffset = static_cast<float>(apPhaseDelay + lpPhaseDelay);

    // Strictly passive loop loss (< 1.0)
    double baseLoss = std::pow(0.9968, 220.0 / std::max(f, 40.0));
    baseLoss = std::pow(baseLoss, std::clamp(static_cast<double>(dampingScale), 0.15, 3.0));
    lossGain = static_cast<float>(std::clamp(baseLoss, 0.90, 0.9994));
    dampingCoeff = std::clamp(0.14f + 0.28f * dampingScale * static_cast<float>(f / 1000.0), 0.06f, 0.72f);
}

void WaveguideString::retune(float freqRatio) noexcept {
    const float r = std::isfinite(freqRatio) ? std::clamp(freqRatio, 0.05f, 20.0f) : 1.0f;
    const float d = (baseDelaySamples + phaseOffset) / r - phaseOffset;
    delaySamples = std::clamp(d, 4.0f, static_cast<float>(kMaxDelay - 8));
}

float WaveguideString::processSample(float excitation,
                                     float bodyVelocityFeedback,
                                     bool damped,
                                     float sharedBridgeVel) noexcept {
    // 3rd-order Lagrange fractional delay read
    float rPos = static_cast<float>(writePos) - delaySamples;
    while (rPos < 0.0f) rPos += static_cast<float>(kMaxDelay);

    int i0 = static_cast<int>(rPos);
    float frac = rPos - static_cast<float>(i0);

    auto readAt = [&](int idx) -> float {
        return buf[static_cast<size_t>(idx & (kMaxDelay - 1))];
    };

    float y0 = readAt(i0);
    float y1 = readAt(i0 + 1);
    float y2 = readAt(i0 + 2);
    float y3 = readAt(i0 + 3);

    float ym1 = y0, z0 = y1, z1 = y2, z2 = y3;
    float d = frac;
    float c0 = z0;
    float c1 = (z1 - ym1) * 0.5f + (z0 - z1) * 0.0f;
    float dm1 = d - 1.0f;
    float dm2 = d - 2.0f;
    float dp1 = d + 1.0f;
    float delayed = (-d * dm1 * dm2 / 6.0f) * ym1
                  + (dp1 * dm1 * dm2 / 2.0f) * z0
                  + (-dp1 * d * dm2 / 2.0f) * z1
                  + (dp1 * d * dm1 / 6.0f) * z2;
    (void)c0;
    (void)c1;

    // 1st-order passive allpass dispersion: y[n] = a * x[n] + x[n-1] - a * y[n-1]
    float apOut = apCoeff * delayed + apInPrev - apCoeff * apState;
    apInPrev = delayed;
    apState = apOut;

    // Passive 1-pole bridge/string loss lowpass
    float g = damped ? (lossGain * 0.962f) : lossGain;
    // Passive scattering junction: reflection gain + bridge transmission < 0.999.
    g = std::min(g, kMaxScatterSum - kBridgeTransmission);
    float dc = damped ? std::min(dampingCoeff + 0.25f, 0.85f) : dampingCoeff;
    lpState = lpState + (1.0f - dc) * (apOut - lpState);

    // Passive bridge coupling: inject bounded fraction of body velocity (strictly clamped)
    float clampedFb = std::clamp(bodyVelocityFeedback, -0.025f, 0.025f);
    float bridgeIn = std::isfinite(sharedBridgeVel) ? std::clamp(sharedBridgeVel, -1.0f, 1.0f) : 0.0f;
    float sympathetic = kBridgeTransmission * bridgeIn;
    float nextSample = std::clamp(excitation + lpState * g + clampedFb + sympathetic, -2.0f, 2.0f);
    if (!std::isfinite(nextSample)) {
        reset();
        return 0.0f;
    }

    buf[static_cast<size_t>(writePos)] = nextSample;
    writePos = (writePos + 1) & (kMaxDelay - 1);
    lastOut = nextSample;
    return nextSample;
}

} // namespace ff::dsp
