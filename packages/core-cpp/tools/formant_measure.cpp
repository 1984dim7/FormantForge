// formant_measure: compare a recording of a struck bar or plate with the engine's FEM prediction of the same object.
//
//   formant_measure analyze <recording.wav> [--json out.json] [--svg out.svg]
//   formant_measure compare <recording.wav> <specimen.json> [--strike u,v] [--json out.json] [--svg out.svg]
//   formant_measure predict <specimen.json> [--strike u,v] [--json out.json]
//   formant_measure synth   <specimen.json> <out.wav> [--stiffness 1.04] [--noise-db -75]
//
// The procedure for recording and measuring is in docs/validation/measurement-protocol.md.

#include "formant/analysis/Comparison.hpp"
#include "formant/analysis/MiniJson.hpp"
#include "formant/analysis/ModalAnalysis.hpp"
#include "formant/analysis/ModeMatching.hpp"
#include "formant/analysis/SpecimenModel.hpp"
#include "formant/analysis/SyntheticImpact.hpp"
#include "formant/analysis/WavIo.hpp"
#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/AcousticRadiation.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ObjStlLoader.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace ff;
using namespace ff::analysis;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string fmt(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;
    bool has(const std::string& k) const { return options.count(k) != 0; }
    double num(const std::string& k, double fallback) const {
        auto it = options.find(k);
        return it == options.end() ? fallback : std::atof(it->second.c_str());
    }
    std::string str(const std::string& k, const std::string& fallback = "") const {
        auto it = options.find(k);
        return it == options.end() ? fallback : it->second;
    }
};

bool parseArgs(int argc, char** argv, int start, Args& a, std::string& err) {
    static const char* kFlags[] = {"--no-sensitivity", "--no-convergence", "--physical-damping", "--quiet", "--help"};
    for (int i = start; i < argc; ++i) {
        const std::string s = argv[i];
        if (s.rfind("--", 0) == 0) {
            bool flag = false;
            for (const char* f : kFlags) flag = flag || (s == f);
            if (flag) {
                a.options[s.substr(2)] = "1";
            } else {
                if (i + 1 >= argc) {
                    err = "the option " + s + " needs a value";
                    return false;
                }
                a.options[s.substr(2)] = argv[++i];
            }
        } else {
            a.positional.push_back(s);
        }
    }
    return true;
}

