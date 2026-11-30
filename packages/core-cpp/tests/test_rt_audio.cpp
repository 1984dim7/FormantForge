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

    // ---- Worst-case shimmer + low-damping Hammer energy-decay regression ----
    {
        dsp::AudioEngine eng;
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

    // AcousticSpace passivity & zero-alloc verification (Recital Studio + Stone Cathedral)
    for (int roomMode : {2, 4}) {
        dsp::AudioEngine eng;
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

        dsp::AudioEngine eng;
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
        dsp::AudioEngine eng;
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

    std::cout << "[PASS] RT Audio zero-alloc & passivity test passed (percPeak=" << maxAbs
              << ", windPeak=" << windPeak
              << ", simd=" << simd::activeSimdBackend() << ").\n";
    return 0;
}
