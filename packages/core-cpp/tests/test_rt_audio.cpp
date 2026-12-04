#include "RtSafetyHarness.hpp"
#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

#ifdef _WIN32
// CI diagnostics only: print the SEH code (0xC00000FD stack overflow, 0xC0000005 access violation)
// and where it happened before the process dies, since a crash loses buffered stdout.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
static LONG WINAPI rtTestCrashFilter(EXCEPTION_POINTERS* info) {
    std::fprintf(stderr, "[rt_audio] unhandled exception 0x%08lX at %p\n",
                 static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode),
                 info->ExceptionRecord->ExceptionAddress);
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

using namespace ff;

#define FF_CHECK(cond)                                                                   \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "[FAIL] " << #cond << " at line " << __LINE__ << "\n";          \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

static int testPhysicsModeInvariants() {
    constexpr int kBlock = 128;
    constexpr double kSr = 48000.0;

    // 1. Free-free aluminium plate with statistical tail enabled to verify tail skip + strike-ratio precision.
    InstrumentSpec spec = getFactoryPresetByIndex(0).spec;
    spec.bodyType = BodyGeneratorType::RectangularPlate;
    spec.boundary = BoundaryCondition::FreeFree;
    spec.lengthM = 0.45;
    spec.widthM = 0.30;
    spec.thicknessM = 0.005;
    spec.archHeightM = 0.0;
    spec.edgeTaperRatio = 1.0;
    spec.ribCount = 0;
    spec.ribs.clear();
    spec.cavity.enabled = false;
    spec.stringNetwork.enabled = false;
    spec.material = getMaterialPreset(MaterialId::Aluminum6061);
    spec.maxFemModes = 24;
    spec.statisticalTailModes = 16;
    spec.meshDensity = 12;

    const MeshData mesh = buildParametricInstrumentMesh(spec);
    const ModalSnapshot snap = SparseFemSolver::solve(mesh, spec);
    FF_CHECK(snap.femModeCount >= 6);
    FF_CHECK(static_cast<int>(mesh.vertices.size()) <= dsp::kMaxSpatialSlots);

    int m0 = -1;
    for (int i = 0; i < static_cast<int>(snap.modes.size()); ++i) {
        if (!snap.modes[static_cast<size_t>(i)].isCavityMode &&
            !snap.modes[static_cast<size_t>(i)].isStatisticalTail &&
            snap.modes[static_cast<size_t>(i)].frequencyHz >= 22.0) {
            m0 = i;
            break;
        }
    }
    FF_CHECK(m0 >= 0);
    const double f0 = snap.modes[static_cast<size_t>(m0)].frequencyHz;
    const auto& disp0 = snap.modes[static_cast<size_t>(m0)].vertexNormalDisp;

    int vA = -1, vB = -1;
    float bestMax = 0.0f;
    for (int v = 0; v < static_cast<int>(disp0.size()); ++v) {
        const float a = std::abs(disp0[static_cast<size_t>(v)]);
        if (a > bestMax) {
            bestMax = a;
            vA = v;
        }
        if (a >= 0.30f && a <= 0.65f && vB < 0) {
            vB = v;
        }
    }
    FF_CHECK(vA >= 0 && vB >= 0 && vA != vB);
    const double phiA = std::abs(static_cast<double>(disp0[static_cast<size_t>(vA)]));
    const double phiB = std::abs(static_cast<double>(disp0[static_cast<size_t>(vB)]));
    FF_CHECK(phiA > phiB * 1.3);

    auto renderImpulse = [&](const SynthParams& p, int vertexId, int midiNote, int numBlocks,
                             std::vector<float>& monoOut, bool checkAlloc) -> int {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(kSr);
        eng->loadModalSnapshot(mesh, snap, spec);
        eng->setSynthParams(p);

        std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);
        monoOut.clear();
        monoOut.reserve(static_cast<size_t>(numBlocks) * kBlock);

        eng->strikeVertex(vertexId, 0.5f, midiNote);
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < numBlocks; ++b) {
            eng->processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                if (!std::isfinite(outL[i]) || !std::isfinite(outR[i])) return 1;
                if (std::abs(outL[i]) >= 1.0f || std::abs(outR[i]) >= 1.0f) return 1;
                monoOut.push_back(0.5f * (outL[i] + outR[i]));
            }
        }
        if (checkAlloc && (guard.allocs() != 0 || guard.frees() != 0)) return 1;
        return 0;
    };

    // 2. Zero RT allocations + Coloration invariance under wildly different performance knobs
    SynthParams pClean;
    pClean.physicsMode = true;
    pClean.excitation = ExcitationType::Pluck;
    pClean.stringMix = 0.0f;
    pClean.strikeAngle = 0.0f;
    pClean.pitchTracked = false;
    pClean.brightness = 0.0f;
    pClean.dampingScale = 0.25f;
    pClean.nonlinearity = 0.0f;
    pClean.roomMix = 0.0f;
    pClean.stereoWidth = 0.0f;
    pClean.masterGain = 0.5f;

    SynthParams pWild = pClean;
    pWild.pitchTracked = true;
    pWild.brightness = 1.0f;
    pWild.dampingScale = 2.5f;
    pWild.nonlinearity = 0.9f;
    pWild.roomMix = 0.8f;
    pWild.stereoWidth = 1.5f;

    std::vector<float> wave1, wave2;
    FF_CHECK(renderImpulse(pClean, vA, 48, 200, wave1, true) == 0);
    FF_CHECK(renderImpulse(pWild, vA, 72, 200, wave2, true) == 0);
    float maxDiff = 0.0f;
    for (size_t i = 0; i < wave1.size(); ++i) {
        maxDiff = std::max(maxDiff, std::abs(wave1[i] - wave2[i]));
    }
    std::cout << "[RT] PhysicsMode coloration invariance maxDiff=" << maxDiff << "\n";
    FF_CHECK(maxDiff < 1e-6f);

    // 3. Exact strike-position modal ratio at f0 (Stage 3 foundation)
    std::vector<float> wA, wB;
    FF_CHECK(renderImpulse(pClean, vA, 60, 256, wA, false) == 0);
    FF_CHECK(renderImpulse(pClean, vB, 60, 256, wB, false) == 0);

    auto measureDftAt = [&](const std::vector<float>& buf, double freqHz) -> double {
        const size_t N = buf.size();
        const double wStep = 2.0 * 3.14159265358979323846 * freqHz / kSr;
        double re = 0.0, im = 0.0;
        for (size_t n = 0; n < N; ++n) {
            const double hann = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(n) / static_cast<double>(N - 1)));
            const double s = static_cast<double>(buf[n]) * hann;
            re += s * std::cos(wStep * static_cast<double>(n));
            im -= s * std::sin(wStep * static_cast<double>(n));
        }
        return std::hypot(re, im);
    };

    const double ampA = measureDftAt(wA, f0);
    const double ampB = measureDftAt(wB, f0);
    FF_CHECK(ampA > 1e-3 && ampB > 1e-3);
    const double ratioErrDb = 20.0 * std::log10((ampA / ampB) / (phiA / phiB));
    std::cout << "[RT] PhysicsMode strike-position f0 ratio error = " << ratioErrDb
              << " dB (measured=" << (ampA / ampB) << ", expected=" << (phiA / phiB) << ")\n";
    FF_CHECK(std::abs(ratioErrDb) < 0.2);

    // 4. RevolvedBell with physicsMode = true (tail skip + no artificial doublet detuning)
    {
        FactoryPreset bell = getFactoryPresetByIndex(1);
        const MeshData bMesh = buildParametricInstrumentMesh(bell.spec);
        const ModalSnapshot bSnap = SparseFemSolver::solve(bMesh, bell.spec);
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(kSr);
        eng->loadModalSnapshot(bMesh, bSnap, bell.spec);
        SynthParams bp = bell.synth;
        bp.physicsMode = true;
        bp.masterGain = 0.6f;
        eng->setSynthParams(bp);
        eng->strikeVertex(0, 0.7f, 60);

        std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);
        float bellPeak = 0.0f;
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < 200; ++b) {
            eng->processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                bellPeak = std::max(bellPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
            }
        }
        FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        FF_CHECK(bellPeak > 1e-4f && bellPeak < 1.0f);
    }

    return 0;
}

