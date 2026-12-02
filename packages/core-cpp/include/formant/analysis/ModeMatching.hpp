#pragma once

// Pairing the peaks found in a recording with the modes the FEM predicts, and fitting damping laws to the measured decays.

#include <utility>
#include <vector>

namespace ff::analysis {

struct MatchOptions {
    double tolerance = 0.06;       // relative frequency difference (after the scale) at which a pair costs as much as one gap
    double scaleMin = 0.80;
    double scaleMax = 1.25;
    bool fixScale = false;
    double fixedScale = 1.0;
};

struct MatchPair {
    int measured = -1;             // index into the measured list
    int predicted = -1;            // index into the predicted list
    double ratioAsIs = 1.0;        // f_measured / f_predicted
    double ratioAfterScale = 1.0;  // f_measured / (scale * f_predicted)
};

struct MatchResult {
    double scale = 1.0;            // f_measured ~ scale * f_predicted for the whole set: sqrt(stiffness / density) off by this
    double spreadPct = 0.0;        // standard deviation of the pairs around that scale, percent: what the scale cannot explain
    int searchSteps = 0;
    std::vector<MatchPair> pairs;  // ascending in frequency
    std::vector<int> unmatchedMeasured;
    std::vector<int> unmatchedPredictedExcited;   // predicted, should have been seen, were not
    std::vector<int> unmatchedPredictedWeak;      // predicted, but barely excited at the strike
};

// measuredHz and predictedHz ascending. predictedExcited[j] says whether the strike should have excited mode j.
// Pairs keep the order of frequency; a mode that is missing on either side is skipped at a fixed cost. The scale is
// searched over [scaleMin, scaleMax] for the alignment with the lowest total cost, then refined from the pairs.
MatchResult matchModes(const std::vector<double>& measuredHz, const std::vector<double>& predictedHz,
                       const std::vector<bool>& predictedExcited, const MatchOptions& options);

// Rayleigh decay rate as the engine gives it: sigma = (alpha + beta w^2) / 2, clamped to [0.08, 0.25 w].
double engineDecayRate(double alpha, double beta, double freqHz);

struct DampingFit {
    bool ok = false;
    int count = 0;
    // sigma = a + b w^2 (the engine's law: a = alpha / 2, b = beta / 2)
    double rayleighA = 0.0;
    double rayleighB = 0.0;
    double rayleighRmsRel = 0.0;
    // sigma = c w (constant loss factor eta = 2 c, as in most metals and woods)
    double lossFactor = 0.0;
    double lossRmsRel = 0.0;
};

// Least squares on the relative error of the decay rate, over the modes given (frequency in Hz, sigma in 1/s).
DampingFit fitDampingLaws(const std::vector<double>& freqHz, const std::vector<double>& sigma);

} // namespace ff::analysis
