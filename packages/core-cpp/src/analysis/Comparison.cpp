#include "formant/analysis/Comparison.hpp"

#include <algorithm>

namespace ff::analysis {

bool compareRecording(const std::vector<double>& samples, double sampleRate, const SpecimenSpec& specimen,
                      const ComparisonOptions& options, Comparison& out, std::string& error) {
    out = Comparison{};
    out.specimen = specimen;
    if (!analyzeImpact(samples, sampleRate, options.analysis, out.analysis, error)) return false;

    double highest = 0.0;
    for (size_t i = 0; i < out.analysis.modes.size(); ++i) {
        if (out.analysis.modes[i].stationary) continue;
        out.measuredIndex.push_back(static_cast<int>(i));
        highest = std::max(highest, out.analysis.modes[i].frequencyHz);
    }
    if (out.measuredIndex.empty()) {
        error = "no ringing mode was found in the recording, so there is nothing to compare";
        return false;
    }

    PredictOptions po = options.predict;
    po.maxModes = options.modelModes > 0 ? options.modelModes : std::clamp(3 * static_cast<int>(out.measuredIndex.size()), 12, 60);
    po.maxFreqHz = options.modelMaxHz > 0.0 ? options.modelMaxHz : std::min(20000.0, std::max(2000.0, 1.25 * highest));
    if (!predictSpecimen(specimen, po, out.prediction, error)) return false;

    std::vector<double> measuredHz, predictedHz;
    std::vector<bool> excited;
    for (int idx : out.measuredIndex) measuredHz.push_back(out.analysis.modes[static_cast<size_t>(idx)].frequencyHz);
    for (const auto& m : out.prediction.modes) {
        predictedHz.push_back(m.frequencyHz);
        excited.push_back(m.excited);
    }
    out.match = matchModes(measuredHz, predictedHz, excited, options.match);
    out.scale = out.match.scale;
    out.impliedYoungsGPa = specimen.material.youngsModulusPa * 1e-9 * out.scale * out.scale;
    if (!out.match.pairs.empty()) {
        out.inputUncertaintyPct = out.prediction.modes[static_cast<size_t>(out.match.pairs.front().predicted)].inputUncertaintyPct;
    }

    for (const auto& p : out.match.pairs) {
        const MeasuredMode& m = out.analysis.modes[static_cast<size_t>(out.measuredIndex[static_cast<size_t>(p.measured)])];
        if (m.decayValid && !m.decayWeak) {
            out.dampingFreqHz.push_back(m.frequencyHz);
            out.dampingSigma.push_back(m.sigma);
        }
    }
    out.damping = fitDampingLaws(out.dampingFreqHz, out.dampingSigma);
    return true;
}

} // namespace ff::analysis