bool readText(const std::string& path, std::string& text, std::string& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = "cannot open " + path;
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool writeText(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << text;
    return out.good();
}

std::string num(double v, int digits = 6) {
    if (!std::isfinite(v)) return "null";
    return fmt("%.*g", digits, v);
}

bool applyStrike(const Args& a, SpecimenSpec& spec, std::string& err) {
    if (!a.has("strike")) return true;
    double u = 0.0, v = 0.0;
    if (std::sscanf(a.str("strike").c_str(), "%lf,%lf", &u, &v) != 2 || u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) {
        err = "--strike wants two fractions between 0 and 1, like 0.5,0.5 (along the length, across the width)";
        return false;
    }
    spec.strikeU = u;
    spec.strikeV = v;
    return true;
}

bool applySensor(const Args& a, SpecimenSpec& spec, std::string& err) {
    if (!a.has("sensor")) return true;
    double u = 0.0, v = 0.0;
    if (std::sscanf(a.str("sensor").c_str(), "%lf,%lf", &u, &v) != 2 || u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) {
        err = "--sensor wants two fractions between 0 and 1, like 1.0,0.0 (along the length, across the width)";
        return false;
    }
    spec.hasSensor = true;
    spec.sensorU = u;
    spec.sensorV = v;
    return true;
}

ImpactAnalysisOptions analysisOptions(const Args& a) {
    ImpactAnalysisOptions o;
    o.minFreqHz = a.num("fmin", o.minFreqHz);
    o.maxFreqHz = a.num("fmax", o.maxFreqHz);
    o.peakSnrDb = a.num("snr", o.peakSnrDb);
    o.maxModes = static_cast<int>(a.num("max-modes", o.maxModes));
    o.skipMs = a.num("skip-ms", o.skipMs);
    o.maxSeconds = a.num("max-seconds", o.maxSeconds);
    return o;
}

bool loadRecording(const std::string& path, const Args& a, std::vector<double>& mono, double& fs, std::string& err) {
    WavAudio wav;
    if (!readWavFile(path, wav, err)) return false;
    int channel = a.has("channel") ? static_cast<int>(a.num("channel", -1)) : -1;
    if (channel >= static_cast<int>(wav.channels.size())) {
        err = "the file has " + std::to_string(wav.channels.size()) + " channels; --channel counts from 0";
        return false;
    }
    mono = monoFromWav(wav, channel);
    fs = wav.sampleRate;
    return true;
}

// ----------------------------------------------------------------------------------------------- printing

void printRecordingSummary(const ImpactAnalysis& an) {
    std::printf("Recording   %.0f Hz, %.2f s long, strike at %.3f s, analysed %.3f to %.3f s (bin %.3f Hz)\n", an.sampleRate, an.durationSec,
                an.onsetSec, an.analysisStartSec, an.analysisEndSec, an.binHz);
    std::printf("            peak %.1f dBFS, lead-in noise %s, %zu peaks found\n", 20.0 * std::log10(std::max(an.peakFullScale, 1e-9)),
                an.noiseFloorDbfs > -299.0 ? (an.noiseFloorDbfs < -200.0 ? "digital silence" : fmt("%.1f dBFS", an.noiseFloorDbfs).c_str()) : "unknown", an.modes.size());
    for (const auto& w : an.warnings) std::printf("  WARNING   %s\n", w.c_str());
}

void printMeasuredTable(const ImpactAnalysis& an) {
    std::printf("\n  #      Hz        level    SNR      decay 1/s   zeta        T60 s   notes\n");
    int i = 0;
    for (const auto& m : an.modes) {
        ++i;
        std::string decay = m.decayValid ? fmt("%9.3f   %9.2e  %7.2f", m.sigma, m.zeta, m.t60Sec) : "        -           -        -";
        std::printf("%3d  %9.3f  %6.1f dB %5.1f dB  %s   %s%s\n", i, m.frequencyHz, m.levelDb, m.peakSnrDb, decay.c_str(),
                    m.stationary ? "[before strike] " : "", m.note.c_str());
    }
}

void printPrediction(const SpecimenSpec& spec, const SpecimenPrediction& pr) {
    std::printf("Model       %s: %s %.2f x %.2f x %.2f mm, %s%.1f g, density %.1f kg/m3, E %.2f GPa, nu %.3f\n", spec.name.c_str(),
                spec.shape.c_str(), spec.lengthM * 1e3, spec.widthM * 1e3, spec.thicknessM * 1e3,
                spec.massKg > 0.0 ? "measured mass " : "mass from density ", pr.modelMassKg * 1e3, pr.densityKgM3, spec.material.youngsModulusPa * 1e-9,
                spec.material.poissonRatio);
    std::printf("            %d elements, %d dof, solved in %.0f ms; struck at %.0f%% of the length, %.0f%% of the width\n", pr.elements, pr.dofs,
                pr.solveMs, 100.0 * spec.strikeU, 100.0 * spec.strikeV);
    for (const auto& n : pr.notes) std::printf("  NOTE      %s\n", n.c_str());
}

// ----------------------------------------------------------------------------------------------- comparison

void printComparison(const Comparison& c) {
    const auto& an = c.analysis;
    const auto& pr = c.prediction;
    std::printf("\nModes matched with the model (strike at %.0f%% / %.0f%%)\n", 100.0 * c.specimen.strikeU, 100.0 * c.specimen.strikeV);
    std::printf("\n  #  measured Hz  model Hz   as built   after scale   mode                 decay 1/s  model 1/s     diff      T60 s       level\n");
    int row = 0;
    for (const auto& p : c.match.pairs) {
        ++row;
        const MeasuredMode& m = an.modes[static_cast<size_t>(c.measuredIndex[static_cast<size_t>(p.measured)])];
        const PredictedMode& q = pr.modes[static_cast<size_t>(p.predicted)];
        const std::string kind = q.kind.empty() ? "" : fmt("%s %d", q.kind.c_str(), q.order);
        std::string decay;
        if (m.decayValid) {
            const double relPct = (q.sigma > 0.0) ? (100.0 * (m.sigma / q.sigma - 1.0)) : 0.0;
            decay = fmt("%9.3f  %9.3f  %+6.1f%%  %7.2f", m.sigma, q.sigma, relPct, m.t60Sec);
        } else {
            decay = fmt("        -  %9.3f        -        -", q.sigma);
        }
        std::printf("%3d  %10.3f  %9.3f  %+8.3f%%   %+8.3f%%   %-19s %s  %6.1f dB%s\n", row, m.frequencyHz, q.frequencyHz,
                    100.0 * (p.ratioAsIs - 1.0), 100.0 * (p.ratioAfterScale - 1.0), kind.c_str(), decay.c_str(), m.levelDb,
                    q.excited ? "" : "   (barely excited at this strike)");
    }

    std::printf("\nWhole-spectrum scale   measured = %.5f x model   (spread of the modes around it: %.3f%%)\n", c.scale, c.match.spreadPct);
    if (c.match.pairs.size() >= 1) {
        const double stiffRatio = c.scale * c.scale;
        std::printf("                       so sqrt(E / density) is %+.2f%% off what the model assumed; with the density the model used\n"
                    "                       (%.0f kg/m3) the Young's modulus along the length that fits is %.2f GPa (model: %.2f GPa, ratio %.4f)\n",
                    100.0 * (c.scale - 1.0), pr.densityKgM3, c.impliedYoungsGPa, c.specimen.material.youngsModulusPa * 1e-9, stiffRatio);
        std::printf("                       Measured dimensions and mass alone leave %.2f%% (1 sigma) in the frequencies, %.2f%% in that modulus.\n",
                    c.inputUncertaintyPct, 2.0 * c.inputUncertaintyPct);
        double worstMesh = 0.0;
        const PredictedMode* worstMode = nullptr;
        for (const auto& p : c.match.pairs) {
            const PredictedMode& q = pr.modes[static_cast<size_t>(p.predicted)];
            if (std::abs(q.discretizationPct) > worstMesh) {
                worstMesh = std::abs(q.discretizationPct);
                worstMode = &q;
            }
        }
        if (worstMode) {
            std::printf("                       Mesh refinement changes the paired modes by at most %.2f%% (at %.0f Hz): the model's own numerical error is smaller.\n",
                        worstMesh, worstMode->frequencyHz);
        }
    }
    if (c.match.pairs.size() >= 2) {
        std::printf("                       How to read it: the scale moves every mode by the same factor (a different E or density, or a size error).\n"
                    "                       The spread is what no single factor explains: the ratios between modes, i.e. the shape of the model,\n"
                    "                       its boundary condition, the orthotropy of the material, or a mode that was matched to the wrong partner.\n");
    }

    if (c.scale <= 0.8005 || c.scale >= 1.2495) {
        std::printf("\n  WARNING   the best scale is at the edge of the range that was searched (0.80 to 1.25). Check the dimensions, the mass and the\n"
                    "            material in the specimen file, or fix the scale yourself with --scale and read the pairs.\n");
    }
    if (!c.match.unmatchedMeasured.empty()) {
        std::printf("\nPeaks in the recording with no partner in the model (a mode the model does not have at this strike, a resonance of the supports or\n"
                    "of the microphone, or a real difference between the object and the model):\n");
        for (int k : c.match.unmatchedMeasured) {
            const MeasuredMode& m = an.modes[static_cast<size_t>(c.measuredIndex[static_cast<size_t>(k)])];
            std::printf("   %9.3f Hz   %6.1f dB\n", m.frequencyHz, m.levelDb);
        }
    }
    if (!c.match.unmatchedPredictedExcited.empty()) {
        std::printf("\nModes the model expects to ring at this strike that were not found:\n");
        for (int j : c.match.unmatchedPredictedExcited) {
            const PredictedMode& q = pr.modes[static_cast<size_t>(j)];
            std::printf("   %9.3f Hz   %-15s %d   (scaled: %.3f Hz)   %s\n", q.frequencyHz, q.kind.c_str(), q.order, q.frequencyHz * c.scale,
                        q.frequencyHz * c.scale > an.sampleRate * 0.45 ? "above the analysed band" : "too weak, too short-lived, or hidden by a neighbour");
        }
    }

    if (c.damping.ok) {
        std::printf("\nDecay of the modes with a clean fit (%d)\n", c.damping.count);
        std::printf("   sigma = a + b w^2 (the engine's law, a = alpha/2, b = beta/2):   alpha %.4g, beta %.4g   rms misfit %.1f%%\n",
                    2.0 * c.damping.rayleighA, 2.0 * c.damping.rayleighB, 100.0 * c.damping.rayleighRmsRel);
        std::printf("   sigma = eta w / 2 (one loss factor for all modes):             eta %.4g                    rms misfit %.1f%%\n",
                    c.damping.lossFactor, 100.0 * c.damping.lossRmsRel);
        std::printf("   engine, this material:                                          alpha %.4g, beta %.4g\n", c.specimen.material.rayleighAlpha,
                    c.specimen.material.rayleighBeta);
        std::printf("   The recording includes losses of the supports and of the radiated sound, which the model does not have.\n");
    }
}

std::string comparisonJson(const Comparison& c, const std::string& wavPath) {
    const auto& an = c.analysis;
    std::string j = "{\n";
    j += "  \"recording\": {\"file\": \"" + jsonEscape(wavPath) + "\", \"sampleRate\": " + num(an.sampleRate) + ", \"durationSec\": " + num(an.durationSec) +
         ", \"onsetSec\": " + num(an.onsetSec) + ", \"analysisStartSec\": " + num(an.analysisStartSec) + ", \"analysisEndSec\": " + num(an.analysisEndSec) +
         ", \"noiseFloorDbfs\": " + num(an.noiseFloorDbfs) + ", \"peakFullScale\": " + num(an.peakFullScale) + ", \"clippedFraction\": " + num(an.clippedFraction) + "},\n";
    j += "  \"specimen\": {\"name\": \"" + jsonEscape(c.specimen.name) + "\", \"shape\": \"" + c.specimen.shape + "\", \"length_mm\": " + num(c.specimen.lengthM * 1e3) +
         ", \"width_mm\": " + num(c.specimen.widthM * 1e3) + ", \"thickness_mm\": " + num(c.specimen.thicknessM * 1e3) + ", \"mass_g\": " + num(c.specimen.massKg * 1e3) +
         ", \"densityKgM3\": " + num(c.prediction.densityKgM3) + ", \"youngsModulusGPa\": " + num(c.specimen.material.youngsModulusPa * 1e-9) + ", \"strike\": [" +
         num(c.specimen.strikeU) + ", " + num(c.specimen.strikeV) + "]},\n";
    j += "  \"scale\": " + num(c.scale) + ",\n  \"scaleSpreadPercent\": " + num(c.match.spreadPct) + ",\n  \"impliedYoungsModulusGPa\": " + num(c.impliedYoungsGPa) +
         ",\n  \"inputUncertaintyPercent\": " + num(c.inputUncertaintyPct) + ",\n";
    j += "  \"matches\": [\n";
    for (size_t i = 0; i < c.match.pairs.size(); ++i) {
        const auto& p = c.match.pairs[i];
        const MeasuredMode& m = an.modes[static_cast<size_t>(c.measuredIndex[static_cast<size_t>(p.measured)])];
        const PredictedMode& q = c.prediction.modes[static_cast<size_t>(p.predicted)];
        j += "    {\"measuredHz\": " + num(m.frequencyHz) + ", \"modelHz\": " + num(q.frequencyHz) + ", \"ratio\": " + num(p.ratioAsIs) +
             ", \"ratioAfterScale\": " + num(p.ratioAfterScale) + ", \"kind\": \"" + q.kind + "\", \"order\": " + std::to_string(q.order) +
             ", \"levelDb\": " + num(m.levelDb) + ", \"amplitude\": " + num(m.amplitude) +
             ", \"modelExcitationDb\": " + num(q.excitationDb) + ", \"modelResponse\": " + num(q.response) +
             ", \"decayValid\": " + (m.decayValid ? "true" : "false") +
             ", \"sigma\": " + num(m.sigma) + ", \"modelSigma\": " + num(q.sigma) +
             ", \"zeta\": " + num(m.zeta) + ", \"t60Sec\": " + num(m.t60Sec) + ", \"modelInputUncertaintyPercent\": " + num(q.inputUncertaintyPct) +
             ", \"modelMeshDifferencePercent\": " + num(q.discretizationPct) + "}" + (i + 1 < c.match.pairs.size() ? ",\n" : "\n");
    }
    j += "  ],\n  \"unmatchedMeasuredHz\": [";
    for (size_t i = 0; i < c.match.unmatchedMeasured.size(); ++i) {
        j += (i ? ", " : "") + num(an.modes[static_cast<size_t>(c.measuredIndex[static_cast<size_t>(c.match.unmatchedMeasured[i])])].frequencyHz);
    }
    j += "],\n  \"unmatchedModelHz\": [";
    for (size_t i = 0; i < c.match.unmatchedPredictedExcited.size(); ++i) {
        j += (i ? ", " : "") + num(c.prediction.modes[static_cast<size_t>(c.match.unmatchedPredictedExcited[i])].frequencyHz);
    }
    j += "],\n  \"damping\": {\"ok\": " + std::string(c.damping.ok ? "true" : "false") + ", \"count\": " + std::to_string(c.damping.count) +
         ", \"rayleighAlpha\": " + num(2.0 * c.damping.rayleighA) + ", \"rayleighBeta\": " + num(2.0 * c.damping.rayleighB) +
         ", \"rayleighRmsRel\": " + num(c.damping.rayleighRmsRel) + ", \"lossFactor\": " + num(c.damping.lossFactor) +
         ", \"lossRmsRel\": " + num(c.damping.lossRmsRel) + "},\n  \"warnings\": [";
    for (size_t i = 0; i < an.warnings.size(); ++i) j += (i ? ", \"" : "\"") + jsonEscape(an.warnings[i]) + "\"";
    j += "]\n}\n";
    return j;
}

std::string analysisJson(const ImpactAnalysis& an, const std::string& wavPath) {
    std::string j = "{\n  \"recording\": {\"file\": \"" + jsonEscape(wavPath) + "\", \"sampleRate\": " + num(an.sampleRate) + ", \"durationSec\": " +
                    num(an.durationSec) + ", \"onsetSec\": " + num(an.onsetSec) + ", \"noiseFloorDbfs\": " + num(an.noiseFloorDbfs) + "},\n  \"modes\": [\n";
    for (size_t i = 0; i < an.modes.size(); ++i) {
        const auto& m = an.modes[i];
        j += "    {\"frequencyHz\": " + num(m.frequencyHz) + ", \"levelDb\": " + num(m.levelDb) +
             ", \"amplitude\": " + num(m.amplitude) + ", \"peakSnrDb\": " + num(m.peakSnrDb) +
             ", \"decayValid\": " + (m.decayValid ? "true" : "false") + ", \"sigma\": " + num(m.sigma) + ", \"zeta\": " + num(m.zeta) +
             ", \"t60Sec\": " + num(m.t60Sec) + ", \"beating\": " + (m.beating ? "true" : "false") + ", \"stationary\": " + (m.stationary ? "true" : "false") +
             ", \"note\": \"" + jsonEscape(m.note) + "\"}" + (i + 1 < an.modes.size() ? ",\n" : "\n");
    }
    j += "  ],\n  \"warnings\": [";
    for (size_t i = 0; i < an.warnings.size(); ++i) j += (i ? ", \"" : "\"") + jsonEscape(an.warnings[i]) + "\"";
    j += "]\n}\n";
    return j;
}

// ----------------------------------------------------------------------------------------------- SVG

std::string baseName(const std::string& path) {
    const size_t k = path.find_last_of("/\\");
    return k == std::string::npos ? path : path.substr(k + 1);
}

const char* kindCode(const std::string& kind) {
    if (kind == "bend-thickness") return "bt";
    if (kind == "bend-width") return "bw";
    if (kind == "torsion") return "tor";
    if (kind == "axial") return "ax";
    if (kind == "plate") return "pl";
    return "m";
}

std::string spectrumSvg(const ImpactAnalysis& an, const Comparison* c, const std::string& title) {
    const double W = 1100, H = 440, left = 58, right = 16, top = 64, bottom = 74;
    const double pw = W - left - right, ph = H - top - bottom;
    const double fLo = std::max(an.spectrumStartHz, 20.0);
    const double fHi = an.spectrumStartHz + an.spectrumStepHz * static_cast<double>(an.spectrumDb.size());
    auto X = [&](double f) { return left + pw * (std::log(std::max(f, fLo)) - std::log(fLo)) / (std::log(fHi) - std::log(fLo)); };
    auto Y = [&](double db) { return top + ph * (-std::clamp(db, -100.0, 0.0)) / 100.0; };

    std::string s = fmt("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %.0f %.0f\" font-family=\"ui-monospace, SF Mono, monospace\" font-size=\"11\">\n", W, H);
    s += fmt("<rect width=\"%.0f\" height=\"%.0f\" fill=\"#070b11\"/>\n", W, H);
    s += fmt("<text x=\"%.0f\" y=\"20\" fill=\"#e7effa\" font-size=\"13\">%s</text>\n", left, title.c_str());
    for (int db = 0; db >= -100; db -= 20) {
        s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"#566a85\" stroke-opacity=\"0.35\"/>\n", left, Y(db), left + pw, Y(db));
        s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"#566a85\" text-anchor=\"end\">%d dB</text>\n", left - 6, Y(db) + 4, db);
    }
    for (double f : {100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0}) {
        if (f < fLo || f > fHi) continue;
        s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"#566a85\" stroke-opacity=\"0.35\"/>\n", X(f), top, X(f), top + ph);
        s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"#566a85\" text-anchor=\"middle\">%s</text>\n", X(f), top + ph + 15, f >= 1000.0 ? fmt("%.0fk", f / 1000.0).c_str() : fmt("%.0f", f).c_str());
    }
    // Model modes first (behind): dashed amber lines, labelled under the axis.
    if (c) {
        int row = 0;
        for (size_t j = 0; j < c->prediction.modes.size(); ++j) {
            const double f = c->prediction.modes[j].frequencyHz * c->scale;
            if (f < fLo || f > fHi) continue;
            const bool ex = c->prediction.modes[j].excited;
            s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"#f4b860\" stroke-width=\"1\" stroke-dasharray=\"%s\" stroke-opacity=\"%.2f\"/>\n",
                     X(f), top, X(f), top + ph + 22 + 11 * (row % 3), ex ? "5 3" : "1 4", ex ? 0.8 : 0.5);
            s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"#f4b860\" fill-opacity=\"%.2f\" text-anchor=\"middle\" font-size=\"10\">%s%d</text>\n", X(f),
                     top + ph + 32 + 11 * (row % 3), ex ? 1.0 : 0.6, kindCode(c->prediction.modes[j].kind), c->prediction.modes[j].order);
            ++row;
        }
    }
    s += "<polyline fill=\"none\" stroke=\"#8ea3bf\" stroke-width=\"1\" points=\"";
    for (size_t i = 0; i < an.spectrumDb.size(); ++i) {
        const double f = an.spectrumStartHz + an.spectrumStepHz * static_cast<double>(i);
        s += fmt("%.1f,%.1f ", X(f), Y(an.spectrumDb[i]));
    }
    s += "\"/>\n";
    // Measured peaks: thin cyan lines and staggered labels on top.
    int row = 0;
    for (const auto& m : an.modes) {
        if (m.frequencyHz < fLo || m.frequencyHz > fHi) continue;
        const char* colour = m.stationary ? "#566a85" : "#3df2ff";
        s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"%s\" stroke-width=\"1\" stroke-opacity=\"0.55\"/>\n", X(m.frequencyHz),
                 top - 6 - 11 * (row % 3), X(m.frequencyHz), top + ph, colour);
        s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"%s\" text-anchor=\"middle\" font-size=\"10\">%.1f</text>\n", X(m.frequencyHz), top - 9 - 11 * (row % 3), colour,
                 m.frequencyHz);
        ++row;
    }
    s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"#3df2ff\" text-anchor=\"start\">cyan: peaks found in the recording (Hz)</text>\n", left, 38.0);
    if (c) {
        s += fmt("<text x=\"%.1f\" y=\"%.1f\" fill=\"#f4b860\" text-anchor=\"start\">amber: model modes x %.4f   bt/bw = bending in thickness/width, tor = torsion, ax = axial, number = order; dotted = barely excited at the strike</text>\n",
                 left, H - 6, c->scale);
    }
    s += "</svg>\n";
    return s;
}

