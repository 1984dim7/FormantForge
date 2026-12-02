#pragma once

// One recording of a struck object against the FEM prediction for that object: the steps formant_measure compare runs,
// kept in the library so the tests run exactly the same code.

#include "formant/analysis/ModalAnalysis.hpp"
#include "formant/analysis/ModeMatching.hpp"
#include "formant/analysis/SpecimenModel.hpp"

#include <string>
#include <vector>

namespace ff::analysis {

struct ComparisonOptions {
    ImpactAnalysisOptions analysis;
    PredictOptions predict;
    MatchOptions match;
    int modelModes = 0;            // 0 = three model modes per peak found (between 12 and 60)
    double modelMaxHz = 0.0;       // 0 = 25% above the highest peak found (between 2 kHz and 20 kHz)
};

struct Comparison {
    ImpactAnalysis analysis;
    SpecimenSpec specimen;
    SpecimenPrediction prediction;
    MatchResult match;
    std::vector<int> measuredIndex;    // analysis.modes index of each entry of the list that was matched (hum excluded)
    double scale = 1.0;                // measured = scale x model, over the whole spectrum
    double impliedYoungsGPa = 0.0;     // E x scale^2: the modulus along the length that would make the model fit
    double inputUncertaintyPct = 0.0;  // 1 sigma frequency uncertainty from the measured dimensions and mass alone
    std::vector<double> dampingFreqHz; // modes with a clean decay that were matched
    std::vector<double> dampingSigma;
    DampingFit damping;
};

bool compareRecording(const std::vector<double>& samples, double sampleRate, const SpecimenSpec& specimen,
                      const ComparisonOptions& options, Comparison& out, std::string& error);

} // namespace ff::analysis
