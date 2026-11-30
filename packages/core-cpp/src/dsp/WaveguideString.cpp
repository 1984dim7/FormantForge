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

    // 2-stage cascaded 1st-order allpass dispersion for piano-string stiffness inharmonicity
    float ap = std::clamp(inharmonicity, 0.0f, 1.0f) * 0.34f;
    apCoeff = ap;
    double apPhaseDelay = 2.0 * (1.0 - ap) / (1.0 + ap);
    double lpPhaseDelay = 0.25;

    delaySamples = static_cast<float>(
        std::clamp(period - apPhaseDelay - lpPhaseDelay, 4.0, static_cast<double>(kMaxDelay - 8)));
    baseDelaySamples = delaySamples;
    phaseOffset = static_cast<float>(apPhaseDelay + lpPhaseDelay);

    // Strictly passive loop loss (< 1.0) tuned for authentic acoustic guitar sustain & mellow highs
    double baseLoss = std::pow(0.9962, 180.0 / std::max(f, 45.0));
    baseLoss = std::pow(baseLoss, std::clamp(static_cast<double>(dampingScale), 0.15, 3.0));
    lossGain = static_cast<float>(std::clamp(baseLoss, 0.90, 0.9958));
    dampingCoeff = std::clamp(0.048f + 0.16f * dampingScale * static_cast<float>(f / 1100.0), 0.035f, 0.50f);
}

void WaveguideString::triggerPluck(float velocity, float hardness, float pluckPosRatio, uint32_t& rng) noexcept {
    const int P = std::clamp(static_cast<int>(std::round(delaySamples)), 8, kMaxDelay - 8);
    const int apex = std::clamp(static_cast<int>(std::round(std::clamp(pluckPosRatio, 0.08f, 0.45f) * P)), 2, P - 2);
    const float h = std::clamp(std::isfinite(hardness) ? hardness : 0.6f, 0.0f, 1.0f);
    const float vel = std::clamp(std::isfinite(velocity) ? velocity : 0.8f, 0.05f, 1.0f);
    const float noiseMix = 0.04f + 0.16f * h;
    const float cosWidth = std::max(2.0f, static_cast<float>(P) * (0.14f - 0.06f * h));
    constexpr float kPiF = 3.14159265358979323846f;

    // 1. Warm acoustic guitar pluck wave: triangular displacement (1/n^2 rolloff + comb notches)
    // + raised-cosine pick-release transient + subtle string-texture micro-noise
    for (int k = 0; k < P; ++k) {
        const float tri = (k < apex)
            ? static_cast<float>(k) / static_cast<float>(apex)
            : static_cast<float>(P - k) / static_cast<float>(P - apex);
        const float dApex = std::abs(static_cast<float>(k - apex));
        const float bump = (dApex < cosWidth) ? (0.5f * (1.0f + std::cos(kPiF * dApex / cosWidth))) : 0.0f;

        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        const float nVal = (static_cast<float>(rng & 0xFFFFu) / 32768.0f) - 1.0f;
        const float raw = 0.72f * (tri - 0.5f) + 0.18f * bump + noiseMix * nVal;
        buf[static_cast<size_t>((writePos - P + k) & (kMaxDelay - 1))] = raw;
    }

    // 2. Finger-flesh vs hard-plectrum smoothing passes
    const int smoothPasses = (h < 0.35f) ? 4 : ((h < 0.70f) ? 2 : 1);
    const float lpAlpha = 0.20f + 0.45f * h;
    for (int pass = 0; pass < smoothPasses; ++pass) {
        float prev = buf[static_cast<size_t>((writePos - 1) & (kMaxDelay - 1))];
        for (int k = 0; k < P; ++k) {
            const size_t idx = static_cast<size_t>((writePos - P + k) & (kMaxDelay - 1));
            prev = prev + lpAlpha * (buf[idx] - prev);
            buf[idx] = prev;
        }
    }

    // 3. Remove DC & normalize peak amplitude for clean passivity
    double sum = 0.0;
    for (int k = 0; k < P; ++k) {
        sum += buf[static_cast<size_t>((writePos - P + k) & (kMaxDelay - 1))];
    }
    const float mean = static_cast<float>(sum / static_cast<double>(P));
    float maxAbs = 1e-6f;
    for (int k = 0; k < P; ++k) {
        const size_t idx = static_cast<size_t>((writePos - P + k) & (kMaxDelay - 1));
        const float v = buf[idx] - mean;
        buf[idx] = v;
        maxAbs = std::max(maxAbs, std::abs(v));
    }
    const float norm = (vel * 0.58f) / maxAbs;
    for (int k = 0; k < P; ++k) {
        const size_t idx = static_cast<size_t>((writePos - P + k) & (kMaxDelay - 1));
        buf[idx] *= norm;
    }

    lpState = 0.0f;
    apState = 0.0f;
    apInPrev = 0.0f;
    ap2State = 0.0f;
    ap2InPrev = 0.0f;
    lastOut = 0.0f;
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

    // 2-stage cascaded 1st-order passive allpass dispersion: y[n] = a * x[n] + x[n-1] - a * y[n-1]
    float ap1 = apCoeff * delayed + apInPrev - apCoeff * apState;
    apInPrev = delayed;
    apState = ap1;
    float apOut = apCoeff * ap1 + ap2InPrev - apCoeff * ap2State;
    ap2InPrev = ap1;
    ap2State = apOut;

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
