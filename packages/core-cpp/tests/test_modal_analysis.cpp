// Accuracy of the recording analysis (ratchet), against recordings made up from known modes.
//
// formant_measure turns a WAV of a struck object into frequencies and decay rates. Before any real object is measured the
// analysis itself has to be known to be right, so this test feeds it signals whose answer is exact: damped sinusoids with
// chosen frequencies and decay rates, plus noise, hum, a contact click, different sample rates and bit depths.
//
// Same rules as test_fem_accuracy.cpp (see AccuracyTable.hpp): each case has an enforced cap, the error measured when it was
// recorded plus a margin. Lower a cap when the analysis improves; never raise one to make a regression pass.
//
// Run: ctest --test-dir build/core-release -R modal_analysis -V

#include "formant/analysis/ModalAnalysis.hpp"
#include "formant/analysis/SyntheticImpact.hpp"
#include "formant/analysis/WavIo.hpp"
#include "AccuracyTable.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using namespace ff::analysis;

namespace {

constexpr double kPi = 3.14159265358979323846;

using namespace fftest;

const MeasuredMode* nearest(const ImpactAnalysis& an, double f, double tolRel = 0.02) {
    const MeasuredMode* best = nullptr;
    double bestD = tolRel;
    for (const auto& m : an.modes) {
        const double d = std::abs(m.frequencyHz / f - 1.0);
        if (d < bestD) {
            bestD = d;
            best = &m;
        }
    }
    return best;
}

ImpactAnalysis run(const std::vector<double>& x, double fs, ImpactAnalysisOptions opt = {}) {
    ImpactAnalysis an;
    std::string err;
    if (!analyzeImpact(x, fs, opt, an, err)) {
        std::printf("analysis failed: %s\n", err.c_str());
        std::exit(2);
    }
    return an;
}

double rayleighSigma(double fHz, double alpha, double beta) {
    const double w = 2.0 * kPi * fHz;
    return 0.5 * (alpha + beta * w * w);
}

// One frequency and decay check for a mode that must be found.
void checkMode(const std::string& tag, const ImpactAnalysis& an, const SyntheticMode& truth, double capFreqPct,
               double capSigmaPct) {
    const MeasuredMode* m = nearest(an, truth.frequencyHz);
    if (!m) {
        record(tag + ": found", 1.0, 0.0, 0.0);
        return;
    }
    record(tag + ": frequency", truth.frequencyHz, m->frequencyHz, capFreqPct);
    record(tag + ": decay rate", truth.sigma, m->decayValid ? m->sigma : std::nan(""), capSigmaPct);
}

} // namespace