static int testPhysicalHertzHammer() {
    constexpr int kBlock = 128;
    constexpr double kSr = 48000.0;
    constexpr double kPi = 3.14159265358979323846;

    // (a) Closed-form rigid half-space Hertz contact verification
    struct HertzCase {
        const char* name;
        dsp::PhysicalHammerSpec spec;
    };
    const HertzCase cases[] = {
        {"Steel5mm_4.1g_on_Al", {0.0041, 0.005, 2.0e11, 0.30, 1.0, 6.9e10, 0.33}},
        {"Acrylic8mm_12g_on_Al", {0.012, 0.008, 3.0e9, 0.35, 1.0, 6.9e10, 0.33}},
        {"Rubber10mm_15g_on_Al", {0.015, 0.010, 2.0e7, 0.48, 1.0, 6.9e10, 0.33}},
    };

    for (const auto& hc : cases) {
        const double eStar = dsp::computeHertzEffectiveModulus(
            hc.spec.youngsModulusPa, hc.spec.poissonRatio,
            hc.spec.bodyYoungsModulusPa, hc.spec.bodyPoissonRatio);
        const double kH = dsp::computeHertzStiffness(eStar, hc.spec.tipRadiusM);
        const double v0 = hc.spec.impactSpeedMs;
        const double m = hc.spec.massKg;
        const double deltaMax = std::pow((5.0 * m * v0 * v0) / (4.0 * kH), 0.4);
        const double fMaxExact = kH * std::pow(deltaMax, 1.5);
        // Landau-Lifshitz / Timoshenko analytical Hertz duration: 2.94322 * deltaMax / v0
        const double tauExact = 2.94322 * deltaMax / v0;
        const double impulseExact = 2.0 * m * v0;

        // 1. Engine-rate (48 kHz) integration: impulse conservation, rebound velocity, contact duration
        {
            dsp::HammerExciter hx;
            hx.triggerPhysical(hc.spec);
            const double dt = 1.0 / kSr;
            double impulse = 0.0;
            double peakMeanF = 0.0;
            int activeSteps = 0;
            for (int i = 0; i < 4800 && hx.active; ++i) {
                const double fN = hx.stepPhysical(dt, 0.0, 0.0);
                FF_CHECK(std::isfinite(fN) && fN >= 0.0);
                impulse += fN * dt;
                peakMeanF = std::max(peakMeanF, fN);
                if (fN > 0.0) ++activeSteps;
            }
            FF_CHECK(!hx.active);
            const double tauMeas = static_cast<double>(activeSteps) * dt;
            const double impErr = std::abs(impulse - impulseExact) / impulseExact;
            const double velErr = std::abs(hx.vel + v0) / v0;
            const double tauTol = std::max(2.0 * dt, 0.03 * tauExact);
            std::cout << "[Hertz 48k] " << hc.name
                      << " impErr=" << (impErr * 100.0) << "% velErr=" << (velErr * 100.0)
                      << "% tauMeas=" << (tauMeas * 1e6) << "us (exact=" << (tauExact * 1e6) << "us)"
                      << " peakMean=" << peakMeanF << "N (exact=" << fMaxExact << "N)\n";
            FF_CHECK(impErr < 0.005);
            FF_CHECK(velErr < 0.005);
            FF_CHECK(std::abs(tauMeas - tauExact) <= tauTol);
            if (tauExact > 12.0 * dt) {
                const double fErr = std::abs(peakMeanF - fMaxExact) / fMaxExact;
                FF_CHECK(fErr < 0.015);
            }
        }

        // 2. Time-resolved waveform check (384 kHz) so sub-sample steel/acrylic pulse peaks are also verified
        {
            dsp::HammerExciter hx;
            hx.triggerPhysical(hc.spec);
            const double dtFine = 1.0 / 384000.0;
            double impulse = 0.0;
            double peakF = 0.0;
            int activeSteps = 0;
            for (int i = 0; i < 40000 && hx.active; ++i) {
                const double fN = hx.stepPhysical(dtFine, 0.0, 0.0);
                impulse += fN * dtFine;
                peakF = std::max(peakF, fN);
                if (fN > 0.0) ++activeSteps;
            }
            FF_CHECK(!hx.active);
            const double fErr = std::abs(peakF - fMaxExact) / fMaxExact;
            const double impErr = std::abs(impulse - impulseExact) / impulseExact;
            const double tauMeas = static_cast<double>(activeSteps) * dtFine;
            const double tauTol = std::max(2.0 * dtFine, 0.03 * tauExact);
            std::cout << "[Hertz 384k] " << hc.name
                      << " fErr=" << (fErr * 100.0) << "% impErr=" << (impErr * 100.0)
                      << "% tauErr=" << (std::abs(tauMeas - tauExact) / tauExact * 100.0) << "%\n";
            FF_CHECK(fErr < 0.015);
            FF_CHECK(impErr < 0.005);
            FF_CHECK(std::abs(tauMeas - tauExact) <= tauTol);
        }
    }

    // (b) AudioEngine in physicsMode = true with SI Hertz Hammer on free-free Al 6061 plate
    InstrumentSpec spec = getFactoryPresetByIndex(0).spec;
    spec.bodyType = BodyGeneratorType::RectangularPlate;
    spec.boundary = BoundaryCondition::FreeFree;
    spec.lengthM = 0.45;
    spec.widthM = 0.30;
    spec.thicknessM = 0.005;
    spec.archHeightM = 0.0;
    spec.edgeTaperRatio = 1.0;
    spec.ribCount = 0;
    spec.ribs.clear();
    spec.cavity.enabled = false;
    spec.stringNetwork.enabled = false;
    spec.material = getMaterialPreset(MaterialId::Aluminum6061);
    spec.maxFemModes = 40;
    spec.statisticalTailModes = 0;
    spec.meshDensity = 12;

    const MeshData mesh = buildParametricInstrumentMesh(spec);
    const ModalSnapshot snap = SparseFemSolver::solve(mesh, spec);
    FF_CHECK(snap.femModeCount >= 8);

    int mLo = -1, mHi = -1;
    for (int i = 0; i < static_cast<int>(snap.modes.size()); ++i) {
        const auto& md = snap.modes[static_cast<size_t>(i)];
        if (md.isCavityMode || md.isStatisticalTail || md.frequencyHz < 22.0) continue;
        if (mLo < 0) mLo = i;
        if (md.frequencyHz >= 2500.0 && md.frequencyHz <= 8000.0) {
            mHi = i;
        }
    }
    FF_CHECK(mLo >= 0 && mHi >= 0 && mHi != mLo);
    const double fLo = snap.modes[static_cast<size_t>(mLo)].frequencyHz;
    const double fHi = snap.modes[static_cast<size_t>(mHi)].frequencyHz;

    // Pick a strike vertex where both fLo and fHi have strong participation, plus two vertices (vA, vB) for fLo ratio
    int vStrike = -1, vA = -1, vB = -1;
    double bestJoint = 0.0;
    float bestLo = 0.0f;
    const auto& dLo = snap.modes[static_cast<size_t>(mLo)].vertexNormalDisp;
    const auto& dHi = snap.modes[static_cast<size_t>(mHi)].vertexNormalDisp;
    for (int v = 0; v < static_cast<int>(dLo.size()); ++v) {
        const double aLo = std::abs(static_cast<double>(dLo[static_cast<size_t>(v)]));
        const double aHi = std::abs(static_cast<double>(dHi[static_cast<size_t>(v)]));
        if (aLo * aHi > bestJoint) {
            bestJoint = aLo * aHi;
            vStrike = v;
        }
        if (static_cast<float>(aLo) > bestLo) {
            bestLo = static_cast<float>(aLo);
            vA = v;
        }
        if (aLo >= 0.30 && aLo <= 0.65 && vB < 0) {
            vB = v;
        }
    }
    FF_CHECK(vStrike >= 0 && vA >= 0 && vB >= 0 && vA != vB);

    auto measureDftAt = [&](const std::vector<float>& buf, double freqHz) -> double {
        const size_t N = buf.size();
        const double wStep = 2.0 * kPi * freqHz / kSr;
        double re = 0.0, im = 0.0;
        for (size_t n = 0; n < N; ++n) {
            const double hann = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(N - 1)));
            const double s = static_cast<double>(buf[n]) * hann;
            re += s * std::cos(wStep * static_cast<double>(n));
            im -= s * std::sin(wStep * static_cast<double>(n));
        }
        return std::hypot(re, im);
    };

    auto renderHammerStrike = [&](const dsp::PhysicalHammerSpec& hSpec, int vertexId,
                                  std::vector<float>& monoOut, bool checkRt) -> int {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(kSr);
        eng->loadModalSnapshot(mesh, snap, spec);
        SynthParams p;
        p.physicsMode = true;
        p.excitation = ExcitationType::Hammer;
        p.stringMix = 0.0f;
        p.strikeAngle = 0.0f;
        p.pitchTracked = false;
        p.masterGain = 0.5f;
        eng->setSynthParams(p);
        eng->setPhysicalHammerSpec(hSpec);

        constexpr int kBlocks = 256;
        monoOut.clear();
        monoOut.reserve(static_cast<size_t>(kBlocks) * kBlock);
        std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);

        ff::test::ScopedRtGuard guard;
        eng->strikeVertex(vertexId, 0.8f, 60);
        for (int b = 0; b < kBlocks; ++b) {
            eng->processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                if (!std::isfinite(outL[i]) || !std::isfinite(outR[i])) return 1;
                if (std::abs(outL[i]) >= 1.0f || std::abs(outR[i]) >= 1.0f) return 1;
                monoOut.push_back(0.5f * (outL[i] + outR[i]));
            }
        }
        if (checkRt && (guard.allocs() != 0 || guard.frees() != 0)) return 1;
        return 0;
    };

    // 1. Velocity nonlinearity: v1 = 0.5 m/s vs v2 = 2.0 m/s with acrylic hammer (E = 3 GPa)
    dsp::PhysicalHammerSpec acrylicSlow{0.012, 0.008, 3.0e9, 0.35, 0.5, 6.9e10, 0.33};
    dsp::PhysicalHammerSpec acrylicFast{0.012, 0.008, 3.0e9, 0.35, 2.0, 6.9e10, 0.33};
    std::vector<float> wSlow, wFast;
    FF_CHECK(renderHammerStrike(acrylicSlow, vStrike, wSlow, true) == 0);
    FF_CHECK(renderHammerStrike(acrylicFast, vStrike, wFast, true) == 0);

    const double aLoSlow = measureDftAt(wSlow, fLo);
    const double aLoFast = measureDftAt(wFast, fLo);
    const double aHiSlow = measureDftAt(wSlow, fHi);
    const double aHiFast = measureDftAt(wFast, fHi);
    FF_CHECK(aLoSlow > 1e-4 && aHiSlow > 1e-5);
    const double loRatio = aLoFast / aLoSlow;
    const double hiRatio = aHiFast / aHiSlow;
    const double loRatioDb = 20.0 * std::log10(loRatio);
    std::cout << "[Hertz Engine] v 0.5->2.0 m/s: loRatio=" << loRatio << " (" << loRatioDb << " dB)"
              << ", hiRatio=" << hiRatio << " (fLo=" << fLo << "Hz, fHi=" << fHi << "Hz)\n";
    FF_CHECK(std::abs(loRatioDb - 20.0 * std::log10(4.0)) < 1.5);
    FF_CHECK(hiRatio > loRatio * 1.05);

    // 2. Hammer stiffness spectral brightness: steel (200 GPa) vs soft elastomer (20 MPa)
    dsp::PhysicalHammerSpec steelTip{0.010, 0.006, 2.0e11, 0.30, 1.0, 6.9e10, 0.33};
    dsp::PhysicalHammerSpec softTip{0.010, 0.006, 2.0e7, 0.45, 1.0, 6.9e10, 0.33};
    std::vector<float> wSteel, wSoft;
    FF_CHECK(renderHammerStrike(steelTip, vStrike, wSteel, false) == 0);
    FF_CHECK(renderHammerStrike(softTip, vStrike, wSoft, false) == 0);
    const double brightSteel = measureDftAt(wSteel, fHi) / std::max(measureDftAt(wSteel, fLo), 1e-9);
    const double brightSoft = measureDftAt(wSoft, fHi) / std::max(measureDftAt(wSoft, fLo), 1e-9);
    std::cout << "[Hertz Engine] Spectral tilt fHi/fLo: steel=" << brightSteel << ", soft=" << brightSoft << "\n";
    FF_CHECK(brightSteel > brightSoft * 1.25);

    // 3. Strike-position modal ratio at f0: uncoupled micro-striker limit vs active 2-way compliance
    const double phiA = std::abs(static_cast<double>(dLo[static_cast<size_t>(vA)]));
    const double phiB = std::abs(static_cast<double>(dLo[static_cast<size_t>(vB)]));

    dsp::PhysicalHammerSpec microHammer{0.0002, 0.002, 1.0e10, 0.33, 1.0, 6.9e10, 0.33};
    std::vector<float> wMicroA, wMicroB;
    FF_CHECK(renderHammerStrike(microHammer, vA, wMicroA, false) == 0);
    FF_CHECK(renderHammerStrike(microHammer, vB, wMicroB, false) == 0);
    const double posErrDbMicro = 20.0 * std::log10(
        (measureDftAt(wMicroA, fLo) / std::max(measureDftAt(wMicroB, fLo), 1e-12)) / (phiA / phiB));
    std::cout << "[Hertz Engine] Strike-position f0 ratio (0.2g micro) err=" << posErrDbMicro << " dB\n";
    FF_CHECK(std::abs(posErrDbMicro) < 0.35);

    dsp::PhysicalHammerSpec heavyHammer{0.010, 0.006, 1.0e10, 0.33, 1.0, 6.9e10, 0.33};
    std::vector<float> wHeavyA, wHeavyB;
    FF_CHECK(renderHammerStrike(heavyHammer, vA, wHeavyA, false) == 0);
    FF_CHECK(renderHammerStrike(heavyHammer, vB, wHeavyB, false) == 0);
    const double posErrDbHeavy = 20.0 * std::log10(
        (measureDftAt(wHeavyA, fLo) / std::max(measureDftAt(wHeavyB, fLo), 1e-12)) / (phiA / phiB));
    std::cout << "[Hertz Engine] Strike-position f0 ratio (10g heavy) err=" << posErrDbHeavy << " dB\n";
    FF_CHECK(posErrDbHeavy < posErrDbMicro - 0.3);

    return 0;
}

