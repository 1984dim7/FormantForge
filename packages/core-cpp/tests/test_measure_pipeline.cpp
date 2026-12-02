// The measurement procedure end to end (ratchet): specimen file -> FEM prediction -> recording -> analysis -> comparison.
//
// There is no real object here. A recording is made from the prediction of an object whose Young's modulus is changed on
// purpose, then compared with the prediction for the nominal object. The procedure has to find the change (the whole
// spectrum scales by sqrt(E ratio)), pair every mode with the right partner, leave no spread between the modes, and give back
// the damping law the recording was made with. See AccuracyTable.hpp for the rules of the caps.
//
// Run: ctest --test-dir build/core-release -R measure_pipeline -V

#include "formant/analysis/Comparison.hpp"
#include "formant/analysis/MiniJson.hpp"
#include "formant/analysis/ModeMatching.hpp"
#include "formant/analysis/SpecimenModel.hpp"
#include "formant/analysis/SyntheticImpact.hpp"
#include "AccuracyTable.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace ff;
using namespace ff::analysis;
using namespace fftest;

namespace {

SpecimenSpec parseOrDie(const char* text) {
    SpecimenSpec s;
    std::string err;
    if (!parseSpecimenJson(text, s, err)) {
        std::printf("specimen file rejected: %s\n", err.c_str());
        std::exit(2);
    }
    return s;
}

const char* kAluminiumBar = R"({
    // a flat aluminium bar
    "name": "al-bar", "shape": "bar", "length_mm": 300, "width_mm": 25, "thickness_mm": 3, "mass_g": 60.7,
    "material": "aluminium", "strike": { "along_length": 0.47, "across_width": 0.5 }
})";

const char* kSprucePlate = R"({
    "name": "spruce-plate", "shape": "plate", "length_mm": 300, "width_mm": 200, "thickness_mm": 4, "mass_g": 99.0,
    "material": { "preset": "spruce", "youngs_modulus_GPa": 12.0 }, "strike": { "along_length": 0.2, "across_width": 0.3 }
})";

const char* kAluminiumPlate = R"({
    "name": "al-plate", "shape": "plate", "length_mm": 200, "width_mm": 200, "thickness_mm": 2,
    "material": "aluminium", "strike": { "along_length": 0.2, "across_width": 0.3 }
})";

const char* kSpruceBar = R"({
    "name": "spruce-bar", "shape": "bar", "length_mm": 400, "width_mm": 30, "thickness_mm": 10, "mass_g": 51.6,
    "material": { "preset": "spruce", "youngs_modulus_GPa": 12.5 }, "strike": { "along_length": 0.4, "across_width": 0.5 }
})";

struct RunResult {
    Comparison c;
    SpecimenPrediction truth;
};

// A recording of the object with E x youngsScale, compared with the nominal prediction.
RunResult runEndToEnd(const SpecimenSpec& spec, double youngsScale, double noiseDb) {
    RunResult r;
    std::string err;
    PredictOptions truthOpt;
    truthOpt.maxModes = 24;
    truthOpt.maxFreqHz = 12000.0;
    truthOpt.refine = 1;
    truthOpt.sensitivity = false;
    truthOpt.checkConvergence = false;
    truthOpt.youngsScale = youngsScale;
    if (!predictSpecimen(spec, truthOpt, r.truth, err)) {
        std::printf("prediction failed: %s\n", err.c_str());
        std::exit(2);
    }
    SyntheticImpactOptions so;
    so.sampleRate = 48000.0;
    so.ringSeconds = 7.0;
    so.noiseRms = std::pow(10.0, noiseDb / 20.0);
    so.clickAmplitude = 0.4;
    so.normalizePeakTo = 0.6;
    const std::vector<double> x = synthesizeImpact(idealTapModes(r.truth, so.sampleRate), so);

    ComparisonOptions co;
    co.predict.refine = 1;
    co.predict.sensitivity = false;
    co.predict.checkConvergence = false;
    if (!compareRecording(x, so.sampleRate, spec, co, r.c, err)) {
        std::printf("comparison failed: %s\n", err.c_str());
        std::exit(2);
    }
    return r;
}

} // namespace

