#pragma once

#include <array>
#include <memory>

namespace ff::dsp {

// Lock-free, zero-allocation physical room & acoustic radiation space simulator:
// - 6-surface Image-Source Early Reflections (floor, side walls, rear, ceiling, front/lid)
// - Strictly passive 8-channel normalized Hadamard Feedback Delay Network (FDN)
//   with air-absorption & wall-damping lowpass filters.
class AcousticSpace {
public:
    static constexpr int kMaxErSamples = 32768;  // > 170 ms @ 192 kHz (power of 2)
    static constexpr int kFdnCh = 8;
    static constexpr int kMaxFdnSamples = 32768; // > 170 ms @ 192 kHz (power of 2)

    enum class RoomType : int {
        AnechoicLab       = 0,
        Workshop          = 1,
        RecitalStudio     = 2,
        ConcertHall       = 3,
        StoneCathedral    = 4,
        RecordingBooth    = 5,
        TiledRoom         = 6,
        ConcreteWarehouse = 7
    };

    AcousticSpace() noexcept;
    ~AcousticSpace() = default;

    AcousticSpace(const AcousticSpace&) = delete;
    AcousticSpace& operator=(const AcousticSpace&) = delete;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // RT-safe configuration (no allocations). Recomputes tap delays & decay coefficients
    // only when roomType, roomSize, or roomDecay changes.
    // roomDecay < 0.0f uses legacy discrete room profiles; >= 0.0f uses continuous room-axis simulation.
    void configure(int roomType, float roomSize, float roomDecay = -1.0f) noexcept;

    void processSample(float inL, float inR, float wetMix, float& outL, float& outR) noexcept;

private:
    struct ErTap {
        int delayL = 48;
        int delayR = 64;
        float gainL = 0.0f;
        float gainR = 0.0f;
    };

    struct DelayBuffers {
        std::array<float, kMaxErSamples> erBufL{};
        std::array<float, kMaxErSamples> erBufR{};
        std::array<std::array<float, kMaxFdnSamples>, kFdnCh> fdnBuf{};
    };

    double sampleRate_ = 48000.0;
    int curRoomType_ = -1;
    float curRoomSize_ = -1.0f;
    float curRoomDecay_ = -2.0f;

    std::unique_ptr<DelayBuffers> bufs_;

    int erWritePos_ = 0;
    std::array<ErTap, 6> erTaps_{};
    float erDampCoeff_ = 0.35f;
    float erLpL_ = 0.0f;
    float erLpR_ = 0.0f;

    std::array<int, kFdnCh> fdnWrite_{};
    std::array<int, kFdnCh> fdnDelay_{};
    std::array<float, kFdnCh> fdnGain_{};
    std::array<float, kFdnCh> fdnLp_{};
    float fdnAirCoeff_ = 0.30f;
    float erMixWeight_ = 0.45f;
    float fdnMixWeight_ = 0.35f;
};

} // namespace ff::dsp