int main() {
    // ---------------------------------------------------------------- one clean mode
    {
        SyntheticImpactOptions o;
        o.noiseRms = 1e-4;
        o.clickAmplitude = 0.4;
        const SyntheticMode truth{1000.37, 2.0, 0.5, 0.7};
        const ImpactAnalysis an = run(synthesizeImpact({truth}, o), o.sampleRate);
        expectTrue("one mode: exactly one peak", an.modes.size() == 1);
        checkMode("one mode 1000.37 Hz, sigma 2", an, truth, 0.0005, 0.05);
        if (const auto* m = nearest(an, 1000.37)) {
            record("one mode: amplitude at the start of the analysis", 0.5 * std::exp(-2.0 * (an.analysisStartSec - an.onsetSec)),
                   m->amplitude, 0.1);
        }
    }

    // ---------------------------------------------------------------- free-free bar: six bending modes, Rayleigh-like decay
    {
        SyntheticImpactOptions o;
        o.noiseRms = 3e-4;
        o.clickAmplitude = 0.5;
        o.ringSeconds = 8.0;
        std::vector<SyntheticMode> modes;
        const double ratio[] = {1.0, 2.7565, 5.4039, 8.9330, 13.344, 18.638};
        const double amp[] = {0.30, 0.22, 0.15, 0.09, 0.05, 0.03};
        for (int i = 0; i < 6; ++i) {
            const double f = 173.2 * ratio[i];
            modes.push_back({f, rayleighSigma(f, 0.55, 5.0e-8), amp[i], 0.4 * i});
        }
        const ImpactAnalysis an = run(synthesizeImpact(modes, o), o.sampleRate);
        expectTrue("bar-like: six peaks", an.modes.size() == 6);
        // the faster a mode dies, the fewer frames the fit has
        const double sigmaCap[] = {0.01, 0.03, 0.9, 0.4, 3.0, 2.6};
        for (int i = 0; i < 6; ++i) {
            checkMode("bar-like mode " + std::to_string(i + 1) + " (" + std::to_string(static_cast<int>(modes[i].frequencyHz)) + " Hz)",
                      an, modes[i], 0.0005, sigmaCap[i]);
        }
    }

    // ---------------------------------------------------------------- two modes 3 Hz apart, different decay
    {
        SyntheticImpactOptions o;
        o.noiseRms = 1e-4;
        o.clickAmplitude = 0.3;
        o.ringSeconds = 5.0;
        const SyntheticMode a{1000.0, 1.0, 0.3, 0.1}, b{1003.0, 1.6, 0.2, 1.3};
        const ImpactAnalysis an = run(synthesizeImpact({a, b}, o), o.sampleRate);
        expectTrue("pair 3 Hz apart: two peaks", an.modes.size() == 2);
        checkMode("pair 3 Hz, lower mode", an, a, 0.0005, 0.07);
        checkMode("pair 3 Hz, upper mode", an, b, 0.0005, 0.55);
    }
    {
        // Same spacing but both die within a fraction of a second: a window long enough to tell them apart is longer than
        // the ringing. The numbers may be poor, but they must not be reported as reliable when they are wrong.
        SyntheticImpactOptions o;
        o.noiseRms = 1e-4;
        o.clickAmplitude = 0.3;
        o.ringSeconds = 5.0;
        const SyntheticMode a{1000.0, 3.0, 0.3, 0.1}, b{1003.0, 5.0, 0.2, 1.3};
        const ImpactAnalysis an = run(synthesizeImpact({a, b}, o), o.sampleRate);
        bool neverConfidentlyWrong = true;
        for (const SyntheticMode& truth : {a, b}) {
            const MeasuredMode* m = nearest(an, truth.frequencyHz);
            if (m && m->decayValid && std::abs(m->sigma / truth.sigma - 1.0) > 0.25) neverConfidentlyWrong = false;
        }
        expectTrue("fast-decaying pair 3 Hz apart: no decay rate is reported reliable and wrong by more than 25%", neverConfidentlyWrong);
    }

    // ---------------------------------------------------------------- a split pair (0.5 Hz): the analysis must say it cannot tell
    {
        SyntheticImpactOptions o;
        o.noiseRms = 1e-4;
        o.ringSeconds = 4.0;
        const SyntheticMode a{1000.0, 1.5, 0.3, 0.0}, b{1000.5, 1.5, 0.3, 0.0};
        const ImpactAnalysis an = run(synthesizeImpact({a, b}, o), o.sampleRate);
        bool flagged = false;
        for (const auto& m : an.modes) {
            if (m.beating) flagged = true;
        }
        expectTrue("split pair 0.5 Hz: the decay is flagged as beating", flagged);
    }

    // ---------------------------------------------------------------- mains hum is not the object
    {
        SyntheticImpactOptions o;
        o.noiseRms = 1e-4;
        o.humHz = 50.0;
        o.humAmplitude = 0.02;
        o.clickAmplitude = 0.3;
        const SyntheticMode truth{820.0, 2.5, 0.4, 0.2};
        ImpactAnalysisOptions opt;
        opt.minFreqHz = 40.0;
        const ImpactAnalysis an = run(synthesizeImpact({truth}, o), o.sampleRate, opt);
        int humFlagged = 0;
        bool realFlagged = false;
        for (const auto& m : an.modes) {
            const double f = m.frequencyHz;
            if (std::abs(f - 50.0) < 1.0 || std::abs(f - 100.0) < 1.0 || std::abs(f - 150.0) < 1.0) humFlagged += m.stationary ? 1 : 0;
            if (std::abs(f - 820.0) < 2.0) realFlagged = m.stationary;
        }
        expectTrue("hum: 50, 100 and 150 Hz are marked as present before the strike", humFlagged == 3);
        expectTrue("hum: the real mode is not marked", !realFlagged);
        checkMode("hum: real mode 820 Hz", an, truth, 0.0005, 0.005);
    }

    // ---------------------------------------------------------------- sample rates and bit depths through a WAV file
    {
        struct Cfg {
            double fs;
            int bits;
            double capF;
            double capS;
        };
        for (const Cfg c : {Cfg{44100.0, 16, 0.0005, 0.005}, Cfg{96000.0, 24, 0.0005, 0.12}, Cfg{48000.0, 32, 0.0005, 0.015}}) {
            SyntheticImpactOptions o;
            o.sampleRate = c.fs;
            o.noiseRms = 2e-4;
            o.clickAmplitude = 0.4;
            const SyntheticMode truth{2345.6, 4.0, 0.4, 0.9};
            const std::vector<double> x = synthesizeImpact({truth}, o);
            const std::string path = "modal_analysis_test_tmp.wav";
            std::string err;
            if (!writeWavMono(path, x, static_cast<int>(c.fs), c.bits, err)) {
                std::printf("write failed: %s\n", err.c_str());
                return 2;
            }
            WavAudio wav;
            if (!readWavFile(path, wav, err)) {
                std::printf("read failed: %s\n", err.c_str());
                return 2;
            }
            std::remove(path.c_str());
            const std::vector<double> y = monoFromWav(wav, 0);
            double maxDiff = 0.0;
            for (size_t i = 0; i < x.size() && i < y.size(); ++i) maxDiff = std::max(maxDiff, std::abs(x[i] - y[i]));
            const double lsb = c.bits == 16 ? 1.0 / 32768.0 : c.bits == 24 ? 1.0 / 8388608.0 : 1e-6;
            expectTrue("WAV " + std::to_string(c.bits) + " bit " + std::to_string(static_cast<int>(c.fs)) + " Hz: samples within one step",
                       wav.sampleRate == static_cast<int>(c.fs) && y.size() == x.size() && maxDiff <= 1.01 * lsb);
            const ImpactAnalysis an = run(y, static_cast<double>(wav.sampleRate));
            checkMode("WAV " + std::to_string(c.bits) + " bit " + std::to_string(static_cast<int>(c.fs)) + " Hz", an, truth, c.capF, c.capS);
        }
    }

    // ---------------------------------------------------------------- no quiet lead-in, and a weak mode in noise
    {
        SyntheticImpactOptions o;
        o.leadInSeconds = 0.0;
        o.noiseRms = 1e-4;
        o.clickAmplitude = 0.3;
        const SyntheticMode truth{1500.0, 3.0, 0.3, 0.5};
        const ImpactAnalysis an = run(synthesizeImpact({truth}, o), o.sampleRate);
        expectTrue("no lead-in: a warning says so", !an.warnings.empty());
        checkMode("no lead-in", an, truth, 0.0003, 0.012);
    }
    {
        // 30 dB peak signal-to-noise per sample for the weak mode, strong mode alongside
        SyntheticImpactOptions o;
        o.noiseRms = 2e-3;
        o.clickAmplitude = 0.4;
        o.ringSeconds = 4.0;
        const SyntheticMode strong{600.0, 2.0, 0.5, 0.0}, weak{2100.0, 5.0, 0.06, 1.0};
        const ImpactAnalysis an = run(synthesizeImpact({strong, weak}, o), o.sampleRate);
        checkMode("noisy: strong mode", an, strong, 0.0005, 0.04);
        checkMode("noisy: weak mode", an, weak, 0.0007, 2.0);
    }

    // ---------------------------------------------------------------- the decay fit alone
    {
        // energies of a decay with a noise floor, each drawn with the exponential scatter of a noisy energy
        const double sigma = 1.7, P = 1.0, N = 1e-4;
        std::vector<double> t, E;
        unsigned s = 12345;
        auto uni = [&]() {
            s = s * 1664525u + 1013904223u;
            return (static_cast<double>(s >> 8) + 0.5) / 16777216.0;
        };
        for (int j = 0; j < 120; ++j) {
            const double tj = 0.05 + 0.05 * j;
            const double m = P * std::exp(-2.0 * sigma * tj) + N;
            E.push_back(m * (1.0 + 0.04 * (uni() - 0.5)));
            t.push_back(tj);
        }
        DecayFit fit;
        const bool ok = fitEnergyDecay(t, E, fit);
        expectTrue("decay fit: converges", ok);
        record("decay fit with noise floor: decay rate", sigma, fit.sigma, 0.1);
        record("decay fit with noise floor: noise power", N, fit.noisePower, 0.4);

        // Regression: flat/noisy curve with sharp transient dip must never diverge to p.a = +600
        std::vector<double> tDip, eDip;
        double eDipMax = 0.0;
        for (int j = 0; j < 40; ++j) {
            const double tj = 0.25 + 0.05 * j;
            const double val = (j == 20) ? 1e-12 : (1.0e-4 * (1.0 + 0.35 * (uni() - 0.5)));
            eDipMax = std::max(eDipMax, val);
            tDip.push_back(tj);
            eDip.push_back(val);
        }
        DecayFit fitDip;
        const bool okDip = fitEnergyDecay(tDip, eDip, fitDip);
        expectTrue("decay fit flat+dip: converges without log-amplitude divergence",
                   okDip && std::isfinite(fitDip.power0) && fitDip.power0 <= 1e7 * eDipMax);
    }

    // ---------------------------------------------------------------- many random sets of modes
    {
        // 60 recordings of 4 to 14 modes: frequencies log-uniform from 100 Hz to 8 kHz at least 10% apart, decay rates 0.3 to 25 /s,
        // amplitudes 0.01 to 0.3, noise 5e-5 to 1e-3 rms. A mode counts as findable when a matched filter would see it by 30 dB; a
        // weak wide line under the skirt of a strong neighbour can still be missed, so the rate is below 100%.
        std::mt19937 g(5);
        auto uni = [&](double a, double b) { return a + (b - a) * (static_cast<double>(g()) / 4294967296.0); };
        auto logUni = [&](double a, double b) { return std::exp(uni(std::log(a), std::log(b))); };
        int findable = 0, found = 0, extra = 0, validCount = 0, confidentlyWrong = 0;
        std::vector<double> fErr, sErr;
        for (int trial = 0; trial < 60; ++trial) {
            const int count = 4 + static_cast<int>(g() % 11);
            std::vector<SyntheticMode> modes;
            while (static_cast<int>(modes.size()) < count) {
                const double f = logUni(100.0, 8000.0);
                bool apart = true;
                for (const auto& m : modes) apart = apart && std::abs(m.frequencyHz / f - 1.0) >= 0.10;
                if (apart) modes.push_back({f, logUni(0.3, 25.0), logUni(0.01, 0.3), uni(0.0, 6.28)});
            }
            SyntheticImpactOptions o;
            o.noiseRms = logUni(5e-5, 1e-3);
            o.clickAmplitude = 0.5;
            o.leadInSeconds = 0.8;
            o.ringSeconds = 6.0;
            o.seed = 100u + static_cast<unsigned>(trial);
            const ImpactAnalysis an = run(synthesizeImpact(modes, o), o.sampleRate);
            std::vector<bool> used(an.modes.size(), false);
            for (const auto& m : modes) {
                const double matched = 10.0 * std::log10(m.amplitude * m.amplitude * o.sampleRate / (8.0 * m.sigma * o.noiseRms * o.noiseRms));
                int best = -1;
                double bestD = 0.003;
                for (size_t i = 0; i < an.modes.size(); ++i) {
                    const double d = std::abs(an.modes[i].frequencyHz / m.frequencyHz - 1.0);
                    if (d < bestD) {
                        bestD = d;
                        best = static_cast<int>(i);
                    }
                }
                if (matched >= 30.0) ++findable;
                if (best < 0) continue;
                used[static_cast<size_t>(best)] = true;
                if (matched >= 30.0) ++found;
                fErr.push_back(100.0 * std::abs(an.modes[static_cast<size_t>(best)].frequencyHz / m.frequencyHz - 1.0));
                if (an.modes[static_cast<size_t>(best)].decayValid) {
                    ++validCount;
                    const double e = 100.0 * std::abs(an.modes[static_cast<size_t>(best)].sigma / m.sigma - 1.0);
                    sErr.push_back(e);
                    if (e > 15.0) ++confidentlyWrong;
                }
            }
            for (bool u : used) extra += u ? 0 : 1;
        }
        auto pct = [](std::vector<double> v, double q) {
            if (v.empty()) return 0.0;
            std::sort(v.begin(), v.end());
            return v[static_cast<size_t>(q * static_cast<double>(v.size() - 1))];
        };
        atLeast("random sets: findable modes that were found, percent", 100.0 * found / std::max(findable, 1), 90.0);
        atMost("random sets: peaks that belong to no mode, out of 60 recordings", static_cast<double>(extra), 2.0);
        atMost("random sets: median frequency error, percent", pct(fErr, 0.5), 0.0005);
        atMost("random sets: 95th percentile frequency error, percent", pct(fErr, 0.95), 0.02);
        atMost("random sets: median decay-rate error, percent", pct(sErr, 0.5), 1.0);
        atMost("random sets: 95th percentile decay-rate error, percent", pct(sErr, 0.95), 6.0);
        expectTrue("random sets: no decay rate reported as reliable is wrong by more than 15%", confidentlyWrong == 0);
        std::printf("random sets: %d findable, %d found, %d extra peaks, %d decay rates marked reliable of which %d wrong by >15%%\n", findable, found,
                    extra, validCount, confidentlyWrong);
    }

    return report();
}
