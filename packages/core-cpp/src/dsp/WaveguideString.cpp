#include "formant/dsp/WaveguideString.hpp"
#include <algorithm>
#include <cmath>

namespace ff::dsp {

void WaveguideString::configure(double freqHz,
                                double sampleRate,
                                float inharmonicity,
                                float dampingScale) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    bowSampleRate = static_cast<float>(sr);
    const double f = std::clamp(freqHz, 24.0, sr * 0.42);
    const double period = sr / f;
    const double omega0 = 2.0 * 3.14159265358979323846 * f / sr;

    // Strictly passive loop loss (< 1.0) tuned for authentic acoustic guitar sustain & mellow highs
    double baseLoss = std::pow(0.9962, 180.0 / std::max(f, 45.0));
    baseLoss = std::pow(baseLoss, std::clamp(static_cast<double>(dampingScale), 0.15, 3.0));
    lossGain = static_cast<float>(std::clamp(baseLoss, 0.90, 0.9958));
    dampingCoeff = std::clamp(0.048f + 0.16f * dampingScale * static_cast<float>(f / 1100.0), 0.035f, 0.50f);

    // 2-stage cascaded 1st-order allpass dispersion for piano-string stiffness inharmonicity
    const float ap = std::clamp(inharmonicity, 0.0f, 1.0f) * 0.34f;
    apCoeff = ap;
    const double a = static_cast<double>(ap);
    const double psiAp = std::atan2(a * std::sin(omega0), 1.0 + a * std::cos(omega0));
    const double apPhaseDelay = 2.0 * (1.0 - 2.0 * psiAp / std::max(omega0, 1e-9));

    const double c = static_cast<double>(dampingCoeff);
    const double lpPhaseDelay = std::atan2(c * std::sin(omega0), 1.0 - c * std::cos(omega0)) / std::max(omega0, 1e-9);

    delaySamples = static_cast<float>(
        std::clamp(period - apPhaseDelay - lpPhaseDelay, 4.0, static_cast<double>(kMaxDelay - 8)));
    baseDelaySamples = delaySamples;
    phaseOffset = static_cast<float>(apPhaseDelay + lpPhaseDelay);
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
    if (lastWasBowed) {
        buf.fill(0.0f);
        writePos = 0;
        lpState = 0.0f;
        apState = 0.0f;
        apInPrev = 0.0f;
        ap2State = 0.0f;
        ap2InPrev = 0.0f;
        lastWasBowed = false;
    }
    // 3rd-order Lagrange fractional delay read centered around [i0, i0+1]
    float rPos = static_cast<float>(writePos) - delaySamples;
    while (rPos < 0.0f) rPos += static_cast<float>(kMaxDelay);

    const int i0 = static_cast<int>(std::floor(rPos));
    const float d = rPos - static_cast<float>(i0);

    auto readAt = [&](int idx) -> float {
        return buf[static_cast<size_t>(idx & (kMaxDelay - 1))];
    };

    const float ym1 = readAt(i0 - 1);
    const float z0  = readAt(i0);
    const float z1  = readAt(i0 + 1);
    const float z2  = readAt(i0 + 2);

