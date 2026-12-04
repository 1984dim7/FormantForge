#pragma once

#include "formant/common/Simd4f.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace ff::dsp {

constexpr int kMaxModes = 160;
constexpr int kMaxSpatialSlots = 512;
constexpr int kMaxMeshVertices = 4096;
constexpr int kUvGridSize = 16; // 16x16 = 256 UV lookup cells
constexpr uint8_t kModeFlagCavity = 1u;
constexpr uint8_t kModeFlagTail = 2u;

// Pre-allocated, immutable-while-active modal bank consumed lock-free by the audio thread.
struct alignas(16) ModalBankData {
    int numModes = 0;
    int numVertices = 0;
    int numSpatialSlots = 0;
    int bridgeSlot = 0;
    double meanFreqHz = 220.0;
    float globalMaxGain = 1.0f;
    float physGlobalMaxGain = 1.0f;
    float surfaceRoughness = 0.5f;
    float surfaceHardness = 0.5f;
    float bodyYoungsModulusPa = 6.9e10f;
    float bodyPoissonRatio = 0.33f;
    uint8_t isAxisymmetric = 0;

    std::array<float, kMaxModes> freqHz{};
    std::array<float, kMaxModes> dampingRate{};
    std::array<float, kMaxModes> leftGain{};
    std::array<float, kMaxModes> rightGain{};
    std::array<float, kMaxModes> bridgeGain{};
    std::array<float, kMaxModes> eigenvectorScale{};
    std::array<uint8_t, kMaxModes> modeFlags{};

    // Spatial modal weights: [slot * kMaxModes + mode] (Normal + 2 orthonormal tangent axes)
    std::array<float, kMaxSpatialSlots * kMaxModes> spatialGains{};
    std::array<float, kMaxSpatialSlots * kMaxModes> spatialGainsT1{};
    std::array<float, kMaxSpatialSlots * kMaxModes> spatialGainsT2{};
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
    // Modified coupled form stores (r*cos(theta) - 1) instead of r*cos(theta) so float32
    // keeps full mantissa precision near theta -> 0 at 96/192 kHz sample rates.
    alignas(16) std::array<float, kMaxModes> baseCosMinus1{};
    alignas(16) std::array<float, kMaxModes> baseSin{};
    alignas(16) std::array<float, kMaxModes> baseTheta{}; // unbent pole angle (rad/sample)
    alignas(16) std::array<float, kMaxModes> baseDecay{}; // pole radius
    alignas(16) std::array<float, kMaxModes> cosRotMinus1{};
    alignas(16) std::array<float, kMaxModes> sinRot{};
    alignas(16) std::array<float, kMaxModes> excGain{};
    alignas(16) std::array<float, kMaxModes> outL{};
    alignas(16) std::array<float, kMaxModes> outR{};
    alignas(16) std::array<float, kMaxModes> physDispW{};
    alignas(16) std::array<float, kMaxModes> physVelW{};

    void clearState() noexcept {
        re.fill(0.0f);
        im.fill(0.0f);
    }

    // Steps all modes for 1 audio sample using Simd4f and returns stereo output + voice energy.
    // nonlinearPitchShift applies a relative pitch shift via unitary Cayley frequency modulation.
    inline void stepSample(float inputForce,
                           float nonlinearPitchShift,
                           float& outSampleL,
                           float& outSampleR,
                           float& outEnergyAccum) noexcept {
        const int simdEnd = (numModes + 3) & ~3;
        const simd::Float4 vForce = simd::Float4::splat(inputForce);
        const bool applyPitchShift = (nonlinearPitchShift != 0.0f);
        const float relShift = applyPitchShift ? std::clamp(nonlinearPitchShift, -0.06f, 0.06f) : 0.0f;

        simd::Float4 accL = simd::Float4::zero();
        simd::Float4 accR = simd::Float4::zero();
        simd::Float4 accE = simd::Float4::zero();
        const simd::Float4 vOne = simd::Float4::splat(1.0f);

        for (int m = 0; m < simdEnd; m += 4) {
            const size_t ms = static_cast<size_t>(m);
            simd::Float4 vr = simd::Float4::load(&re[ms]);
            simd::Float4 vi = simd::Float4::load(&im[ms]);
            simd::Float4 vcM1 = simd::Float4::load(&cosRotMinus1[ms]);
            simd::Float4 vs = simd::Float4::load(&sinRot[ms]);

            if (applyPitchShift) {
                // Proportional per-mode unitary Cayley rotation: theta_shift = baseTheta * relShift
                alignas(16) float rcM1[4];
                alignas(16) float rs[4];
                for (int lane = 0; lane < 4; ++lane) {
                    const float t = std::clamp(0.5f * baseTheta[ms + static_cast<size_t>(lane)] * relShift, -0.12f, 0.12f);
                    const float t2 = t * t;
                    const float inv = 1.0f / (1.0f + t2);
                    rcM1[lane] = (-2.0f * t2) * inv;
                    rs[lane] = (2.0f * t) * inv;
                }
                const simd::Float4 vRotCM1 = simd::Float4::load(rcM1);
                const simd::Float4 vRotS = simd::Float4::load(rs);
                const simd::Float4 cM1Eff = simd::Float4::negMulAdd(
                    simd::Float4::mulAdd(vcM1 + vRotCM1, vcM1, vRotCM1), vs, vRotS);
                const simd::Float4 sEff = simd::Float4::mulAdd(
                    simd::Float4::mulAdd(vs, vs, vRotCM1), vcM1 + vOne, vRotS);
                vcM1 = cM1Eff;
                vs = sEff;
            }

            simd::Float4 vg = simd::Float4::load(&excGain[ms]);
            // Modified coupled form:
            // re_next = re + (re * (c - 1) - im * s) + g * F
            // im_next = im + (re * s + im * (c - 1))
            const simd::Float4 deltaRe = simd::Float4::negMulAdd(vr * vcM1, vi, vs);
            const simd::Float4 newRe = simd::Float4::mulAdd(vr + deltaRe, vg, vForce);
            const simd::Float4 deltaIm = simd::Float4::mulAdd(vr * vs, vi, vcM1);
            const simd::Float4 newIm = vi + deltaIm;

            newRe.store(&re[ms]);
            newIm.store(&im[ms]);

            simd::Float4 wL = simd::Float4::load(&outL[ms]);
            simd::Float4 wR = simd::Float4::load(&outR[ms]);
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
