#pragma once

#include <array>

namespace ff::dsp {

// Real-time safe, lock-free 1D aero-acoustic waveguide bore for AirJet (open-open flute)
// and SingleReed (closed-open clarinet/reed) coupled to 3D FEM tube wall modes.
struct WaveguideBore {
    static constexpr int kMaxDelay = 4096;

    std::array<float, kMaxDelay> boreBuf{};
    std::array<float, kMaxDelay> jetBuf{};
    int writePos = 0;
    int jetWritePos = 0;

    float boreDelaySamples = 180.0f;
    float jetDelaySamples = 40.0f;
    float lpState = 0.0f;
    float prevOut = 0.0f;
    float jetDc = 0.0f;
    float dcIn = 0.0f;
    float dcOut = 0.0f;
    float lossGain = 0.992f;
    float dampingCoeff = 0.22f;
    float dcR = 0.996f;
    float jetDcK = 0.004f;
    float baseBoreDelaySamples = 180.0f;
    float phaseOffset = 0.38f;

    void reset() noexcept {
        boreBuf.fill(0.0f);
        jetBuf.fill(0.0f);
        writePos = 0;
        jetWritePos = 0;
        lpState = 0.0f;
        prevOut = 0.0f;
        jetDc = 0.0f;
        dcIn = 0.0f;
        dcOut = 0.0f;
    }

    void configure(double freqHz, double sampleRate, bool isReed, float dampingScale) noexcept;
    // RT-safe: scales the configured pitch by freqRatio (>0) via the bore delay length.
    void retune(float freqRatio) noexcept;
    float processSample(bool isReed,
                        float breathEnv,
                        float focusOrStiffness,
                        float noiseSample,
                        float wallFeedback) noexcept;
};

} // namespace ff::dsp