static int testPhysicalRadiationStage4() {
    constexpr int kBlock = 128;
    constexpr double kSr = 48000.0;
    constexpr double kPi = 3.14159265358979323846;

    InstrumentSpec spec = getFactoryPresetByIndex(0).spec;
    spec.bodyType = BodyGeneratorType::RectangularPlate;
    spec.boundary = BoundaryCondition::FreeFree;
    spec.lengthM = 0.40;
    spec.widthM = 0.030;
    spec.thicknessM = 0.005;
    spec.ribCount = 0;
    spec.ribs.clear();
    spec.cavity.enabled = false;
    spec.stringNetwork.enabled = false;
    spec.material = getMaterialPreset(MaterialId::Aluminum6061);
    spec.minFreqHz = 20.0;
    spec.maxFemModes = 16;
    spec.statisticalTailModes = 0;
    spec.usePhysicalDamping = true;
    spec.usePhysicalRadiation = true;
    spec.useExplicitMicPositions = true;
    spec.explicitMicLM = {0.0, 0.30, 0.0};        // 0 deg on-axis at 30 cm
    spec.explicitMicRM = {0.0, 0.15, 0.259807621}; // 60 deg at 30 cm

    const MeshData barMesh = buildSpecimenBar(spec.lengthM, spec.widthM, spec.thicknessM, 36, 2, 3);
    FF_CHECK(static_cast<int>(barMesh.vertices.size()) <= dsp::kMaxSpatialSlots);
    const ModalSnapshot barSnap = SparseFemSolver::solve(barMesh, spec);
    FF_CHECK(barSnap.femModeCount >= 4);

    double f0 = 0.0;
    for (const auto& md : barSnap.modes) {
        if (!md.isCavityMode && !md.isStatisticalTail && md.frequencyHz >= 20.0) {
            f0 = md.frequencyHz;
            break;
        }
    }
    FF_CHECK(f0 > 80.0);

    // Pick top-face center vertex (largest normal displacement around x~0, y=+h/2)
    int centerVert = 0;
    double bestScore = -1e9;
    for (int v = 0; v < static_cast<int>(barMesh.vertices.size()); ++v) {
        const Vec3& p = barMesh.vertices[static_cast<size_t>(v)];
        if (p.y <= 0.0) continue;
        const double distXZ = std::hypot(p.x, p.z);
        const double score = -distXZ + p.y;
        if (score > bestScore) {
            bestScore = score;
            centerVert = v;
        }
    }

    auto eng = std::make_unique<dsp::AudioEngine>();
    eng->prepare(kSr);
    eng->loadModalSnapshot(barMesh, barSnap, spec);

    SynthParams p;
    p.physicsMode = true;
    p.excitation = ExcitationType::Hammer;
    p.stringMix = 0.0f;
    p.strikeAngle = 0.0f;
    p.pitchTracked = false;
    p.masterGain = 0.5f;
    eng->setSynthParams(p);

    const dsp::PhysicalHammerSpec steelHammer{0.0041, 0.005, 2.0e11, 0.30, 1.0, spec.material.youngsModulusPa, spec.material.poissonRatio};
    eng->setPhysicalHammerSpec(steelHammer);

    constexpr int kBlocks = 512;
    std::vector<float> bufL, bufR;
    bufL.reserve(static_cast<size_t>(kBlocks) * kBlock);
    bufR.reserve(static_cast<size_t>(kBlocks) * kBlock);
    std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);
    float peak = 0.0f;

    ff::test::ScopedRtGuard guard;
    eng->strikeVertex(centerVert, 0.8f, 60);
    for (int b = 0; b < kBlocks; ++b) {
        eng->processBlock(outL.data(), outR.data(), kBlock);
        for (int i = 0; i < kBlock; ++i) {
            FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
            peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
            bufL.push_back(outL[i]);
            bufR.push_back(outR[i]);
        }
    }
    FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
    FF_CHECK(peak > 1e-4f && peak < 1.0f);

    auto measureDftAt = [&](const std::vector<float>& buf, double freqHz) -> double {
        const size_t N = buf.size();
        const double wStep = 2.0 * kPi * freqHz / kSr;
        double re = 0.0, im = 0.0;
        for (size_t n = 0; n < N; ++n) {
            const double hann = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(N - 1)));
            const double s = static_cast<double>(buf[n]) * hann;
            re += s * std::cos(wStep * static_cast<double>(n));
            im -= s * std::sin(wStep * static_cast<double>(n));
        }
        return std::hypot(re, im);
    };

    const double ampL = measureDftAt(bufL, f0);
    const double ampR = measureDftAt(bufR, f0);
    FF_CHECK(ampL > 1e-4 && ampR > 1e-4);
    const double diffDb = 20.0 * std::log10(ampL / ampR);
    const double errDb = diffDb - 20.0 * std::log10(2.0);
    std::cout << "[Stage 4 Radiation] 5x30x400mm Al6061 bar f0=" << f0
              << " Hz: 0deg/60deg=" << diffDb << " dB (expected 6.0206 dB, err=" << errDb << " dB)\n";
    FF_CHECK(std::abs(errDb) < 0.5);

    return 0;
}

