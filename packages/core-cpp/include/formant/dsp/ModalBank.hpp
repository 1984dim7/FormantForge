#pragma once

#include "formant/common/Simd4f.hpp"
#include <array>
#include <cstdint>

namespace ff::dsp {

constexpr int kMaxModes = 160;
constexpr int kMaxSpatialSlots = 512;
constexpr int kMaxMeshVertices = 4096;
constexpr int kUvGridSize = 16; // 16x16 = 256 UV lookup cells

// Pre-allocated, immutable-while-active modal bank consumed lock-free by the audio thread.
struct alignas(16) ModalBankData {
    int numModes = 0;
    int numVertices = 0;
    int numSpatialSlots = 0;
    int bridgeSlot = 0;
    double meanFreqHz = 220.0;

    std::array<float, kMaxModes> freqHz{};
    std::array<float, kMaxModes> dampingRate{};
    std::array<float, kMaxModes> leftGain{};
    std::array<float, kMaxModes> rightGain{};
    std::array<float, kMaxModes> bridgeGain{};

    // Spatial modal weights: [slot * kMaxModes + mode]
    std::array<float, kMaxSpatialSlots * kMaxModes> spatialGains{};
    // Maps any mesh vertexId (0..numVertices-1) to a spatial slot (0..numSpatialSlots-1)
    std::array<uint16_t, kMaxMeshVertices> vertexToSlot{};
    // 16x16 UV grid cell -> spatial slot for continuous (strikeU, strikeV) addressing
    std::array<uint16_t, kUvGridSize * kUvGridSize> uvGridToSlot{};
};

// Per-voice Structure-of-Arrays complex phasor resonator bank (16-byte SIMD aligned).
struct alignas(16) VoiceModalBank {
    int numModes = 0;
    alignas(16) std::array<float, kMaxModes> re{};
    alignas(16) std::array<float, kMaxModes> im{};
    alignas(16) std::array<float, kMaxModes> baseCos{};
    alignas(16) std::array<float, kMaxModes> baseSin{};
    alignas(16) std::array<float, kMaxModes> baseTheta{}; // unbent pole angle (rad/sample)
    alignas(16) std::array<float, kMaxModes> baseDecay{}; // pole radius
    alignas(16) std::array<float, kMaxModes> cosRot{};
    alignas(16) std::array<float, kMaxModes> sinRot{};
    alignas(16) std::array<float, kMaxModes> excGain{};
    alignas(16) std::array<float, kMaxModes> outL{};
    alignas(16) std::array<float, kMaxModes> outR{};

    void clearState() noexcept {
        re.fill(0.0f);
        im.fill(0.0f);
    }

    // Steps all modes for 1 audio sample using Simd4f and returns stereo output + voice energy.
    inline void stepSample(float inputForce,
                           float nonlinearPitchShift,
                           float& outSampleL,
                           float& outSampleR,
                           float& outEnergyAccum) noexcept {
        const int simdEnd = (numModes + 3) & ~3;
        const simd::Float4 vForce = simd::Float4::splat(inputForce);
        const simd::Float4 vShift = simd::Float4::splat(nonlinearPitchShift);

        simd::Float4 accL = simd::Float4::zero();
        simd::Float4 accR = simd::Float4::zero();
        simd::Float4 accE = simd::Float4::zero();

        for (int m = 0; m < simdEnd; m += 4) {
            simd::Float4 vr = simd::Float4::load(&re[m]);
            simd::Float4 vi = simd::Float4::load(&im[m]);
            simd::Float4 vc = simd::Float4::load(&cosRot[m]);
            simd::Float4 vs = simd::Float4::load(&sinRot[m]);

            if (nonlinearPitchShift != 0.0f) {
                // Amplitude-dependent modal frequency shimmer preserving stability
                simd::Float4 dPhase = vShift;
                simd::Float4 cEff = simd::Float4::negMulAdd(vc, vs, dPhase);
                simd::Float4 sEff = simd::Float4::mulAdd(vs, vc, dPhase);
                vc = cEff;
                vs = sEff;
            }

            simd::Float4 vg = simd::Float4::load(&excGain[m]);
            // z_next = (c + j s) * z + g * F
            simd::Float4 newRe = simd::Float4::mulAdd(
                simd::Float4::negMulAdd(vr * vc, vi, vs), vg, vForce);
            simd::Float4 newIm = simd::Float4::mulAdd(vr * vs, vi, vc);

            newRe.store(&re[m]);
            newIm.store(&im[m]);

            simd::Float4 wL = simd::Float4::load(&outL[m]);
            simd::Float4 wR = simd::Float4::load(&outR[m]);
            accL = simd::Float4::mulAdd(accL, newIm, wL);
            accR = simd::Float4::mulAdd(accR, newIm, wR);
            accE = simd::Float4::mulAdd(accE, newIm, newIm);
        }

        outSampleL = accL.hsum();
        outSampleR = accR.hsum();
        outEnergyAccum += accE.hsum();
    }
};

} // namespace ff::dsp
