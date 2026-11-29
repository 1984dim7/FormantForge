#include "RtSafetyHarness.hpp"
#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace ff;

#define FF_CHECK(cond)                                                                   \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "[FAIL] " << #cond << " at line " << __LINE__ << "\n";          \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

int main() {
    FactoryPreset piano = getFactoryPresetByIndex(0);
    FactoryPreset bell = getFactoryPresetByIndex(1);

    MeshData meshA = buildParametricInstrumentMesh(piano.spec);
    ModalSnapshot snapA = SparseFemSolver::solve(meshA, piano.spec);

    MeshData meshB = buildParametricInstrumentMesh(bell.spec);
    ModalSnapshot snapB = SparseFemSolver::solve(meshB, bell.spec);

    dsp::AudioEngine engine;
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
    {
        dsp::AudioEngine eng;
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
    {
        dsp::AudioEngine eng;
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
                dsp::AudioEngine eng;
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
            dsp::AudioEngine eng;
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

    std::cout << "[PASS] RT Audio zero-alloc & passivity test passed (percPeak=" << maxAbs
              << ", windPeak=" << windPeak
              << ", simd=" << simd::activeSimdBackend() << ").\n";
    return 0;
}