    const float dm1 = d - 1.0f;
    const float dm2 = d - 2.0f;
    const float dp1 = d + 1.0f;
    const float delayed = (-d * dm1 * dm2 / 6.0f) * ym1
                        + (dp1 * dm1 * dm2 / 2.0f) * z0
                        + (-dp1 * d * dm2 / 2.0f) * z1
                        + (dp1 * d * dm1 / 6.0f) * z2;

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

float WaveguideString::processBowedSample(float bowVelocity,
                                          float bowBite,
                                          float bowPosRatio,
                                          float rosinNoise,
                                          bool bowed,
                                          bool damped,
                                          float sharedBridgeVel) noexcept {
    if (!lastWasBowed) {
        buf.fill(0.0f);
        nutWritePos = 0;
        bridgeWritePos = 0;
        bowBridgeLp = 0.0f;
        apState = 0.0f;
        apInPrev = 0.0f;
        ap2State = 0.0f;
        ap2InPrev = 0.0f;
        bowDcIn = 0.0f;
        bowDcOut = 0.0f;
        bowVelEnv = 0.0f;
        lastWasBowed = true;
    }

    auto readLagrangeSlice = [&](int baseOffset, int cap, int wPos, float delay) noexcept -> float {
        float rPos = static_cast<float>(wPos) - delay;
        while (rPos < 0.0f) rPos += static_cast<float>(cap);
        const int i0 = static_cast<int>(std::floor(rPos));
        const float d = rPos - static_cast<float>(i0);

        auto wrap = [cap](int idx) noexcept -> int {
            int r = idx % cap;
            return (r < 0) ? (r + cap) : r;
        };

        const float ym1 = buf[static_cast<size_t>(baseOffset + wrap(i0 - 1))];
        const float z0  = buf[static_cast<size_t>(baseOffset + wrap(i0))];
        const float z1  = buf[static_cast<size_t>(baseOffset + wrap(i0 + 1))];
        const float z2  = buf[static_cast<size_t>(baseOffset + wrap(i0 + 2))];

        const float dm1 = d - 1.0f;
        const float dm2 = d - 2.0f;
        const float dp1 = d + 1.0f;
        return (-d * dm1 * dm2 / 6.0f) * ym1
             + (dp1 * dm1 * dm2 / 2.0f) * z0
             + (-dp1 * d * dm2 / 2.0f) * z1
             + (dp1 * d * dm1 / 6.0f) * z2;
    };

    const float sr = std::max(bowSampleRate, 8000.0f);
    const float ratio = std::clamp(std::isfinite(bowPosRatio) ? bowPosRatio : 0.14f, 0.07f, 0.25f);
    // In bowed mode, enforce a mild compliant bridge lowpass (at least 0.26) so the short
    // bow->bridge segment does not ring on 3*f0..6*f0 harmonics, compensating its exact extra
    // lowpass phase delay against the configured delaySamples so fundamental pitch stays exact.
    const float dc = damped ? std::min(dampingCoeff + 0.28f, 0.85f) : std::max(dampingCoeff, 0.22f);
    const float extraLp = std::max(0.0f, dc - dampingCoeff);
    const float extraLpDelay = extraLp / std::max(1.0f - dc, 0.15f);
    const float totalSeg = std::clamp(delaySamples - extraLpDelay, 6.0f, static_cast<float>(kBowNutCap + kBowBridgeCap - 16));
    const float dBridge = std::clamp(totalSeg * ratio, 2.2f, std::min(static_cast<float>(kBowBridgeCap - 4), totalSeg - 2.2f));
    const float dNut = std::clamp(totalSeg - dBridge, 2.2f, static_cast<float>(kBowNutCap - 4));

    // Read round-trip delayed waves from bridge half-loop and nut half-loop
    const float delayedBridgeRaw = readLagrangeSlice(kBowNutCap, kBowBridgeCap, bridgeWritePos, dBridge);
    const float delayedNutRaw = readLagrangeSlice(0, kBowNutCap, nutWritePos, dNut);

    // Bridge-side dispersion + brightness/damping lowpass + fixed-end inversion (-gBridge)
    float ap1 = apCoeff * delayedBridgeRaw + apInPrev - apCoeff * apState;
    apInPrev = delayedBridgeRaw;
    apState = ap1;
    float apOut = apCoeff * ap1 + ap2InPrev - apCoeff * ap2State;
    ap2InPrev = ap1;
    ap2State = apOut;

    bowBridgeLp = bowBridgeLp + (1.0f - dc) * (apOut - bowBridgeLp);

    float gBridge = damped ? (lossGain * 0.955f) : lossGain;
    gBridge = std::min(gBridge, kMaxScatterSum - kBridgeTransmission);
    const float bridgeIn = std::isfinite(sharedBridgeVel) ? std::clamp(sharedBridgeVel, -1.0f, 1.0f) : 0.0f;
    const float vBridgeArriving = -gBridge * bowBridgeLp + (kBridgeTransmission * 25.0f) * bridgeIn;

    // Nut-side fixed-end inversion (-gNut) with zero phase delay
    const float gNut = damped ? 0.962f : 0.9968f;
    const float vNutArriving = -gNut * delayedNutRaw;

    // Smooth bow engagement/disengagement envelope (~8ms attack, ~22ms release)
    const float targetEnv = bowed ? 1.0f : 0.0f;
    const float tau = bowed ? 0.008f : 0.022f;
    const float envK = 1.0f - std::exp(-1.0f / (sr * tau));
    bowVelEnv += (targetEnv - bowVelEnv) * envK;

    const float vBowTarget = (std::isfinite(bowVelocity) ? bowVelocity : 0.25f) * bowVelEnv;
    const float noise = (std::isfinite(rosinNoise) ? rosinNoise : 0.0f) * bowVelEnv;
    const float vIn = vBridgeArriving + vNutArriving;
    const float dv = (vBowTarget + noise) - vIn;

    // J.O. Smith / STK bowed-string stick-slip reflection curve:
    // High sticking reflectance near dv -> 0 transitions smoothly to sliding slip on the negative-resistance branch.
    const float bite = std::clamp(std::isfinite(bowBite) ? bowBite : 0.5f, 0.10f, 0.98f);
    const float vScale = std::max(0.05f, std::abs(vBowTarget));
    const float slope = 0.52f + 0.38f * bite;
    const float offset = 0.60f - 0.12f * bite;
    const float arg = std::abs(dv) * slope / vScale + offset;
    const float inv = 1.0f / std::max(arg, 0.50f);
    const float stickRefl = std::clamp(inv * inv * inv * inv, 0.025f, 0.94f);
    const float R = bowVelEnv * stickRefl;
    const float deltaV = dv * R;

    float vToBridge = std::clamp(vNutArriving + deltaV, -2.0f, 2.0f);
    float vToNut = std::clamp(vBridgeArriving + deltaV, -2.0f, 2.0f);
    if (!std::isfinite(vToBridge) || !std::isfinite(vToNut)) {
        reset();
        return 0.0f;
    }

    buf[static_cast<size_t>(nutWritePos)] = vToNut;
    nutWritePos = (nutWritePos + 1 < kBowNutCap) ? (nutWritePos + 1) : 0;

    buf[static_cast<size_t>(kBowNutCap + bridgeWritePos)] = vToBridge;
    bridgeWritePos = (bridgeWritePos + 1 < kBowBridgeCap) ? (bridgeWritePos + 1) : 0;

    // Bridge force output passed through 1st-order 18Hz DC-blocking HPF
    const float dcR = std::exp(-2.0f * 3.14159265f * 18.0f / sr);
    const float rawBridgeForce = bowBridgeLp;
    const float filtered = rawBridgeForce - bowDcIn + dcR * bowDcOut;
    bowDcIn = rawBridgeForce;
    bowDcOut = std::isfinite(filtered) ? std::clamp(filtered, -2.0f, 2.0f) : 0.0f;
    lastOut = bowDcOut;
    return bowDcOut;
}

} // namespace ff::dsp