int main() {
#ifdef _WIN32
    SetUnhandledExceptionFilter(rtTestCrashFilter);
#endif
    std::cout << std::unitbuf; // progress lines survive a crash
    auto stage = [](const char* what) { std::cout << "[rt_audio] " << what << std::endl; };

    FactoryPreset piano = getFactoryPresetByIndex(0);
    FactoryPreset bell = getFactoryPresetByIndex(1);

    stage("solve piano");
    MeshData meshA = buildParametricInstrumentMesh(piano.spec);
    ModalSnapshot snapA = SparseFemSolver::solve(meshA, piano.spec);

    stage("solve bell");
    MeshData meshB = buildParametricInstrumentMesh(bell.spec);
    ModalSnapshot snapB = SparseFemSolver::solve(meshB, bell.spec);
    stage("engine prepare + load");

    auto engineOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack

    dsp::AudioEngine& engine = *engineOwner;
    engine.prepare(48000.0);
    engine.loadModalSnapshot(meshA, snapA, piano.spec);
    engine.setSynthParams(piano.synth);

    constexpr int kBlock = 128;
    std::vector<float> outL(kBlock, 0.0f);
    std::vector<float> outR(kBlock, 0.0f);

    // Trigger polyphonic chord + 3D vertex strike
    engine.noteOn(48, 0.9f);
    engine.noteOn(55, 0.85f);
    engine.noteOn(64, 0.8f);
    engine.strikeVertex(12, 0.95f, 67);

    float maxAbs = 0.0f;
    stage("render under alloc guard");
    {
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < 400; ++b) {
            if (b == 120) {
                // Live parameter automation on RT side
                SynthParams p = piano.synth;
                p.brightness = 0.85f;
                p.nonlinearity = 0.35f;
                p.stringMix = 0.90f;
                engine.setSynthParams(p);
            }
            if (b == 220) {
                engine.noteOff(48);
                engine.noteOn(72, 0.92f);
            }
            engine.processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                assert(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                maxAbs = std::max(maxAbs, std::max(std::abs(outL[i]), std::abs(outR[i])));
            }
        }
        std::cout << "[RT] Allocations during 400 RT blocks = " << guard.allocs()
                  << ", Frees = " << guard.frees() << "\n";
        assert(guard.allocs() == 0);
        assert(guard.frees() == 0);
    }
    assert(maxAbs > 0.01f && maxAbs < 2.0f);

    // Hot-swap modal bank mid-sound and verify zero RT allocations + bounded output
    engine.loadModalSnapshot(meshB, snapB, bell.spec);
    engine.setSynthParams(bell.synth);

    {
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < 200; ++b) {
            engine.processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                assert(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                assert(std::abs(outL[i]) < 2.0f && std::abs(outR[i]) < 2.0f);
            }
        }
        assert(guard.allocs() == 0);
        assert(guard.frees() == 0);
    }

    dsp::VisualTelemetry vt;
    engine.readVisualTelemetry(vt);
    assert(vt.activeModeCount > 0);

    // Verify AirJet (Obsidian Flute) & SingleReed (Clarinet) zero-alloc RT execution
    FactoryPreset flute = getFactoryPresetByIndex(6);
    MeshData meshFlute = buildParametricInstrumentMesh(flute.spec);
    ModalSnapshot snapFlute = SparseFemSolver::solve(meshFlute, flute.spec);
    engine.allNotesOff();
    engine.loadModalSnapshot(meshFlute, snapFlute, flute.spec);
    engine.setSynthParams(flute.synth);
    engine.noteOn(62, 0.88f);

    float windPeak = 0.0f;
    {
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < 300; ++b) {
            if (b == 150) {
                SynthParams reedP = flute.synth;
                reedP.excitation = ExcitationType::SingleReed;
                engine.setSynthParams(reedP);
                engine.noteOff(62);
                engine.noteOn(57, 0.90f);
            }
            engine.processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                assert(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                windPeak = std::max(windPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
            }
        }
        assert(guard.allocs() == 0);
        assert(guard.frees() == 0);
    }
    assert(windPeak > 0.01f && windPeak < 1.5f);

    // ---- FF-03: passive bridge junction & sympathetic string resonance ----
    stage("FF-03: passive bridge junction & sympathetic string resonanc");
    {
        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshA, snapA, piano.spec);
        SynthParams sp = piano.synth;
        sp.stringMix = 1.0f;
        sp.excitation = ExcitationType::Hammer;
        eng.setSynthParams(sp);
        eng.setSustainPedal(true);

        // Hold C3 then freeze it into a silent-but-held (undamped) voice.
        eng.noteOn(48, 0.5f);
        for (int b = 0; b < 4; ++b) eng.processBlock(outL.data(), outR.data(), kBlock);
        eng.silenceVoice(48);
        const float e0 = eng.voiceStringEnergy(48);
        FF_CHECK(e0 == 0.0f);

        eng.noteOn(60, 1.0f); // strike C4 hard

        constexpr int kBlocks = 2600; // build-up (~1000) + >=1000 decay blocks
        std::vector<float> energy(kBlocks, 0.0f);
        float c3Peak = 0.0f;
        int peakBlock = 0;
        float c4Peak = 0.0f;
        {
            ff::test::ScopedRtGuard guard;
            for (int b = 0; b < kBlocks; ++b) {
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    c4Peak = std::max(c4Peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                }
                FF_CHECK(std::isfinite(eng.getSharedBridgeVelocity()));
                FF_CHECK(std::abs(eng.getSharedBridgeVelocity()) <= 1.0f);
                energy[static_cast<size_t>(b)] = eng.voiceStringEnergy(48);
                FF_CHECK(std::isfinite(energy[static_cast<size_t>(b)]));
                if (energy[static_cast<size_t>(b)] > c3Peak) {
                    c3Peak = energy[static_cast<size_t>(b)];
                    peakBlock = b;
                }
            }
            FF_CHECK(guard.allocs() == 0);
            FF_CHECK(guard.frees() == 0);
        }
        std::cout << "[RT] sympathetic: C3 string energy peak=" << c3Peak << " @block " << peakBlock
                  << ", final=" << energy[kBlocks - 1] << ", outPeak=" << c4Peak << "\n";
        FF_CHECK(c3Peak > 0.0f && std::isfinite(c3Peak));   // resonance induced non-zero vibration
        FF_CHECK(c4Peak < 1.0f);
        FF_CHECK(peakBlock + 1000 <= kBlocks); // at least 1000 blocks of post-peak decay observed
        // Monotone (envelope) decay after the peak: compare 100-block window maxima.
        float prevWin = c3Peak;
        for (int w = peakBlock; w + 100 <= kBlocks; w += 100) {
            float winMax = 0.0f;
            for (int b = w; b < w + 100; ++b) winMax = std::max(winMax, energy[static_cast<size_t>(b)]);
            FF_CHECK(winMax <= prevWin * 1.0001f);
            prevWin = winMax;
        }
        FF_CHECK(energy[kBlocks - 1] < c3Peak);
    }

    // ---- FF-03: worst-case stress: 12 voices, max velocity, sustain on, stringMix = 1 ----
    stage("FF-03: worst-case stress: 12 voices, max velocity, sustain o");
    {
        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshA, snapA, piano.spec);
        SynthParams sp = piano.synth;
        sp.stringMix = 1.0f;
        eng.setSynthParams(sp);
        eng.setSustainPedal(true);
        float peak = 0.0f;
        ff::test::ScopedRtGuard guard;
        for (int b = 0; b < 1500; ++b) {
            if (b % 8 == 0) eng.noteOn(36 + (b / 8 * 7) % 60, 1.0f);
            eng.processBlock(outL.data(), outR.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
            }
        }
        FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        FF_CHECK(peak < 1.0f); // peakDb < 0
        std::cout << "[RT] 12-voice max-velocity sustain stress peak=" << peak << "\n";
    }

    // ---- FF-07: multi-bounce mallet & tremolo roll ----
    stage("FF-07: multi-bounce mallet & tremolo roll");
    {
        // (a) Bounce mode: the exciter delivers 2..5 impacts, each softer than the last.
        {
            dsp::HammerExciter hx;
            hx.trigger(0.9f, 0.6f, 2.0f);
            int impacts = 0;
            bool inContact = false;
            double lastPeak = 0.0, curPeak = 0.0;
            bool decaying = true;
            for (int i = 0; i < 48000 * 2; ++i) {
                const float f = hx.step(1.0 / 48000.0);
                if (f > 0.0f) {
                    if (!inContact) { inContact = true; ++impacts; curPeak = 0.0; }
                    curPeak = std::max(curPeak, static_cast<double>(f));
                } else if (inContact) {
                    inContact = false;
                    if (impacts > 1 && curPeak > lastPeak) decaying = false;
                    lastPeak = curPeak;
                }
            }
            std::cout << "[RT] bounce impacts=" << impacts << "\n";
            FF_CHECK(impacts >= 2 && impacts <= 5);
            FF_CHECK(decaying);
            FF_CHECK(!hx.busy());

            dsp::HammerExciter single;
            single.trigger(0.9f, 0.6f, 0.0f);
            int singleImpacts = 0;
            inContact = false;
            for (int i = 0; i < 48000; ++i) {
                const float f = single.step(1.0 / 48000.0);
                if (f > 0.0f && !inContact) { inContact = true; ++singleImpacts; }
                if (f <= 0.0f) inContact = false;
            }
            FF_CHECK(singleImpacts == 1);
        }

        // (b) Engine: bounce (2 Hz) and held tremolo roll (6 / 18 Hz), Hammer and Pluck.
        const float rates[] = {2.0f, 6.0f, 18.0f};
        const ExcitationType excs[] = {ExcitationType::Hammer, ExcitationType::Pluck};
        for (ExcitationType ex : excs) {
            for (float rate : rates) {
                auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
                dsp::AudioEngine& eng = *engOwner;
                eng.prepare(48000.0);
                eng.loadModalSnapshot(meshA, snapA, piano.spec);
                SynthParams sp = piano.synth;
                sp.excitation = ex;
                sp.rollRate = rate;
                eng.setSynthParams(sp);
                eng.noteOn(60, 1.0f);
                eng.noteOn(64, 1.0f);
                eng.noteOn(67, 1.0f);
                float peak = 0.0f;
                float tailPeak = 0.0f;
                ff::test::ScopedRtGuard guard;
                for (int b = 0; b < 1200; ++b) {
                    if (b == 400) { // live rate automation incl. crossing the 3 Hz boundary
                        SynthParams q = sp;
                        q.rollRate = (rate > 3.0f) ? 1.5f : 12.0f;
                        eng.setSynthParams(q);
                    }
                    if (b == 800) eng.allNotesOff();
                    eng.processBlock(outL.data(), outR.data(), kBlock);
                    for (int i = 0; i < kBlock; ++i) {
                        FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                        const float a = std::max(std::abs(outL[i]), std::abs(outR[i]));
                        peak = std::max(peak, a);
                        if (b >= 1100) tailPeak = std::max(tailPeak, a);
                    }
                }
                FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
                FF_CHECK(peak > 0.01f && peak < 1.0f);
                std::cout << "[RT] roll exc=" << static_cast<int>(ex) << " rate=" << rate
                          << " peak=" << peak << " tail=" << tailPeak << "\n";
            }
        }
    }

    // MPE: continuous per-note pressure / slide / pitch-bend streams under the RT guard.
    {
        const ExcitationType mpeExc[] = {ExcitationType::Bow, ExcitationType::AirJet,
                                         ExcitationType::SingleReed, ExcitationType::Hammer};
        for (ExcitationType ex : mpeExc) {
            auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
            dsp::AudioEngine& eng = *engOwner;
            eng.prepare(48000.0);
            eng.loadModalSnapshot(meshA, snapA, piano.spec);
            SynthParams sp = piano.synth;
            sp.excitation = ex;
            eng.setSynthParams(sp);
            // Initial per-note expression before note-on (MPE convention), three member channels.
            for (int ch = 2; ch <= 4; ++ch) {
                eng.setChannelPressure(ch, 0.3f);
                eng.setChannelSlide(ch, 0.2f * static_cast<float>(ch));
                eng.setChannelPitchBend(ch, 0.0f);
            }
            eng.noteOn(60, 0.9f, -1, 2);
            eng.noteOn(64, 0.9f, -1, 3);
            eng.noteOn(67, 0.9f, -1, 4);
            float peak = 0.0f;
            bool finite = true;
            ff::test::ScopedRtGuard guard;
            for (int b = 0; b < 800; ++b) {
                const float t = static_cast<float>(b) / 800.0f;
                for (int ch = 2; ch <= 4; ++ch) {
                    eng.setChannelPressure(ch, 0.5f + 0.5f * std::sin(6.28318f * (t * 3.0f + 0.1f * ch)));
                    eng.setChannelSlide(ch, 0.5f + 0.5f * std::sin(6.28318f * (t * 2.0f + 0.2f * ch)));
                    eng.setChannelPitchBend(ch, 48.0f * std::sin(6.28318f * t * (1.0f + 0.5f * ch)));
                }
                eng.setChannelPressure(0, 0.8f);
                eng.setChannelSlide(0, 0.5f);
                eng.setChannelPitchBend(0, 0.5f * std::sin(6.28318f * t * 5.0f));
                if (b == 500) {
                    eng.noteOff(60, 2);
                    eng.noteOn(72, 0.8f, -1, 2);
                }
                if (b == 650) eng.setChannelPitchBend(3, std::nanf("")); // sanitised, must not poison DSP
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    if (!std::isfinite(outL[i]) || !std::isfinite(outR[i])) finite = false;
                    peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
            FF_CHECK(finite);
            FF_CHECK(peak > 0.001f && peak < 1.0f);
            std::cout << "[RT] MPE exc=" << static_cast<int>(ex) << " peak=" << peak
                      << " allocs=" << guard.allocs() << " frees=" << guard.frees() << "\n";
        }
    }

    // ---- Worst-case shimmer + low-damping Hammer energy-decay regression ----
    {
        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshB, snapB, bell.spec);
        SynthParams sp = bell.synth;
        sp.excitation = ExcitationType::Hammer;
        sp.nonlinearity = 1.0f;
        sp.dampingScale = 0.15f;
        sp.masterGain = 1.0f;
        eng.setSynthParams(sp);

        eng.noteOn(60, 1.0f);
        eng.noteOn(64, 1.0f);
        eng.noteOn(67, 1.0f);
        eng.noteOn(72, 1.0f);

        double headSq = 0.0;
        double tailSq = 0.0;
        float peak = 0.0f;
        constexpr int kBlocks = 2400;
        {
            ff::test::ScopedRtGuard guard;
            for (int b = 0; b < kBlocks; ++b) {
                if (b == 20) {
                    eng.noteOff(60);
                    eng.noteOff(64);
                    eng.noteOff(67);
                    eng.noteOff(72);
                }
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                    const double e = static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
                    if (b < 200) headSq += e;
                    if (b >= kBlocks - 200) tailSq += e;
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        const double headRms = std::sqrt(headSq / (200.0 * kBlock * 2.0));
        const double tailRms = std::sqrt(tailSq / (200.0 * kBlock * 2.0));
        std::cout << "[RT] shimmer passivity: peak=" << peak
                  << " headRms=" << headRms << " tailRms=" << tailRms << "\n";
        FF_CHECK(peak > 0.01f && peak < 0.94f);
        FF_CHECK(tailRms < headRms * 0.35);
    }

    // AcousticSpace passivity & zero-alloc verification (Recital Studio, Stone Cathedral, Booth, Tiled Room, Warehouse)
    for (int roomMode : {2, 4, 5, 6, 7}) {
        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshB, snapB, bell.spec);
        SynthParams rp = bell.synth;
        rp.excitation = ExcitationType::Pluck;
        rp.roomType = roomMode;
        rp.roomMix = (roomMode == 4) ? 0.65f : 0.35f;
        rp.roomSize = (roomMode == 4) ? 1.4f : 1.0f;
        eng.setSynthParams(rp);

        for (int midi : {52, 59, 64}) {
            eng.noteOn(midi, 0.9f);
        }

        double headSq = 0.0;
        double tailSq = 0.0;
        float roomPeak = 0.0f;
        constexpr int kRoomBlocks = 1400;
        {
            ff::test::ScopedRtGuard roomRtGuard;
            for (int b = 0; b < kRoomBlocks; ++b) {
                if (b == 80) {
                    for (int midi : {52, 59, 64}) {
                        eng.noteOff(midi);
                    }
                }
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    roomPeak = std::max(roomPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                    const double e = static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
                    if (b < 80) headSq += e;
                    if (b >= kRoomBlocks - 120) tailSq += e;
                }
            }
            FF_CHECK(roomRtGuard.allocs() == 0 && roomRtGuard.frees() == 0);
        }
        const double headRms = std::sqrt(headSq / (80.0 * kBlock * 2.0));
        const double tailRms = std::sqrt(tailSq / (120.0 * kBlock * 2.0));
        std::cout << "[RT] roomType=" << roomMode << " passivity: peak=" << roomPeak
                  << " headRms=" << headRms << " tailRms=" << tailRms << "\n";
        FF_CHECK(roomPeak > 0.01f && roomPeak < 0.96f);
        FF_CHECK(tailRms < headRms * 0.6);
    }

    // Acoustic guitar multi-note evenness & no-howling regression (C3..F4 must not spike on C or bleed on F)
    {
        FactoryPreset guitar = getFactoryPresetByIndex(7);
        MeshData meshG = buildParametricInstrumentMesh(guitar.spec);
        ModalSnapshot snapG = SparseFemSolver::solve(meshG, guitar.spec);

        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack

        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshG, snapG, guitar.spec);
        eng.setSynthParams(guitar.synth);

        float minPeak = 1e9f;
        float maxPeak = 0.0f;
        for (int midi : {48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65}) {
            eng.allNotesOff();
            for (int w = 0; w < 20; ++w) eng.processBlock(outL.data(), outR.data(), kBlock);
            eng.noteOn(midi, 0.85f);

            float notePeak = 0.0f;
            double headSq = 0.0;
            double tailSq = 0.0;
            {
                ff::test::ScopedRtGuard gGuard;
                for (int b = 0; b < 600; ++b) {
                    if (b == 120) eng.noteOff(midi);
                    eng.processBlock(outL.data(), outR.data(), kBlock);
                    for (int i = 0; i < kBlock; ++i) {
                        FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                        notePeak = std::max(notePeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                        const double e = static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
                        if (b < 80) headSq += e;
                        if (b >= 500) tailSq += e;
                    }
                }
                FF_CHECK(gGuard.allocs() == 0 && gGuard.frees() == 0);
            }
            const double headRms = std::sqrt(headSq / (80.0 * kBlock * 2.0));
            const double tailRms = std::sqrt(tailSq / (100.0 * kBlock * 2.0));
            FF_CHECK(notePeak > 0.02f && notePeak < 0.94f);
            FF_CHECK(tailRms < headRms * 0.45);
            minPeak = std::min(minPeak, notePeak);
            maxPeak = std::max(maxPeak, notePeak);
        }
        const float ratio = maxPeak / std::max(minPeak, 1e-6f);
        std::cout << "[RT] guitar C3..F4 evenness: minPeak=" << minPeak
                  << " maxPeak=" << maxPeak << " ratio=" << ratio << "\n";
        FF_CHECK(ratio < 2.2f);

        // Sustained (held, NO noteOff) 4-second test for B2, C3, B3, C4, and B3+C4 dyad: must strictly decay with zero howling
        constexpr int kSustBlocks = 1500; // 4.0 seconds @ 48 kHz / 128
        for (int passIdx = 0; passIdx < 5; ++passIdx) {
            eng.allNotesOff();
            for (int w = 0; w < 20; ++w) eng.processBlock(outL.data(), outR.data(), kBlock);
            if (passIdx == 0) eng.noteOn(47, 0.90f);      // B2 sustained
            else if (passIdx == 1) eng.noteOn(48, 0.90f); // C3 sustained
            else if (passIdx == 2) eng.noteOn(59, 0.90f); // B3 sustained
            else if (passIdx == 3) eng.noteOn(60, 0.90f); // C4 sustained
            else {                                        // B3 + C4 dyad sustained together
                eng.noteOn(59, 0.85f);
                eng.noteOn(60, 0.85f);
            }

            double headSq = 0.0;
            double tailSq = 0.0;
            float sustPeak = 0.0f;
            {
                ff::test::ScopedRtGuard sGuard;
                for (int b = 0; b < kSustBlocks; ++b) {
                    eng.processBlock(outL.data(), outR.data(), kBlock);
                    for (int i = 0; i < kBlock; ++i) {
                        FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                        sustPeak = std::max(sustPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                        const double e = static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
                        if (b < 80) headSq += e;
                        if (b >= kSustBlocks - 120) tailSq += e;
                    }
                }
                FF_CHECK(sGuard.allocs() == 0 && sGuard.frees() == 0);
            }
            const double headRms = std::sqrt(headSq / (80.0 * kBlock * 2.0));
            const double tailRms = std::sqrt(tailSq / (120.0 * kBlock * 2.0));
            std::cout << "[RT] guitar sustained B/C pass=" << passIdx << " peak=" << sustPeak
                      << " headRms=" << headRms << " tailRms=" << tailRms << "\n";
            FF_CHECK(sustPeak > 0.02f && sustPeak < 0.94f);
            FF_CHECK(tailRms < headRms * 0.35);
        }
    }

    // Phase 2: Concert Grand Piano Double-Decay & Velocity-Brightness Benchmark
    {
        auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& eng = *engOwner;
        eng.prepare(48000.0);
        eng.loadModalSnapshot(meshA, snapA, piano.spec);
        eng.setSynthParams(piano.synth);

        // 1) Two-stage Weinreich double decay on held C4 (60) over 3.5 s (1300 blocks)
        eng.noteOn(60, 0.92f);
        double sq0 = 0.0, sq1 = 0.0, sq2 = 0.0, sq3 = 0.0;
        int n0 = 0, n1 = 0, n2 = 0, n3 = 0;
        float pianoPeak = 0.0f;
        {
            ff::test::ScopedRtGuard pGuard;
            for (int b = 0; b < 1300; ++b) {
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    pianoPeak = std::max(pianoPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                    const double e = static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
                    if (b >= 2 && b < 16) { sq0 += e; ++n0; }
                    else if (b >= 135 && b < 165) { sq1 += e; ++n1; }
                    else if (b >= 285 && b < 315) { sq2 += e; ++n2; }
                    else if (b >= 1095 && b < 1155) { sq3 += e; ++n3; }
                }
            }
            FF_CHECK(pGuard.allocs() == 0 && pGuard.frees() == 0);
        }
        const double rms0 = std::sqrt(sq0 / std::max(n0 * 2, 1));
        const double rms1 = std::sqrt(sq1 / std::max(n1 * 2, 1));
        const double rms2 = std::sqrt(sq2 / std::max(n2 * 2, 1));
        const double rms3 = std::sqrt(sq3 / std::max(n3 * 2, 1));
        const double promptRate = std::log(std::max(rms0, 1e-12) / std::max(rms1, 1e-12)) / 0.38;
        const double afterRate = std::log(std::max(rms2, 1e-12) / std::max(rms3, 1e-12)) / 2.20;
        std::cout << "[RT] piano C4 double-decay: peak=" << pianoPeak
                  << " promptRate=" << promptRate << "/s afterRate=" << afterRate << "/s\n";
        FF_CHECK(pianoPeak > 0.05f && pianoPeak < 0.94f);
        FF_CHECK(rms3 < rms0 * 0.4);
        FF_CHECK(promptRate > afterRate * 1.15);

        // 2) Stulov felt velocity-brightness benchmark: ff (0.95) vs pp (0.20)
        auto measureCentroidHz = [&](float vel) -> double {
            eng.allNotesOff();
            for (int w = 0; w < 24; ++w) eng.processBlock(outL.data(), outR.data(), kBlock);
            eng.noteOn(60, vel);
            constexpr int kN = 4096;
            std::vector<double> mono(kN, 0.0);
            int pos = 0;
            for (int b = 0; b < 32; ++b) {
                eng.processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock && pos < kN; ++i) {
                    mono[pos++] = 0.5 * (outL[i] + outR[i]);
                }
            }
            double wSum = 0.0, eSum = 0.0;
            const int kMinBin = 12;   // ~140 Hz
            const int kMaxBin = 900;  // ~10.5 kHz
            for (int k = kMinBin; k <= kMaxBin; k += 2) {
                double re = 0.0, im = 0.0;
                const double w = 2.0 * 3.14159265358979323846 * k / static_cast<double>(kN);
                for (int n = 0; n < kN; ++n) {
                    const double win = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * n / (kN - 1)));
                    const double x = mono[n] * win;
                    re += x * std::cos(w * n);
                    im -= x * std::sin(w * n);
                }
                const double mag2 = re * re + im * im;
                const double freq = static_cast<double>(k) * 48000.0 / static_cast<double>(kN);
                wSum += freq * mag2;
                eSum += mag2;
            }
            return (eSum > 1e-18) ? (wSum / eSum) : 0.0;
        };
        const double centroidPP = measureCentroidHz(0.20f);
        const double centroidFF = measureCentroidHz(0.95f);
        std::cout << "[RT] piano Stulov centroid: pp=" << centroidPP
                  << " Hz, ff=" << centroidFF << " Hz (ratio=" << (centroidFF / std::max(centroidPP, 1.0)) << ")\n";
        FF_CHECK(centroidFF > centroidPP * 1.35);
    }

    // Step A: Spatial Percussion mode (playMode=1) — maps MIDI notes to spatial strike U at fixed natural pitch
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset preset = getFactoryPresetByIndex(1); // Bell / Plate percussion
        auto mesh = buildParametricInstrumentMesh(preset.spec);
        auto snap = SparseFemSolver::solve(mesh, preset.spec);
        eng->loadModalSnapshot(mesh, snap, preset.spec);

        SynthParams p = preset.synth;
        p.playMode = 1;
        p.samplerRoot = 60;
        p.excitation = ExcitationType::Hammer;
        eng->setSynthParams(p);

        auto renderNoteSum = [&](int midi, double& outSumDiff) -> int {
            eng->allNotesOff();
            ff::test::ScopedRtGuard guard;
            eng->noteOn(midi, 0.85f);
            double sumDiff = 0.0;
            for (int b = 0; b < 8; ++b) {
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    sumDiff += static_cast<double>(outL[i] - outR[i]) * static_cast<double>(outL[i] - outR[i]);
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
            outSumDiff = sumDiff;
            return 0;
        };

        double edgeDiff = 0.0, centerDiff = 0.0;
        FF_CHECK(renderNoteSum(36, edgeDiff) == 0);
        FF_CHECK(renderNoteSum(60, centerDiff) == 0);
        FF_CHECK(std::abs(edgeDiff - centerDiff) > 1e-8);
    }

    // Step A: Forge -> Sampler mode (playMode=2) — sweet-spot capture, zero-alloc cubic repitch & crossfade loop
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset preset = getFactoryPresetByIndex(0);
        auto mesh = buildParametricInstrumentMesh(preset.spec);
        auto snap = SparseFemSolver::solve(mesh, preset.spec);
        eng->loadModalSnapshot(mesh, snap, preset.spec);

        SynthParams p = preset.synth;
        eng->setSynthParams(p);
        FF_CHECK(eng->captureSweetSpot(60, 0.92f));
        const auto& sb = eng->getPublishedSamplerBuffer();
        FF_CHECK(sb.valid);
        FF_CHECK(sb.numFrames >= 48000);
        FF_CHECK(sb.rootNote == 60);

        p.playMode = 2;
        p.samplerRoot = 60;
        p.samplerAttack = 0.004f;
        p.samplerRelease = 0.15f;
        p.samplerLoop = true;
        eng->setSynthParams(p);

        double lateLoopEnergy = 0.0;
        {
            ff::test::ScopedRtGuard guard;
            eng->noteOn(67, 0.9f); // repitch up a fifth (+7 st)
            for (int b = 0; b < 280; ++b) { // > 2.9s at 48kHz — verifies crossfade loop keeps sustaining
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    if (b >= 260) {
                        lateLoopEnergy += static_cast<double>(outL[i]) * outL[i];
                    }
                }
            }
            eng->noteOff(67);
            for (int b = 0; b < 40; ++b) {
                eng->processBlock(outL.data(), outR.data(), kBlock);
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        FF_CHECK(lateLoopEnergy > 1e-6);
    }

    // Pillar 3: Physical Realism — Bell Lip vs Crown contrast, Directional strikeAngle, Stringless Pluck Scrape & Nonlin Cascade
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset bell = getFactoryPresetByIndex(1); // Bronze Cathedral Bell
        auto bellMesh = buildParametricInstrumentMesh(bell.spec);
        auto bellSnap = SparseFemSolver::solve(bellMesh, bell.spec);
        eng->loadModalSnapshot(bellMesh, bellSnap, bell.spec);

        auto renderBellRms = [&](float strikeV, float angleDeg, ExcitationType exc,
                                 float& outEarlyRms, float& outTailRms, std::vector<float>* outMono = nullptr) -> int {
            eng->allNotesOff();
            SynthParams p = bell.synth;
            p.excitation = exc;
            p.stringMix = 0.0f;
            p.roomMix = 0.0f;
            p.strikeU = 0.25f;
            p.strikeV = strikeV;
            p.strikeAngle = angleDeg;
            p.surfaceTexture = 0.75f;
            p.nonlinearity = 0.65f;
            p.rollRate = 0.0f;
            eng->setSynthParams(p);

            double earlySq = 0.0, tailSq = 0.0;
            int earlyN = 0, tailN = 0;
            ff::test::ScopedRtGuard guard;
            eng->noteOn(60, 0.90f);
            for (int b = 0; b < 32; ++b) { // 32 * 128 = 4096 samples (~85 ms)
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    const float m = 0.5f * (outL[i] + outR[i]);
                    if (outMono) outMono->push_back(m);
                    if (b < 8) {
                        earlySq += static_cast<double>(m) * m;
                        earlyN++;
                    } else if (b >= 16) {
                        tailSq += static_cast<double>(m) * m;
                        tailN++;
                    }
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
            outEarlyRms = static_cast<float>(std::sqrt(earlySq / std::max(earlyN, 1)));
            outTailRms = static_cast<float>(std::sqrt(tailSq / std::max(tailN, 1)));
            return 0;
        };

        float lipEarly = 0.0f, lipTail = 0.0f;
        float crownEarly = 0.0f, crownTail = 0.0f;
        std::vector<float> normalWave, grazeWave;
        normalWave.reserve(4096);
        grazeWave.reserve(4096);
        FF_CHECK(renderBellRms(0.05f, 5.0f, ExcitationType::Hammer, lipEarly, lipTail, &normalWave) == 0);
        FF_CHECK(renderBellRms(0.98f, 5.0f, ExcitationType::Hammer, crownEarly, crownTail) == 0);
        std::cout << "[RT] Bell spatial contrast: lipRms=" << lipTail << ", crownRms=" << crownTail << "\n";
        FF_CHECK(lipTail > crownTail * 2.2f);

        float grazeEarly = 0.0f, grazeTail = 0.0f;
        FF_CHECK(renderBellRms(0.05f, 78.0f, ExcitationType::Hammer, grazeEarly, grazeTail, &grazeWave) == 0);
        double dirDiffSq = 0.0;
        for (size_t i = 0; i < normalWave.size() && i < grazeWave.size(); ++i) {
            const double d = static_cast<double>(normalWave[i]) - static_cast<double>(grazeWave[i]);
            dirDiffSq += d * d;
        }
        FF_CHECK(dirDiffSq > 1e-2);

        float pluckEarly = 0.0f, pluckTail = 0.0f;
        FF_CHECK(renderBellRms(0.15f, 65.0f, ExcitationType::Pluck, pluckEarly, pluckTail) == 0);
        std::cout << "[RT] Stringless Bell Pluck scrape: early=" << pluckEarly << ", tail=" << pluckTail
                  << " (vs Hammer tail=" << lipTail << ")\n";
        FF_CHECK(pluckEarly > 1e-4f);
        FF_CHECK(pluckTail < lipTail * 0.65f);
    }

    // Pillar 2: Corpus-style 3D Resonator FX — zero-alloc, passivity, dry passthrough & wet resonance tail
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset guitar = getFactoryPresetByIndex(7);
        FactoryPreset bell = getFactoryPresetByIndex(1);
        auto gMesh = buildParametricInstrumentMesh(guitar.spec);
        auto gSnap = SparseFemSolver::solve(gMesh, guitar.spec);
        auto bMesh = buildParametricInstrumentMesh(bell.spec);
        auto bSnap = SparseFemSolver::solve(bMesh, bell.spec);
        eng->loadModalSnapshot(bMesh, bSnap, bell.spec);

        std::vector<float> inL(kBlock, 0.0f), inR(kBlock, 0.0f);
        SynthParams fxP = bell.synth;
        fxP.fxMix = 0.0f;
        fxP.fxInputGain = 1.0f;
        fxP.fxInputHpf = 80.0f;
        eng->setSynthParams(fxP);

        // 1. Dry passthrough at fxMix == 0.0
        for (int i = 0; i < kBlock; ++i) {
            inL[i] = 0.25f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(i) / 48000.0f);
            inR[i] = -0.20f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(i) / 48000.0f);
        }
        {
            ff::test::ScopedRtGuard guard;
            eng->processEffectBlock(inL.data(), inR.data(), outL.data(), outR.data(), kBlock);
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        float dryDiff = 0.0f;
        for (int i = 0; i < kBlock; ++i) {
            dryDiff = std::max(dryDiff, std::abs(outL[i] - inL[i]));
            dryDiff = std::max(dryDiff, std::abs(outR[i] - inR[i]));
        }
        FF_CHECK(dryDiff < 1e-5f);

        // 2. Wet resonance tail after impulse stops (fxMix == 1.0) + MIDI retuning + live bank hot-swap
        fxP.fxMix = 1.0f;
        fxP.nonlinearity = 0.45f;
        eng->setSynthParams(fxP);
        float fxPeak = 0.0f;
        double wetTailSq = 0.0;
        {
            ff::test::ScopedRtGuard guard;
            for (int b = 0; b < 60; ++b) {
                std::fill(inL.begin(), inL.end(), 0.0f);
                std::fill(inR.begin(), inR.end(), 0.0f);
                if (b == 0) {
                    inL[0] = 0.65f; inR[0] = 0.65f;
                    inL[1] = 0.35f; inR[1] = 0.35f;
                } else if (b >= 15 && b < 35) {
                    // Continuous stereo excitation + MIDI sidechain retuning
                    for (int i = 0; i < kBlock; ++i) {
                        const float t = static_cast<float>((b - 15) * kBlock + i) / 48000.0f;
                        inL[i] = 0.18f * std::sin(2.0f * 3.14159265f * 440.0f * t);
                        inR[i] = 0.18f * std::cos(2.0f * 3.14159265f * 440.0f * t);
                    }
                }
                if (b == 20) eng->noteOn(67, 0.8f); // MIDI pitch sidechain change
                if (b == 45) eng->noteOff(67);
                eng->processEffectBlock(inL.data(), inR.data(), outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    fxPeak = std::max(fxPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                    if (b >= 5 && b < 15) {
                        wetTailSq += static_cast<double>(outL[i]) * outL[i];
                    }
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        // Hot-swap modal bank mid-effect stream -> zero allocs & finite bounded output
        eng->loadModalSnapshot(gMesh, gSnap, guitar.spec);
        {
            ff::test::ScopedRtGuard guard;
            std::fill(inL.begin(), inL.end(), 0.0f);
            std::fill(inR.begin(), inR.end(), 0.0f);
            for (int b = 0; b < 20; ++b) {
                eng->processEffectBlock(inL.data(), inR.data(), outL.data(), outR.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    FF_CHECK(std::isfinite(outL[i]) && std::isfinite(outR[i]));
                    fxPeak = std::max(fxPeak, std::max(std::abs(outL[i]), std::abs(outR[i])));
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        std::cout << "[RT] Resonator FX peak=" << fxPeak << ", wetTailSq=" << wetTailSq << "\n";
        FF_CHECK(fxPeak > 0.01f && fxPeak <= 0.96f);
        FF_CHECK(wetTailSq > 1e-4);
    }

    stage("testPhysicsModeInvariants");
    FF_CHECK(testPhysicsModeInvariants() == 0);
    stage("testPhysicalHertzHammer");
    FF_CHECK(testPhysicalHertzHammer() == 0);
    stage("testPhysicalRadiationStage4");
    FF_CHECK(testPhysicalRadiationStage4() == 0);

    // ---- Regression 1: Concert Pitch Tracking (fundamental f0 = 440 Hz on Marimba A4) ----
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset marimba = getFactoryPresetByIndex(2);
        auto mMesh = buildParametricInstrumentMesh(marimba.spec);
        auto mSnap = SparseFemSolver::solve(mMesh, marimba.spec);
        eng->loadModalSnapshot(mMesh, mSnap, marimba.spec);

        SynthParams p = marimba.synth;
        p.pitchTracked = true;
        p.roomMix = 0.0f;
        p.nonlinearity = 0.0f;
        eng->setSynthParams(p);

        constexpr int kFrames = 24000;
        std::vector<float> mono(kFrames, 0.0f);
        {
            ff::test::ScopedRtGuard guard;
            eng->noteOn(69, 0.9f); // A4 = 440 Hz
            for (int off = 0; off < kFrames; off += kBlock) {
                eng->processBlock(outL.data(), outR.data(), kBlock);
                const int n = std::min(kBlock, kFrames - off); // 24000 is not a multiple of 128
                for (int i = 0; i < n; ++i) {
                    mono[static_cast<size_t>(off + i)] = 0.5f * (outL[i] + outR[i]);
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        auto dftMag = [&](double fHz) {
            const double w = 2.0 * 3.14159265358979323846 * fHz / 48000.0;
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kFrames; ++n) {
                const double s = static_cast<double>(mono[static_cast<size_t>(n)]);
                re += s * std::cos(w * n);
                im -= s * std::sin(w * n);
            }
            return std::hypot(re, im);
        };
        double bestF = 0.0, bestMag = 0.0;
        for (double f = 100.0; f <= 900.0; f += 2.0) {
            const double m = dftMag(f);
            if (m > bestMag) { bestMag = m; bestF = f; }
        }
        std::cout << "[RT] Marimba A4 pitch-tracked fundamental peak=" << bestF << " Hz\n";
        FF_CHECK(std::abs(bestF - 440.0) <= 440.0 * 0.02);
    }

    // ---- Regression 2: Proportional Nonlinear Pitch Shift (+2% at 200 Hz and 2000 Hz) ----
    {
        auto bank = std::make_unique<dsp::VoiceModalBank>();
        bank->numModes = 2;
        constexpr double kFs = 48000.0;
        const double fInit[2] = {200.0, 2000.0};
        for (int m = 0; m < 2; ++m) {
            const double th = 2.0 * 3.14159265358979323846 * fInit[m] / kFs;
            bank->baseTheta[static_cast<size_t>(m)] = static_cast<float>(th);
            bank->baseDecay[static_cast<size_t>(m)] = 1.0f;
            const double sinHalf = std::sin(0.5 * th);
            bank->baseCosMinus1[static_cast<size_t>(m)] = static_cast<float>(-2.0 * sinHalf * sinHalf);
            bank->baseSin[static_cast<size_t>(m)] = static_cast<float>(std::sin(th));
            bank->cosRotMinus1[static_cast<size_t>(m)] = bank->baseCosMinus1[static_cast<size_t>(m)];
            bank->sinRot[static_cast<size_t>(m)] = bank->baseSin[static_cast<size_t>(m)];
            bank->excGain[static_cast<size_t>(m)] = 0.5f;
            bank->outL[static_cast<size_t>(m)] = 1.0f;
            bank->outR[static_cast<size_t>(m)] = 1.0f;
        }
        constexpr int kN = 4096;
        std::vector<float> sig(kN, 0.0f);
        for (int n = 0; n < kN; ++n) {
            float l = 0.0f, r = 0.0f, e = 0.0f;
            bank->stepSample(n == 0 ? 1.0f : 0.0f, 0.02f, l, r, e);
            sig[static_cast<size_t>(n)] = l;
        }
        auto findPeakNear = [&](double fCenter) {
            double bestF = fCenter, bestM = -1.0;
            for (double f = fCenter * 0.96; f <= fCenter * 1.06; f += 0.5) {
                const double w = 2.0 * 3.14159265358979323846 * f / kFs;
                double re = 0.0, im = 0.0;
                for (int n = 0; n < kN; ++n) {
                    const double hann = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * n / (kN - 1)));
                    const double s = static_cast<double>(sig[static_cast<size_t>(n)]) * hann;
                    re += s * std::cos(w * n);
                    im -= s * std::sin(w * n);
                }
                const double m = std::hypot(re, im);
                if (m > bestM) { bestM = m; bestF = f; }
            }
            return bestF;
        };
        const double pLow = findPeakNear(204.0);
        const double pHigh = findPeakNear(2040.0);
        std::cout << "[RT] Proportional shift: 200-> " << pLow << " Hz, 2000-> " << pHigh << " Hz\n";
        FF_CHECK(std::abs(pLow - 204.0) / 204.0 < 0.004);
        FF_CHECK(std::abs(pHigh - 2040.0) / 2040.0 < 0.004);
    }

    // ---- Regression 3: Click-Free Voice Stealing & Live Hot-Swap ----
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(48000.0);
        FactoryPreset marimba = getFactoryPresetByIndex(2);
        FactoryPreset bell = getFactoryPresetByIndex(1);
        auto mMesh = buildParametricInstrumentMesh(marimba.spec);
        auto mSnap = SparseFemSolver::solve(mMesh, marimba.spec);
        auto bMesh = buildParametricInstrumentMesh(bell.spec);
        auto bSnap = SparseFemSolver::solve(bMesh, bell.spec);
        eng->loadModalSnapshot(mMesh, mSnap, marimba.spec);
        SynthParams p = marimba.synth;
        p.roomMix = 0.0f;
        eng->setSynthParams(p);

        float prevL = 0.0f, prevR = 0.0f;
        float maxSwapJump = 0.0f;
        {
            ff::test::ScopedRtGuard guard;
            for (int i = 0; i < 14; ++i) {
                eng->noteOn(55 + i, 0.85f);
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int s = 0; s < kBlock; ++s) {
                    FF_CHECK(std::isfinite(outL[s]) && std::isfinite(outR[s]));
                }
                prevL = outL[kBlock - 1];
                prevR = outR[kBlock - 1];
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        eng->loadModalSnapshot(bMesh, bSnap, bell.spec);
        {
            ff::test::ScopedRtGuard guard;
            eng->processBlock(outL.data(), outR.data(), kBlock);
            maxSwapJump = std::max(std::abs(outL[0] - prevL), std::abs(outR[0] - prevR));
            for (int b = 0; b < 8; ++b) {
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int s = 0; s < kBlock; ++s) {
                    FF_CHECK(std::isfinite(outL[s]) && std::isfinite(outR[s]));
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        std::cout << "[RT] Hot-swap boundary jump=" << maxSwapJump << "\n";
        FF_CHECK(maxSwapJump < 0.25f);
    }

    // ---- Regression 4: 96 kHz Sample-Rate Execution (Bow + Hammer) ----
    {
        auto eng = std::make_unique<dsp::AudioEngine>();
        eng->prepare(96000.0);
        FactoryPreset bowl = getFactoryPresetByIndex(3);
        auto mesh = buildParametricInstrumentMesh(bowl.spec);
        auto snap = SparseFemSolver::solve(mesh, bowl.spec);
        eng->loadModalSnapshot(mesh, snap, bowl.spec);
        eng->setSynthParams(bowl.synth);

        float peak96 = 0.0f;
        {
            ff::test::ScopedRtGuard guard;
            eng->noteOn(60, 0.85f);
            for (int b = 0; b < 80; ++b) {
                if (b == 40) {
                    SynthParams hp = bowl.synth;
                    hp.excitation = ExcitationType::Hammer;
                    eng->setSynthParams(hp);
                    eng->noteOn(67, 0.9f);
                }
                eng->processBlock(outL.data(), outR.data(), kBlock);
                for (int s = 0; s < kBlock; ++s) {
                    FF_CHECK(std::isfinite(outL[s]) && std::isfinite(outR[s]));
                    peak96 = std::max(peak96, std::max(std::abs(outL[s]), std::abs(outR[s])));
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        std::cout << "[RT] 96kHz Bow+Hammer peak=" << peak96 << "\n";
        FF_CHECK(peak96 > 0.001f && peak96 < 0.99f);
    }

    // ---- Regression 5: WaveguideString C6 (1046.5 Hz) & WaveguideBore A5 (880 Hz) Pitch Accuracy ----
    {
        auto str = std::make_unique<dsp::WaveguideString>();
        str->configure(1046.5, 48000.0, 0.35f, 1.0f);
        uint32_t rng = 0xCAFEBABEu;
        str->triggerPluck(0.85f, 0.55f, 0.25f, rng);
        constexpr int kN = 8192;
        std::vector<float> buf(kN, 0.0f);
        {
            ff::test::ScopedRtGuard guard;
            for (int n = 0; n < kN; ++n) {
                buf[static_cast<size_t>(n)] = str->processSample(0.0f, 0.0f, false, 0.0f);
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        double bestF = 0.0, bestMag = -1.0;
        for (double f = 1000.0; f <= 1100.0; f += 0.5) {
            const double w = 2.0 * 3.14159265358979323846 * f / 48000.0;
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kN; ++n) {
                const double hann = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * n / (kN - 1)));
                const double s = static_cast<double>(buf[static_cast<size_t>(n)]) * hann;
                re += s * std::cos(w * n);
                im -= s * std::sin(w * n);
            }
            const double m = std::hypot(re, im);
            if (m > bestMag) { bestMag = m; bestF = f; }
        }
        std::cout << "[RT] WaveguideString C6 peak=" << bestF << " Hz (target 1046.5 Hz)\n";
        FF_CHECK(std::abs(bestF / 1046.5 - 1.0) < 0.006);

        auto bore = std::make_unique<dsp::WaveguideBore>();
        bore->configure(880.0, 48000.0, false, 1.5f);
        std::vector<float> boreBuf(kN, 0.0f);
        uint32_t brng = 0x12345678u;
        {
            ff::test::ScopedRtGuard guard;
            for (int n = 0; n < kN; ++n) {
                brng ^= brng << 13; brng ^= brng >> 17; brng ^= brng << 5;
                const float noise = (static_cast<float>(brng & 0xFFFFu) / 32768.0f) - 1.0f;
                boreBuf[static_cast<size_t>(n)] = bore->processSample(false, 0.9f, 0.55f, noise, 0.0f);
                FF_CHECK(std::isfinite(boreBuf[static_cast<size_t>(n)]));
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        double bestBoreF = 0.0, bestBoreMag = -1.0;
        for (double f = 830.0; f <= 930.0; f += 0.5) {
            const double w = 2.0 * 3.14159265358979323846 * f / 48000.0;
            double re = 0.0, im = 0.0;
            for (int n = 2048; n < kN; ++n) {
                const double s = static_cast<double>(boreBuf[static_cast<size_t>(n)]);
                re += s * std::cos(w * n);
                im -= s * std::sin(w * n);
            }
            const double m = std::hypot(re, im);
            if (m > bestBoreMag) { bestBoreMag = m; bestBoreF = f; }
        }
        std::cout << "[RT] WaveguideBore A5 peak=" << bestBoreF << " Hz (target 880.0 Hz)\n";
        FF_CHECK(std::abs(bestBoreF / 880.0 - 1.0) < 0.015);
    }

    // ---- Regression 6: 192 kHz 40 Hz High-Q Modified Coupled Form Decay Accuracy (±1%) ----
    {
        auto bank = std::make_unique<dsp::VoiceModalBank>();
        bank->numModes = 1;
        constexpr double kFs = 192000.0;
        constexpr double kFreq = 40.0;
        constexpr double kDRate = 0.15;
        const double dt = 1.0 / kFs;
        const double th = 2.0 * 3.14159265358979323846 * kFreq * dt;
        const double dec = std::exp(-kDRate * dt);
        const double sinHalf = std::sin(0.5 * th);
        bank->baseTheta[0] = static_cast<float>(th);
        bank->baseDecay[0] = static_cast<float>(dec);
        bank->baseCosMinus1[0] = static_cast<float>(std::expm1(-kDRate * dt) - 2.0 * dec * sinHalf * sinHalf);
        bank->baseSin[0] = static_cast<float>(dec * std::sin(th));
        bank->cosRotMinus1[0] = bank->baseCosMinus1[0];
        bank->sinRot[0] = bank->baseSin[0];
        bank->excGain[0] = 0.5f;
        bank->outL[0] = 1.0f;
        bank->outR[0] = 1.0f;
        for (int k = 1; k < 4; ++k) {
            bank->baseCosMinus1[static_cast<size_t>(k)] = -1.0f;
            bank->cosRotMinus1[static_cast<size_t>(k)] = -1.0f;
        }

        constexpr int kWin = 4800; // 25 ms = 1 full cycle @ 40 Hz
        constexpr int kW1Start = 9600;   // t = 0.05 s
        constexpr int kW2Start = 355200; // t = 1.85 s (delta = 1.80 s)
        double peak1 = 0.0, peak2 = 0.0;
        {
            ff::test::ScopedRtGuard guard;
            for (int n = 0; n < kW2Start + kWin; ++n) {
                float l = 0.0f, r = 0.0f, e = 0.0f;
                bank->stepSample(n == 0 ? 1.0f : 0.0f, 0.0f, l, r, e);
                const double av = std::abs(static_cast<double>(l));
                if (n >= kW1Start && n < kW1Start + kWin) peak1 = std::max(peak1, av);
                if (n >= kW2Start && n < kW2Start + kWin) peak2 = std::max(peak2, av);
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        const double measuredRatio = peak2 / std::max(peak1, 1e-12);
        const double expectedRatio = std::exp(-kDRate * 1.80);
        const double relErr = std::abs(measuredRatio - expectedRatio) / expectedRatio;
        std::cout << "[RT] 192kHz 40Hz Q~840 decay ratio=" << measuredRatio
                  << " expected=" << expectedRatio << " relErr=" << relErr << "\n";
        FF_CHECK(relErr < 0.01);
    }

    // ---- Regression 7: physicsMode Sample-Rate Invariance (48 kHz vs 96 kHz within ±1 dB) ----
    {
        FactoryPreset barPreset = getFactoryPresetByIndex(2);
        auto bMesh = buildParametricInstrumentMesh(barPreset.spec);
        auto bSnap = SparseFemSolver::solve(bMesh, barPreset.spec);

        auto measurePhysPeak = [&](double sr) -> double {
            auto eng = std::make_unique<dsp::AudioEngine>();
            eng->prepare(sr);
            eng->loadModalSnapshot(bMesh, bSnap, barPreset.spec);
            SynthParams sp = barPreset.synth;
            sp.physicsMode = true;
            sp.excitation = ExcitationType::Hammer;
            sp.stringMix = 0.0f;
            sp.roomMix = 0.0f;
            sp.masterGain = 1.0f;
            eng->setSynthParams(sp);
            eng->noteOn(60, 0.85f);

            const int totalSamples = static_cast<int>(sr * 0.25);
            constexpr int kBlk = 256;
            std::vector<float> oL(kBlk), oR(kBlk);
            double pk = 0.0;
            int done = 0;
            while (done < totalSamples) {
                const int n = std::min(kBlk, totalSamples - done);
                eng->processBlock(oL.data(), oR.data(), n);
                for (int i = 0; i < n; ++i) {
                    FF_CHECK(std::isfinite(oL[static_cast<size_t>(i)]) && std::isfinite(oR[static_cast<size_t>(i)]));
                    pk = std::max(pk, std::max(std::abs(static_cast<double>(oL[static_cast<size_t>(i)])),
                                               std::abs(static_cast<double>(oR[static_cast<size_t>(i)]))));
                }
                done += n;
            }
            return pk;
        };

        const double p48 = measurePhysPeak(48000.0);
        const double p96 = measurePhysPeak(96000.0);
        const double diffDb = 20.0 * std::log10(std::max(p96, 1e-12) / std::max(p48, 1e-12));
        std::cout << "[RT] physicsMode SR invariance: p48=" << p48 << " p96=" << p96 << " diffDb=" << diffDb << "\n";
        FF_CHECK(p48 > 1e-4 && p96 > 1e-4);
        FF_CHECK(std::abs(diffDb) < 1.0);
    }

    // ---- Regression 8: 192 kHz StoneCathedral AcousticSpace Passivity & Zero-Alloc ----
    {
        auto space = std::make_unique<dsp::AcousticSpace>();
        space->prepare(192000.0);
        space->configure(static_cast<int>(dsp::AcousticSpace::RoomType::StoneCathedral), 1.6f);

        float maxOut = 0.0f;
        float tailPeak = 0.0f;
        {
            ff::test::ScopedRtGuard guard;
            constexpr int kTotal = 192000 * 2; // 2.0 s @ 192 kHz
            for (int n = 0; n < kTotal; ++n) {
                float oL = 0.0f, oR = 0.0f;
                const float in = (n == 0) ? 0.8f : 0.0f;
                space->processSample(in, in, 1.0f, oL, oR);
                FF_CHECK(std::isfinite(oL) && std::isfinite(oR));
                const float a = std::max(std::abs(oL), std::abs(oR));
                maxOut = std::max(maxOut, a);
                if (n >= kTotal - 4096) tailPeak = std::max(tailPeak, a);
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        std::cout << "[RT] 192kHz StoneCathedral max=" << maxOut << " tail2s=" << tailPeak << "\n";
        FF_CHECK(maxOut > 0.1f && maxOut < 1.2f);
        FF_CHECK(tailPeak < 0.05f);
    }

    // ---- Regression 9: Continuous Axis Room Simulation & Wall Materials (48kHz & 192kHz, Zero-Alloc) ----
    {
        auto space = std::make_unique<dsp::AcousticSpace>();
        const std::array<double, 2> srs = { 48000.0, 192000.0 };
        const std::array<int, 6> wallTypes = { 0, 1, 2, 4, 5, 7 };
        const std::array<float, 3> sizes = { 0.5f, 1.25f, 2.0f };
        const std::array<float, 3> decays = { 0.0f, 0.5f, 1.0f };

        for (double sr : srs) {
            space->prepare(sr);
            for (int rt : wallTypes) {
                for (float sz : sizes) {
                    for (float dc : decays) {
                        ff::test::ScopedRtGuard guard;
                        space->reset();
                        space->configure(rt, sz, dc);
                        float maxOut = 0.0f;
                        const int total = static_cast<int>(sr * 0.25);
                        for (int n = 0; n < total; ++n) {
                            float oL = 0.0f, oR = 0.0f;
                            const float in = (n == 0) ? 0.75f : 0.0f;
                            space->processSample(in, in, 1.0f, oL, oR);
                            FF_CHECK(std::isfinite(oL) && std::isfinite(oR));
                            maxOut = std::max(maxOut, std::max(std::abs(oL), std::abs(oR)));
                        }
                        FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
                        FF_CHECK(maxOut > 0.05f && maxOut < 1.5f);
                    }
                }
            }
        }
        std::cout << "[RT] Continuous AcousticSpace axis sweep (48kHz/192kHz) zero-alloc & passive PASS.\n";
    }

    // ---- Regression 10: Bowed String Helmholtz Pitch, Harmonics, DC-Zero & Zero-Alloc ----
    {
        InstrumentSpec celloSpec;
        celloSpec.presetName = "Spruce Cello Test";
        celloSpec.bodyType = BodyGeneratorType::ArchedViolinBody;
        celloSpec.boundary = BoundaryCondition::ClampedRim;
        celloSpec.lengthM = 0.75;
        celloSpec.widthM = 0.44;
        celloSpec.thicknessM = 0.0042;
        celloSpec.archHeightM = 0.022;
        celloSpec.waistCurve = 0.65;
        celloSpec.ribCount = 3;
        celloSpec.material = getMaterialPreset(MaterialId::SitkaSpruce);
        celloSpec.cavity.enabled = true;
        celloSpec.cavity.cavityVolumeM3 = 0.028;
        celloSpec.cavity.soundholeRadiusM = 0.042;
        celloSpec.stringNetwork.enabled = true;
        celloSpec.stringNetwork.numDisplayStrings = 4;
        celloSpec.stringNetwork.bridgeU = 0.42;
        celloSpec.stringNetwork.bridgeV = 0.50;
        celloSpec.maxFemModes = 64;
        celloSpec.statisticalTailModes = 24;
        celloSpec.meshDensity = 12;

        MeshData meshCello = buildParametricInstrumentMesh(celloSpec);
        ModalSnapshot snapCello = SparseFemSolver::solve(meshCello, celloSpec);

        SynthParams bowP;
        bowP.excitation = ExcitationType::Bow;
        bowP.pitchTracked = true;
        bowP.strikeU = 0.45f;
        bowP.strikeV = 0.50f;
        bowP.hammerHardness = 0.58f;
        bowP.dampingScale = 0.70f;
        bowP.brightness = 0.62f;
        bowP.stringMix = 0.90f;
        bowP.stringInharmonicity = 0.08f;
        bowP.unisonDetune = 0.08f;
        bowP.nonlinearity = 0.08f;
        bowP.stereoWidth = 1.0f;
        bowP.masterGain = 0.84f;
        bowP.roomMix = 0.0f;

        const double kSr = 48000.0;
        const std::array<int, 3> notes = { 36, 57, 69 }; // C2 (65.41 Hz), A3 (220 Hz), A4 (440 Hz)
        constexpr int kHoldSamples = 48000 * 2;
        constexpr int kTailSamples = 24000;
        constexpr int kBlk = 256;

        for (int note : notes) {
            auto engOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
            dsp::AudioEngine& eng = *engOwner;
            eng.prepare(kSr);
            eng.loadModalSnapshot(meshCello, snapCello, celloSpec);
            eng.setSynthParams(bowP);
            eng.noteOn(note, 0.88f);

            std::vector<float> mono;
            mono.reserve(static_cast<size_t>(kHoldSamples + kTailSamples));
            std::vector<float> oL(kBlk, 0.0f), oR(kBlk, 0.0f);
            float peak = 0.0f;
            double sum = 0.0;

            {
                ff::test::ScopedRtGuard guard;
                int done = 0;
                while (done < kHoldSamples) {
                    int n = std::min(kBlk, kHoldSamples - done);
                    eng.processBlock(oL.data(), oR.data(), n);
                    for (int i = 0; i < n; ++i) {
                        float m = 0.5f * (oL[static_cast<size_t>(i)] + oR[static_cast<size_t>(i)]);
                        FF_CHECK(std::isfinite(m));
                        peak = std::max(peak, std::max(std::abs(oL[static_cast<size_t>(i)]), std::abs(oR[static_cast<size_t>(i)])));
                        sum += static_cast<double>(m);
                        mono.push_back(m);
                    }
                    done += n;
                }
                eng.noteOff(note);
                done = 0;
                while (done < kTailSamples) {
                    int n = std::min(kBlk, kTailSamples - done);
                    eng.processBlock(oL.data(), oR.data(), n);
                    for (int i = 0; i < n; ++i) {
                        float m = 0.5f * (oL[static_cast<size_t>(i)] + oR[static_cast<size_t>(i)]);
                        FF_CHECK(std::isfinite(m));
                        peak = std::max(peak, std::max(std::abs(oL[static_cast<size_t>(i)]), std::abs(oR[static_cast<size_t>(i)])));
                        mono.push_back(m);
                    }
                    done += n;
                }
                FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
            }

            const double dcOffset = sum / static_cast<double>(kHoldSamples);
            // Measure steady-state RMS (0.5s .. 1.8s) and tail RMS (2.25s .. 2.5s)
            const int ssStart = 24000;
            const int ssEnd = 86400;
            double ssSq = 0.0;
            for (int i = ssStart; i < ssEnd; ++i) {
                double s = static_cast<double>(mono[static_cast<size_t>(i)]);
                ssSq += s * s;
            }
            const double ssRms = std::sqrt(ssSq / static_cast<double>(ssEnd - ssStart));

            const int tailStart = kHoldSamples + 12000;
            const int tailEnd = kHoldSamples + kTailSamples;
            double tailSq = 0.0;
            for (int i = tailStart; i < tailEnd; ++i) {
                double s = static_cast<double>(mono[static_cast<size_t>(i)]);
                tailSq += s * s;
            }
            const double tailRms = std::sqrt(tailSq / static_cast<double>(tailEnd - tailStart));

            // Measure Goertzel magnitude across +/-2% around f0 and at harmonics 2..6
            const double targetF0 = 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0);
            auto goertzelMag = [&](double fHz) -> double {
                const int N = ssEnd - ssStart;
                const double w = 2.0 * 3.14159265358979323846 * fHz / kSr;
                double c = 0.0, s = 0.0;
                for (int i = 0; i < N; ++i) {
                    const double x = static_cast<double>(mono[static_cast<size_t>(ssStart + i)]);
                    const double win = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * i / std::max(N - 1, 1)));
                    c += x * win * std::cos(w * i);
                    s += x * win * std::sin(w * i);
                }
                return std::hypot(c, s) / static_cast<double>(N);
            };

            double bestF = targetF0;
            double bestMag = -1.0;
            for (int step = -40; step <= 40; ++step) {
                double fTest = targetF0 * (1.0 + 0.0005 * step); // +/-2% in 0.05% increments
                double mag = goertzelMag(fTest);
                if (mag > bestMag) {
                    bestMag = mag;
                    bestF = fTest;
                }
            }
            const double pitchErrPct = 100.0 * std::abs(bestF - targetF0) / targetF0;

            double harmSumMag = 0.0;
            for (int h = 2; h <= 6; ++h) {
                double hm = goertzelMag(bestF * static_cast<double>(h));
                harmSumMag += hm;
            }
            const double harmRatio = harmSumMag / std::max(bestMag, 1e-9);
            const double h2Ratio = goertzelMag(bestF * 2.0) / std::max(bestMag, 1e-9);
            const double h3Ratio = goertzelMag(bestF * 3.0) / std::max(bestMag, 1e-9);

            std::cout << "[RT] bow MIDI=" << note << " target=" << targetF0
                      << "Hz detected=" << bestF << "Hz err=" << pitchErrPct
                      << "% dc=" << dcOffset << " ssRms=" << ssRms
                      << " tailRms=" << tailRms << " peak=" << peak
                      << " f0Mag=" << bestMag << " h2/f0=" << h2Ratio << " h3/f0=" << h3Ratio << "\n";

            FF_CHECK(std::abs(dcOffset) < 1e-3);
            FF_CHECK(peak > 0.02f && peak < 0.99f);
            FF_CHECK(ssRms > 0.008);
            FF_CHECK(pitchErrPct < 0.5);
            FF_CHECK(harmRatio > 0.08);
            FF_CHECK(tailRms < 0.65 * ssRms);
        }

        // Also test stringless bowed body (Crystal Singing Bowl) for zero DC & sustained oscillation
        FactoryPreset bowl = getFactoryPresetByIndex(3);
        MeshData meshBowl = buildParametricInstrumentMesh(bowl.spec);
        ModalSnapshot snapBowl = SparseFemSolver::solve(meshBowl, bowl.spec);
        auto bowlEngOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& bowlEng = *bowlEngOwner;
        bowlEng.prepare(kSr);
        bowlEng.loadModalSnapshot(meshBowl, snapBowl, bowl.spec);
        bowlEng.setSynthParams(bowl.synth);
        bowlEng.noteOn(60, 0.85f);
        double bowlSum = 0.0;
        double bowlSq = 0.0;
        float bowlPeak = 0.0f;
        std::vector<float> oL(kBlk, 0.0f), oR(kBlk, 0.0f);
        {
            ff::test::ScopedRtGuard guard;
            for (int done = 0; done < 48000; done += kBlk) {
                bowlEng.processBlock(oL.data(), oR.data(), kBlk);
                for (int i = 0; i < kBlk; ++i) {
                    float m = 0.5f * (oL[static_cast<size_t>(i)] + oR[static_cast<size_t>(i)]);
                    FF_CHECK(std::isfinite(m));
                    bowlPeak = std::max(bowlPeak, std::abs(m));
                    bowlSum += static_cast<double>(m);
                    bowlSq += static_cast<double>(m) * static_cast<double>(m);
                }
            }
            FF_CHECK(guard.allocs() == 0 && guard.frees() == 0);
        }
        std::cout << "[RT] stringless bow (Crystal Bowl): dc=" << (bowlSum / 48000.0)
                  << " rms=" << std::sqrt(bowlSq / 48000.0) << " peak=" << bowlPeak << "\n";
        FF_CHECK(std::abs(bowlSum / 48000.0) < 1e-3);
        FF_CHECK(std::sqrt(bowlSq / 48000.0) > 0.0008);
        FF_CHECK(bowlPeak > 0.004f && bowlPeak < 0.99f);

        // Adaptive multi-cycle scope check: a low 65 Hz (MIDI 36) bowed cello note should show >= 4 zero crossings
        auto scopeEngOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
        dsp::AudioEngine& scopeEng = *scopeEngOwner;
        scopeEng.prepare(kSr);
        scopeEng.loadModalSnapshot(meshCello, snapCello, celloSpec);
        scopeEng.setSynthParams(bowP);
        scopeEng.noteOn(36, 0.88f);
        for (int done = 0; done < 16384; done += kBlk) {
            scopeEng.processBlock(oL.data(), oR.data(), kBlk);
        }
        dsp::VisualTelemetry scopeVt;
        scopeEng.readVisualTelemetry(scopeVt);
        int crossings = 0;
        for (size_t i = 1; i < scopeVt.waveform.size(); ++i) {
            if ((scopeVt.waveform[i - 1] <= 0.0f && scopeVt.waveform[i] > 0.0f) ||
                (scopeVt.waveform[i - 1] >= 0.0f && scopeVt.waveform[i] < 0.0f)) {
                ++crossings;
            }
        }
        std::cout << "[RT] adaptive C2 (65 Hz) waveform crossings=" << crossings << "\n";
        FF_CHECK(crossings >= 4);
    }

    std::cout << "[PASS] RT Audio zero-alloc & passivity test passed (percPeak=" << maxAbs
              << ", windPeak=" << windPeak
              << ", simd=" << simd::activeSimdBackend() << ").\n";
    return 0;
}