int main() {
    // ---------------------------------------------------------------- the specimen file
    {
        SpecimenSpec s = parseOrDie(kAluminiumBar);
        expectTrue("specimen file: millimetres and grams become metres and kilograms", std::abs(s.lengthM - 0.3) < 1e-12 && std::abs(s.massKg - 0.0607) < 1e-12);
        expectTrue("specimen file: comments are accepted and the strike is read", std::abs(s.strikeU - 0.47) < 1e-12 && std::abs(s.strikeV - 0.5) < 1e-12);
        expectTrue("specimen file: the density follows from the mass", std::abs(specimenDensity(s) - 0.0607 / (0.3 * 0.025 * 0.003)) < 1e-9);
        SpecimenSpec w = parseOrDie(kSprucePlate);
        expectTrue("specimen file: a preset with an overridden modulus", std::abs(w.material.youngsModulusPa - 12.0e9) < 1.0 && w.material.transverseRatio < 0.2);

        const char* bad[] = {
            R"({"shape": "bar", "length_mm": 300, "width_mm": 25, "material": "aluminium"})",                       // no thickness
            R"({"shape": "cylinder", "length_mm": 300, "width_mm": 25, "thickness_mm": 3, "material": "aluminium"})", // unknown shape
            R"({"shape": "bar", "length_mm": 300, "width_mm": 25, "thickness_mm": 3, "material": "unobtainium"})",    // unknown material
            R"({"shape": "bar", "length_mm": 300, "width_mm": 25, "thickness_mm": 3})",                              // no material
            R"({"shape": "bar", "length_mm": 300 "width_mm": 25})",                                                  // syntax error
            R"({"shape": "bar", "length_mm": 300, "width_mm": 25, "thickness_mm": 3, "material": "custom"})",         // custom without numbers
        };
        int rejected = 0;
        for (const char* text : bad) {
            SpecimenSpec t;
            std::string err;
            if (!parseSpecimenJson(text, t, err) && !err.empty()) ++rejected;
        }
        expectTrue("specimen file: six faulty files are all refused with a message", rejected == 6);
    }

    // ---------------------------------------------------------------- pairing modes
    {
        // A bar struck at its centre: only the odd bending modes ring, the others are barely excited.
        const std::vector<double> model = {173.3, 478.0, 938.1, 1192.2, 1409.3, 1552.6, 2322.1, 2396.9, 3246.8, 3626.2};
        const std::vector<bool> excited = {true, false, true, false, false, false, true, false, false, false};
        const double s = 1.0373;
        MatchOptions mo;
        {
            // the three excited modes scaled, plus a peak that has no partner
            const std::vector<double> measured = {model[0] * s, 1700.0, model[2] * s, model[6] * s};
            const MatchResult m = matchModes(measured, model, excited, mo);
            record("pairing: whole-spectrum scale with a stray peak", s, m.scale, 0.0005);
            expectTrue("pairing: three pairs, the stray peak left over", m.pairs.size() == 3 && m.unmatchedMeasured.size() == 1 && m.unmatchedMeasured[0] == 1);
            atMost("pairing: spread of the pairs around the scale, percent", m.spreadPct, 0.01);
            expectTrue("pairing: the right modes were paired",
                       m.pairs.size() == 3 && m.pairs[0].predicted == 0 && m.pairs[1].predicted == 2 && m.pairs[2].predicted == 6);
        }
        {
            // an off-centre strike: every mode shows; one mode sits 1.2% off the others
            std::vector<double> measured;
            for (size_t j = 0; j < 6; ++j) measured.push_back(model[j] * 0.93 * (j == 3 ? 1.012 : 1.0));
            const MatchResult m = matchModes(measured, model, excited, mo);
            record("pairing: scale 0.93 with every mode present (one mode 1.2% off pulls it 0.2%)", 0.93, m.scale, 0.25);
            expectTrue("pairing: all six paired", m.pairs.size() == 6);
        }
        {
            MatchOptions fixed;
            fixed.fixScale = true;
            fixed.fixedScale = 1.0;
            const MatchResult m = matchModes({model[0] * 1.02, model[2] * 1.02}, model, excited, fixed);
            record("pairing: fixed scale 1 keeps it", 1.0, m.scale, 0.0);
            expectTrue("pairing: the fixed scale still pairs the modes 2% off", m.pairs.size() == 2);
        }
        expectTrue("pairing: no measured peaks, nothing paired", matchModes({}, model, excited, mo).pairs.empty());
    }

    // ---------------------------------------------------------------- damping laws
    {
        std::vector<double> f, rayleigh, loss;
        for (double hz : {173.0, 477.0, 936.0, 1547.0, 2311.0, 3228.0, 4326.0}) {
            f.push_back(hz);
            const double w = 2.0 * 3.14159265358979323846 * hz;
            rayleigh.push_back(0.5 * (0.55 + 5.0e-8 * w * w));
            loss.push_back(0.5 * 4.0e-4 * w);
        }
        const DampingFit a = fitDampingLaws(f, rayleigh);
        record("damping: Rayleigh alpha recovered", 0.55, 2.0 * a.rayleighA, 0.0005);
        record("damping: Rayleigh beta recovered", 5.0e-8, 2.0 * a.rayleighB, 0.0005);
        expectTrue("damping: a Rayleigh decay is fitted better by the Rayleigh law than by a loss factor", a.rayleighRmsRel < 0.001 && a.lossRmsRel > 0.1);
        const DampingFit b = fitDampingLaws(f, loss);
        record("damping: loss factor recovered", 4.0e-4, b.lossFactor, 0.0005);
        expectTrue("damping: a constant loss factor is fitted by both laws, the loss factor with one number", b.lossRmsRel < 0.001);
        expectTrue("damping: needs two modes", !fitDampingLaws({173.0}, {0.3}).ok);
    }

    // ---------------------------------------------------------------- end to end: aluminium bar, stiffer than its file says
    {
        const SpecimenSpec spec = parseOrDie(kAluminiumBar);
        const RunResult r = runEndToEnd(spec, 1.04, -75.0);
        const Comparison& c = r.c;
        record("aluminium bar E x 1.04: whole-spectrum scale", std::sqrt(1.04), c.scale, 0.005);
        record("aluminium bar E x 1.04: implied Young's modulus, GPa", 69.0 * 1.04, c.impliedYoungsGPa, 0.01);
        atMost("aluminium bar E x 1.04: spread of the modes around the scale, percent", c.match.spreadPct, 0.01);
        atLeast("aluminium bar E x 1.04: modes paired", static_cast<double>(c.match.pairs.size()), 8.0);
        atMost("aluminium bar E x 1.04: peaks without a partner", static_cast<double>(c.match.unmatchedMeasured.size()), 0.0);
        record("aluminium bar E x 1.04: damping law, alpha", 0.55, 2.0 * c.damping.rayleighA, 0.8);
        record("aluminium bar E x 1.04: damping law, beta", 5.5e-8, 2.0 * c.damping.rayleighB, 1.6);
    }

    // ---------------------------------------------------------------- end to end: a bar that is softer, in more noise; hit at another place
    {
        SpecimenSpec spec = parseOrDie(kAluminiumBar);
        spec.strikeU = 0.18;
        spec.strikeV = 0.35;
        const RunResult r = runEndToEnd(spec, 0.93, -60.0);
        const Comparison& c = r.c;
        record("aluminium bar E x 0.93, strike 18%/35%, noise -60 dBFS: scale", std::sqrt(0.93), c.scale, 0.005);
        atMost("aluminium bar E x 0.93, strike 18%/35%: spread of the modes around the scale, percent", c.match.spreadPct, 0.02);
        atLeast("aluminium bar E x 0.93, strike 18%/35%: modes paired", static_cast<double>(c.match.pairs.size()), 8.0);
        // Off the centre line the torsion and width-bending modes ring as well.
        int twisting = 0;
        for (const auto& p : c.match.pairs) {
            const std::string& k = c.prediction.modes[static_cast<size_t>(p.predicted)].kind;
            if (k == "torsion" || k == "bend-width") ++twisting;
        }
        atLeast("aluminium bar, strike 18%/35%: torsion and width-bending modes paired", static_cast<double>(twisting), 2.0);
    }

    // ---------------------------------------------------------------- end to end: free plates
    {
        const SpecimenSpec spec = parseOrDie(kAluminiumPlate);
        const RunResult r = runEndToEnd(spec, 1.06, -75.0);
        const Comparison& c = r.c;
        record("aluminium plate E x 1.06: whole-spectrum scale", std::sqrt(1.06), c.scale, 0.001);
        atMost("aluminium plate E x 1.06: spread of the modes around the scale, percent", c.match.spreadPct, 0.02);
        atLeast("aluminium plate E x 1.06: modes paired", static_cast<double>(c.match.pairs.size()), 6.0);
    }
    {
        const SpecimenSpec spec = parseOrDie(kSprucePlate);
        const RunResult r = runEndToEnd(spec, 0.85, -70.0);
        const Comparison& c = r.c;
        record("spruce plate E x 0.85: whole-spectrum scale", std::sqrt(0.85), c.scale, 0.004);
        atMost("spruce plate E x 0.85: spread of the modes around the scale, percent", c.match.spreadPct, 0.02);
        atLeast("spruce plate E x 0.85: modes paired", static_cast<double>(c.match.pairs.size()), 6.0);
    }

    // ---------------------------------------------------------------- end to end: a wooden bar
    {
        const SpecimenSpec spec = parseOrDie(kSpruceBar);
        const RunResult r = runEndToEnd(spec, 1.15, -70.0);
        const Comparison& c = r.c;
        record("spruce bar E x 1.15: whole-spectrum scale", std::sqrt(1.15), c.scale, 0.01);
        record("spruce bar E x 1.15: implied Young's modulus along the grain, GPa", 12.5 * 1.15, c.impliedYoungsGPa, 0.02);
        atMost("spruce bar E x 1.15: spread of the modes around the scale, percent", c.match.spreadPct, 0.02);
        atLeast("spruce bar E x 1.15: modes paired (wood damps fast: a few modes)", static_cast<double>(c.match.pairs.size()), 4.0);
    }

    return report();
}