// ----------------------------------------------------------------------------------------------- commands

int usage(int code) {
    std::printf(
        "formant_measure: what a struck bar or plate really did, next to what the engine predicts for it\n\n"
        "  formant_measure analyze <recording.wav>                    frequencies and decay of every ringing mode\n"
        "  formant_measure compare <recording.wav> <specimen.json>    the same, matched with the FEM prediction\n"
        "  formant_measure predict <specimen.json>                    the FEM prediction alone\n"
        "  formant_measure synth   <specimen.json> <out.wav>          an ideal recording made from the prediction (to try the procedure)\n"
        "  formant_measure render-obj <mesh.obj> <out.wav>            solve a 3D OBJ mesh with Stage 2-4 physics and render WAV\n\n"
        "options\n"
        "  --json FILE       write the result as JSON            --svg FILE      write a picture of the spectrum with the peaks\n"
        "  --channel N       use one channel of the WAV (from 0)  --fmin HZ --fmax HZ   frequency range searched (default 60 Hz to 20 kHz)\n"
        "  --snr DB          how far a peak must stand above the noise (default 15)   --max-modes N   strongest peaks kept (default 40)\n"
        "  --strike U,V      where the object was hit, fractions of the length and the width (overrides the file)\n"
        "  --tol X           compare: relative difference that still counts as the same mode (default 0.06)\n"
        "  --scale X         compare: do not search for the whole-spectrum scale, use X\n"
        "  --modes N         predict/compare: number of model modes (default 24 for predict; for compare three per peak found)\n"
        "  --fmax-model HZ   compare: highest frequency of the model modes (default 25%% above the highest peak found)\n"
        "  --refine 1|2|3    model mesh refinement (default 2)   --no-sensitivity   --no-convergence   skip the error bars / mesh check\n"
        "  synth: --stiffness X (multiply E)  --noise-db DB (default -75)  --seconds S (default 7)  --sample-rate HZ  --bits 16|24|32  --seed N\n\n"
        "Recording and measuring: docs/validation/measurement-protocol.md\n");
    return code;
}

