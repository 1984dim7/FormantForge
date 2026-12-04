#pragma once

#include <array>
#include <cstdint>

namespace ff::dsp {

// Dispersive 1D Digital Waveguide string with 3rd-order Lagrange fractional delay,
// 1st-order allpass piano stiffness inharmonicity, and strictly passive body coupling.
struct WaveguideString {
    static constexpr int kMaxDelay = 4096;

    std::array<float, kMaxDelay> buf{};
    int writePos = 0;
    float delaySamples = 120.0f;
    float lpState = 0.0f;
    float apState = 0.0f;
    float apInPrev = 0.0f;
    float ap2State = 0.0f;
    float ap2InPrev = 0.0f;
    float apCoeff = 0.0f;
    float lossGain = 0.996f;
    float dampingCoeff = 0.2f;
    float lastOut = 0.0f;
    // Unbent tuning captured by configure() so MPE pitch bend can retune the loop smoothly.
    float baseDelaySamples = 120.0f;
    float phaseOffset = 0.0f;

    // Bowed-string bidirectional split-waveguide POD state (reuses buf[0..3071] nut, [3072..4095] bridge)
    static constexpr int kBowNutCap = 3072;
    static constexpr int kBowBridgeCap = 1024;
    int nutWritePos = 0;
    int bridgeWritePos = 0;
    float bowBridgeLp = 0.0f;
    float bowDcIn = 0.0f;
    float bowDcOut = 0.0f;
    float bowVelEnv = 0.0f;
    float bowSampleRate = 48000.0f;
    bool lastWasBowed = false;

    // Passive scattering bridge junction constants.
    // kBridgeTransmission: max fraction of the shared (tanh-bounded) bridge velocity injected
    // into the loop per sample. Reflection gain + transmission is kept strictly < kMaxScatterSum.
    static constexpr float kBridgeTransmission = 0.0006f;
    static constexpr float kMaxScatterSum = 0.999f;

    // Sum of squared samples over the most recent loop period (diagnostic / telemetry).
    float loopEnergy() const noexcept {
        int n = static_cast<int>(delaySamples) + 2;
        if (n > kMaxDelay) n = kMaxDelay;
        float e = 0.0f;
        for (int i = 1; i <= n; ++i) {
            float x = buf[static_cast<size_t>((writePos - i) & (kMaxDelay - 1))];
            e += x * x;
        }
        return e;
    }

    void reset() noexcept {
        buf.fill(0.0f);
        writePos = 0;
        lpState = 0.0f;
        apState = 0.0f;
        apInPrev = 0.0f;
        ap2State = 0.0f;
        ap2InPrev = 0.0f;
        lastOut = 0.0f;
        nutWritePos = 0;
        bridgeWritePos = 0;
        bowBridgeLp = 0.0f;
        bowDcIn = 0.0f;
        bowDcOut = 0.0f;
        bowVelEnv = 0.0f;
        lastWasBowed = false;
    }

    void configure(double freqHz, double sampleRate, float inharmonicity, float dampingScale) noexcept;
    // RT-safe: populates the string delay loop with a physical triangular+noise pluck wave at pluckPosRatio.
    void triggerPluck(float velocity, float hardness, float pluckPosRatio, uint32_t& rng) noexcept;
    // RT-safe: scales the configured pitch by freqRatio (>0) by changing the fractional delay only.
    void retune(float freqRatio) noexcept;
    // sharedBridgeVel: previous-sample bridge velocity of all voices, soft-clipped to [-1, 1].
    float processSample(float excitation,
                        float bodyVelocityFeedback,
                        bool damped,
                        float sharedBridgeVel = 0.0f) noexcept;
    // RT-safe: bidirectional bowed-string waveguide with inverting fixed terminations and
    // Friedlander stick-slip scattering at bowPosRatio (prevents DC saturation and tracks pitch).
    float processBowedSample(float bowVelocity,
                             float bowBite,
                             float bowPosRatio,
                             float rosinNoise,
                             bool bowed,
                             bool damped,
                             float sharedBridgeVel = 0.0f) noexcept;
};

} // namespace ff::dsp