int cmdAnalyze(const Args& a) {
    if (a.positional.size() != 1) return usage(2);
    std::vector<double> x;
    double fs = 0.0;
    std::string err;
    if (!loadRecording(a.positional[0], a, x, fs, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    ImpactAnalysis an;
    if (!analyzeImpact(x, fs, analysisOptions(a), an, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    printRecordingSummary(an);
    printMeasuredTable(an);
    if (a.has("json")) writeText(a.str("json"), analysisJson(an, a.positional[0]));
    if (a.has("svg")) writeText(a.str("svg"), spectrumSvg(an, nullptr, baseName(a.positional[0])));
    return 0;
}

bool loadSpecimen(const std::string& path, const Args& a, SpecimenSpec& spec, std::string& err) {
    std::string text;
    if (!readText(path, text, err)) return false;
    if (!parseSpecimenJson(text, spec, err)) {
        err = path + ": " + err;
        return false;
    }
    return applyStrike(a, spec, err) && applySensor(a, spec, err);
}

PredictOptions predictOptions(const Args& a, int defaultModes, double defaultMaxHz) {
    PredictOptions o;
    o.maxModes = static_cast<int>(a.num("modes", defaultModes));
    o.maxFreqHz = a.num("fmax", defaultMaxHz);
    o.refine = static_cast<int>(a.num("refine", 2));
    o.sensitivity = !a.has("no-sensitivity");
    o.checkConvergence = !a.has("no-convergence");
    o.youngsScale = a.num("stiffness", 1.0);
    o.physicalDamping = a.has("physical-damping");
    return o;
}

int cmdPredict(const Args& a) {
    if (a.positional.size() != 1) return usage(2);
    SpecimenSpec spec;
    std::string err;
    if (!loadSpecimen(a.positional[0], a, spec, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    SpecimenPrediction pr;
    if (!predictSpecimen(spec, predictOptions(a, 24, 12000.0), pr, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    printPrediction(spec, pr);
    std::printf("\n  #   model Hz     mode                  response at strike   +-inputs   mesh diff   sigma 1/s\n");
    int i = 0;
    for (const auto& m : pr.modes) {
        ++i;
        std::printf("%3d  %9.3f   %-14s %2d   %9.1f dB %s   %6.2f%%   %+8.3f%%   %9.3f\n", i, m.frequencyHz, m.kind.c_str(), m.order, std::max(m.excitationDb, -99.9),
                    m.excited ? "  " : "--", m.inputUncertaintyPct, m.discretizationPct, m.sigma);
    }
    if (!pr.exponents.empty()) {
        std::printf("\nHow the lowest mode moves with each number (d ln f / d ln x):");
        for (const auto& e : pr.exponents) std::printf("   %s %+.2f", e.parameter.c_str(), e.firstMode);
        std::printf("\n");
    }
    if (a.has("json")) {
        std::string j = "{\n  \"specimen\": \"" + jsonEscape(spec.name) + "\",\n  \"densityKgM3\": " + num(pr.densityKgM3) + ",\n  \"modes\": [\n";
        for (size_t k = 0; k < pr.modes.size(); ++k) {
            const auto& m = pr.modes[k];
            j += "    {\"frequencyHz\": " + num(m.frequencyHz) + ", \"kind\": \"" + m.kind + "\", \"order\": " + std::to_string(m.order) +
                 ", \"responseDb\": " + num(m.excitationDb) + ", \"inputUncertaintyPercent\": " + num(m.inputUncertaintyPct) +
                 ", \"meshDifferencePercent\": " + num(m.discretizationPct) + ", \"sigma\": " + num(m.sigma) + "}" + (k + 1 < pr.modes.size() ? ",\n" : "\n");
        }
        j += "  ]\n}\n";
        writeText(a.str("json"), j);
    }
    return 0;
}

int cmdCompare(const Args& a) {
    if (a.positional.size() != 2) return usage(2);
    Comparison c;
    SpecimenSpec spec;
    std::vector<double> x;
    double fs = 0.0;
    std::string err;
    if (!loadRecording(a.positional[0], a, x, fs, err) || !loadSpecimen(a.positional[1], a, spec, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    ComparisonOptions co;
    co.analysis = analysisOptions(a);
    co.predict = predictOptions(a, 0, 0.0);
    co.modelModes = static_cast<int>(a.num("modes", 0));
    co.modelMaxHz = a.num("fmax-model", 0.0);
    co.match.tolerance = a.num("tol", co.match.tolerance);
    if (a.has("scale")) {
        co.match.fixScale = true;
        co.match.fixedScale = a.num("scale", 1.0);
    }
    if (!compareRecording(x, fs, spec, co, c, err)) {
        if (!c.analysis.modes.empty() || c.analysis.sampleRate > 0.0) printRecordingSummary(c.analysis);
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    printRecordingSummary(c.analysis);
    printPrediction(c.specimen, c.prediction);
    printMeasuredTable(c.analysis);
    printComparison(c);
    if (a.has("json")) writeText(a.str("json"), comparisonJson(c, a.positional[0]));
    if (a.has("svg")) writeText(a.str("svg"), spectrumSvg(c.analysis, &c, baseName(a.positional[0]) + "  vs  " + c.specimen.name));
    return 0;
}

int cmdSynth(const Args& a) {
    if (a.positional.size() != 2) return usage(2);
    SpecimenSpec spec;
    std::string err;
    if (!loadSpecimen(a.positional[0], a, spec, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    SpecimenPrediction pr;
    PredictOptions po = predictOptions(a, 40, 16000.0);
    po.sensitivity = false;
    po.checkConvergence = false;
    if (!predictSpecimen(spec, po, pr, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    SyntheticImpactOptions so;
    so.sampleRate = a.num("sample-rate", 48000.0);
    so.ringSeconds = a.num("seconds", 7.0);
    so.leadInSeconds = a.num("lead", 0.8);
    so.noiseRms = std::pow(10.0, a.num("noise-db", -75.0) / 20.0);
    so.clickAmplitude = 0.4;
    so.seed = static_cast<uint32_t>(a.num("seed", 1.0));
    const std::vector<SyntheticMode> modes = idealTapModes(pr, so.sampleRate);
    so.normalizePeakTo = 0.6;
    const std::vector<double> x = synthesizeImpact(modes, so);
    const int bits = static_cast<int>(a.num("bits", 16));
    if (!writeWavMono(a.positional[1], x, static_cast<int>(so.sampleRate), bits, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    std::printf("wrote %s: %zu modes of %s, %.1f s at %.0f Hz, noise %.0f dBFS%s\n", a.positional[1].c_str(), modes.size(), spec.name.c_str(),
                so.leadInSeconds + so.ringSeconds, so.sampleRate, a.num("noise-db", -75.0),
                a.has("stiffness") ? fmt(", E x %.3f (the object is stiffer or softer than the file says)", a.num("stiffness", 1.0)).c_str() : "");
    return 0;
}

bool parseVec3Arg(const std::string& s, Vec3& out) {
    return std::sscanf(s.c_str(), "%lf,%lf,%lf", &out.x, &out.y, &out.z) == 3;
}

MaterialId materialIdOrSteel(const std::string& name) {
    if (name == "aluminium" || name == "aluminum") return MaterialId::Aluminum6061;
    if (name == "bronze") return MaterialId::CastBronze;
    if (name == "spruce") return MaterialId::SitkaSpruce;
    if (name == "rosewood") return MaterialId::Rosewood;
    if (name == "glass" || name == "crystal") return MaterialId::OpticalCrystal;
    if (name == "titanium") return MaterialId::TitaniumGrade5;
    if (name == "gold") return MaterialId::PureGold24K;
    return MaterialId::SpringSteel;
}

int cmdRenderObj(const Args& a) {
    if (a.positional.size() != 2) return usage(2);
    const std::string objPath = a.positional[0];
    const std::string wavPath = a.positional[1];

    std::string objBytes;
    std::string err;
    if (!readText(objPath, objBytes, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }

    const double sizeM = a.num("size-m", 0.25);
    const int voxelRes = static_cast<int>(a.num("voxel-res", 14));
    MeshData mesh;
    if (!loadObjOrStlFromMemory(reinterpret_cast<const uint8_t*>(objBytes.data()), objBytes.size(), objPath,
                                sizeM, voxelRes, BoundaryCondition::FreeFree, mesh, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }

    Vec3 strikePos = mesh.bbox.center();
    if (a.has("strike") && !parseVec3Arg(a.str("strike"), strikePos)) {
        std::fprintf(stderr, "error: --strike for render-obj expects x,y,z\n");
        return 1;
    }
    Vec3 micOffset{0.0, 0.30, 0.0};
    if (a.has("mic") && !parseVec3Arg(a.str("mic"), micOffset)) {
        std::fprintf(stderr, "error: --mic expects x,y,z\n");
        return 1;
    }

    const Vec3 bboxSize = mesh.bbox.size();
    InstrumentSpec spec;
    spec.bodyType = BodyGeneratorType::RectangularPlate;
    spec.boundary = BoundaryCondition::FreeFree;
    spec.lengthM = std::max(bboxSize.x, 0.01);
    spec.widthM = std::max(bboxSize.z, 0.01);
    spec.thicknessM = std::max(std::min({bboxSize.x, bboxSize.y, bboxSize.z}), 0.002);
    spec.ribCount = 0;
    spec.ribs.clear();
    spec.cavity.enabled = false;
    spec.stringNetwork.enabled = false;
    spec.maxFemModes = static_cast<int>(a.num("modes", 32));
    spec.statisticalTailModes = 0;
    spec.minFreqHz = 20.0;
    spec.maxFreqHz = 18000.0;
    spec.usePhysicalDamping = true;
    spec.usePhysicalRadiation = true;
    spec.useExplicitMicPositions = true;
    spec.explicitMicLM = {micOffset.x, micOffset.y, micOffset.z};
    spec.explicitMicRM = {micOffset.x, micOffset.y, micOffset.z};
    spec.material = getMaterialPreset(materialIdOrSteel(a.str("material", "steel")));

    const ModalSnapshot snap = SparseFemSolver::solve(mesh, spec);
    if (snap.modes.empty()) {
        std::fprintf(stderr, "error: SparseFemSolver returned no modes for %s\n", objPath.c_str());
        return 1;
    }

    int strikeVert = 0;
    double bestDistSq = 1e30;
    for (int i = 0; i < static_cast<int>(mesh.vertices.size()); ++i) {
        const double d2 = (mesh.vertices[static_cast<size_t>(i)] - strikePos).normSq();
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            strikeVert = i;
        }
    }

    constexpr double kSampleRate = 48000.0;
    constexpr int kBlock = 128;
    const double seconds = std::clamp(a.num("seconds", 2.5), 0.2, 10.0);
    const int totalFrames = static_cast<int>(std::lround(seconds * kSampleRate));

    auto eng = std::make_unique<dsp::AudioEngine>();
    eng->prepare(kSampleRate);
    eng->loadModalSnapshot(mesh, snap, spec);

    SynthParams sp;
    sp.physicsMode = true;
    sp.excitation = ExcitationType::Hammer;
    sp.stringMix = 0.0f;
    sp.strikeAngle = 0.0f;
    sp.pitchTracked = false;
    sp.masterGain = 0.8f;
    eng->setSynthParams(sp);

    const dsp::PhysicalHammerSpec hammer{
        0.005, 0.003, 2.0e11, 0.30, 1.0, spec.material.youngsModulusPa, spec.material.poissonRatio};
    eng->setPhysicalHammerSpec(hammer);

    std::vector<double> mono(static_cast<size_t>(totalFrames), 0.0);
    std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);
    eng->strikeVertex(strikeVert, 0.8f, 60);

    double peak = 0.0;
    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        eng->processBlock(outL.data(), outR.data(), n);
        for (int i = 0; i < n; ++i) {
            const double m = 0.5 * (static_cast<double>(outL[i]) + static_cast<double>(outR[i]));
            mono[static_cast<size_t>(pos + i)] = m;
            peak = std::max(peak, std::abs(m));
        }
    }
    if (peak > 1e-12) {
        const double gain = 0.75 / peak;
        for (double& s : mono) s *= gain;
    }
    if (!writeWavMono(wavPath, mono, static_cast<int>(kSampleRate), 24, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }

    if (a.has("json")) {
        struct MicEntry {
            int id = 0;
            Vec3 pos{};
        };
        std::vector<MicEntry> mics;
        if (a.has("mics")) {
            std::string csv;
            if (!readText(a.str("mics"), csv, err)) {
                std::fprintf(stderr, "error: %s\n", err.c_str());
                return 1;
            }
            std::istringstream iss(csv);
            std::string line;
            while (std::getline(iss, line)) {
                if (line.empty() || line[0] == '#') continue;
                MicEntry me;
                if (std::sscanf(line.c_str(), "%d,%lf,%lf,%lf", &me.id, &me.pos.x, &me.pos.y, &me.pos.z) == 4) {
                    mics.push_back(me);
                }
            }
        }
        if (mics.empty()) {
            mics.push_back({0, mesh.bbox.center() + micOffset});
        }

        const RadiationPatchData patches = precomputeRadiationPatches(mesh);
        const Vec3 bMin = mesh.bbox.min;
        const Vec3 bMax = mesh.bbox.max;
        const Vec3 sv = mesh.vertices[static_cast<size_t>(strikeVert)];

        std::string j = "{\n";
        j += "  \"obj\": \"" + jsonEscape(objPath) + "\",\n";
        j += "  \"wav\": \"" + jsonEscape(wavPath) + "\",\n";
        j += "  \"vertices\": " + std::to_string(mesh.vertices.size()) +
             ", \"tets\": " + std::to_string(mesh.tets.size()) +
             ", \"dofCount\": " + std::to_string(snap.dofCount) + ",\n";
        j += "  \"bboxMinM\": [" + num(bMin.x) + ", " + num(bMin.y) + ", " + num(bMin.z) + "],\n";
        j += "  \"bboxMaxM\": [" + num(bMax.x) + ", " + num(bMax.y) + ", " + num(bMax.z) + "],\n";
        j += "  \"strikeVertex\": " + std::to_string(strikeVert) +
             ", \"strikeVertexPosM\": [" + num(sv.x) + ", " + num(sv.y) + ", " + num(sv.z) + "],\n";
        j += "  \"mics\": [";
        for (size_t mi = 0; mi < mics.size(); ++mi) {
            j += "{\"id\": " + std::to_string(mics[mi].id) + ", \"posM\": [" +
                 num(mics[mi].pos.x) + ", " + num(mics[mi].pos.y) + ", " + num(mics[mi].pos.z) + "]}" +
                 (mi + 1 < mics.size() ? ", " : "");
        }
        j += "],\n  \"modes\": [\n";
        for (size_t k = 0; k < snap.modes.size(); ++k) {
            const auto& md = snap.modes[k];
            const double strikePhi = (strikeVert < static_cast<int>(md.vertexNormalDisp.size()))
                ? static_cast<double>(md.vertexNormalDisp[static_cast<size_t>(strikeVert)]) * md.eigenvectorScale
                : 0.0;
            j += "    {\"frequencyHz\": " + num(md.frequencyHz) +
                 ", \"dampingRate\": " + num(md.dampingRate) +
                 ", \"strikePhi\": " + num(strikePhi) +
                 ", \"micTransfers\": [";
            for (size_t mi = 0; mi < mics.size(); ++mi) {
                const double tr = std::abs(computeUnbaffledModeTransfer(
                    mesh, patches, md.vertexDisp3D, md.omega, mics[mi].pos, 1.21, 343.0));
                j += num(tr) + (mi + 1 < mics.size() ? ", " : "");
            }
            j += (k + 1 < snap.modes.size() ? "]},\n" : "]}\n");
        }
        j += "  ]\n}\n";
        writeText(a.str("json"), j);
    }

    std::printf("rendered %s: %zu FEM modes, f1=%.2f Hz, strikeVert=%d (peak=%.4f before norm)\n",
                wavPath.c_str(), snap.modes.size(), snap.modes[0].frequencyHz, strikeVert, peak);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage(2);
    const std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "help") return usage(0);
    Args a;
    std::string err;
    if (!parseArgs(argc, argv, 2, a, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 2;
    }
    if (a.has("help")) return usage(0);
    if (cmd == "analyze") return cmdAnalyze(a);
    if (cmd == "compare") return cmdCompare(a);
    if (cmd == "predict") return cmdPredict(a);
    if (cmd == "synth") return cmdSynth(a);
    if (cmd == "render-obj") return cmdRenderObj(a);
    std::fprintf(stderr, "error: unknown command \"%s\"\n\n", cmd.c_str());
    return usage(2);
}
