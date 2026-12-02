#include "formant/analysis/ModeMatching.hpp"

#include <algorithm>
#include <cmath>

namespace ff::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGapMeasured = 1.0;   // a peak with no predicted partner
constexpr double kGapExcited = 1.0;    // a predicted mode that should have rung and did not
constexpr double kGapWeak = 0.15;      // a predicted mode that the strike barely excites

struct Alignment {
    double cost = 0.0;
    std::vector<std::pair<int, int>> pairs;
};

Alignment align(const std::vector<double>& a, const std::vector<double>& b, double scale, const std::vector<bool>& excited,
                double tol, bool wantPairs) {
    const size_t n = a.size(), m = b.size();
    auto gapPred = [&](size_t j) { return excited[j] ? kGapExcited : kGapWeak; };
    std::vector<double> D((n + 1) * (m + 1), 0.0);
    auto at = [&](size_t i, size_t j) -> double& { return D[i * (m + 1) + j]; };
    for (size_t i = 1; i <= n; ++i) at(i, 0) = at(i - 1, 0) + kGapMeasured;
    for (size_t j = 1; j <= m; ++j) at(0, j) = at(0, j - 1) + gapPred(j - 1);
    for (size_t i = 1; i <= n; ++i) {
        for (size_t j = 1; j <= m; ++j) {
            double best = std::min(at(i - 1, j) + kGapMeasured, at(i, j - 1) + gapPred(j - 1));
            const double r = std::log(a[i - 1] / (scale * b[j - 1]));
            best = std::min(best, at(i - 1, j - 1) + (r / tol) * (r / tol));
            at(i, j) = best;
        }
    }
    Alignment out;
    out.cost = at(n, m);
    if (!wantPairs) return out;
    size_t i = n, j = m;
    while (i > 0 || j > 0) {
        if (i > 0 && j > 0) {
            const double r = std::log(a[i - 1] / (scale * b[j - 1]));
            if (std::abs(at(i, j) - (at(i - 1, j - 1) + (r / tol) * (r / tol))) < 1e-12 && std::abs(r) < 1.5 * tol) {
                out.pairs.emplace_back(static_cast<int>(i - 1), static_cast<int>(j - 1));
                --i;
                --j;
                continue;
            }
        }
        if (i > 0 && std::abs(at(i, j) - (at(i - 1, j) + kGapMeasured)) < 1e-12) {
            --i;
        } else if (j > 0) {
            --j;
        } else {
            --i;
        }
    }
    std::reverse(out.pairs.begin(), out.pairs.end());
    return out;
}

} // namespace

MatchResult matchModes(const std::vector<double>& measuredHz, const std::vector<double>& predictedHz,
                       const std::vector<bool>& predictedExcited, const MatchOptions& opt) {
    MatchResult res;
    std::vector<bool> excited = predictedExcited;
    excited.resize(predictedHz.size(), true);
    const double tol = std::max(opt.tolerance, 1e-3);

    if (measuredHz.empty() || predictedHz.empty()) {
        for (size_t i = 0; i < measuredHz.size(); ++i) res.unmatchedMeasured.push_back(static_cast<int>(i));
        for (size_t j = 0; j < predictedHz.size(); ++j) (excited[j] ? res.unmatchedPredictedExcited : res.unmatchedPredictedWeak).push_back(static_cast<int>(j));
        return res;
    }

    double scale = opt.fixScale ? opt.fixedScale : 1.0;
    if (!opt.fixScale) {
        const double lo = std::log(opt.scaleMin), hi = std::log(opt.scaleMax);
        double bestCost = 1e300, bestLn = 0.0;
        for (double l = lo; l <= hi + 1e-12; l += 0.001) {
            const double c = align(measuredHz, predictedHz, std::exp(l), excited, tol, false).cost + 10.0 * l * l;
            ++res.searchSteps;
            if (c < bestCost - 1e-12) {
                bestCost = c;
                bestLn = l;
            }
        }
        scale = std::exp(bestLn);
        // Refine: the least-squares scale of the pairs found, a few rounds.
        for (int round = 0; round < 4; ++round) {
            const Alignment al = align(measuredHz, predictedHz, scale, excited, tol, true);
            if (al.pairs.empty()) break;
            double sum = 0.0;
            for (const auto& p : al.pairs) sum += std::log(measuredHz[static_cast<size_t>(p.first)] / predictedHz[static_cast<size_t>(p.second)]);
            scale = std::exp(sum / static_cast<double>(al.pairs.size()));
        }
        scale = std::clamp(scale, opt.scaleMin, opt.scaleMax);
    }
    res.scale = scale;

    const Alignment fin = align(measuredHz, predictedHz, scale, excited, tol, true);
    std::vector<bool> usedM(measuredHz.size(), false), usedP(predictedHz.size(), false);
    double sumSq = 0.0;
    for (const auto& p : fin.pairs) {
        MatchPair mp;
        mp.measured = p.first;
        mp.predicted = p.second;
        mp.ratioAsIs = measuredHz[static_cast<size_t>(p.first)] / predictedHz[static_cast<size_t>(p.second)];
        mp.ratioAfterScale = mp.ratioAsIs / scale;
        res.pairs.push_back(mp);
        usedM[static_cast<size_t>(p.first)] = true;
        usedP[static_cast<size_t>(p.second)] = true;
        const double l = std::log(mp.ratioAfterScale);
        sumSq += l * l;
    }
    if (res.pairs.size() >= 2) res.spreadPct = 100.0 * std::sqrt(sumSq / static_cast<double>(res.pairs.size() - 1));
    for (size_t i = 0; i < measuredHz.size(); ++i) {
        if (!usedM[i]) res.unmatchedMeasured.push_back(static_cast<int>(i));
    }
    for (size_t j = 0; j < predictedHz.size(); ++j) {
        if (!usedP[j]) (excited[j] ? res.unmatchedPredictedExcited : res.unmatchedPredictedWeak).push_back(static_cast<int>(j));
    }
    return res;
}

double engineDecayRate(double alpha, double beta, double freqHz) {
    const double w = 2.0 * kPi * freqHz;
    return std::clamp(0.5 * (alpha + beta * w * w), 0.08, 0.25 * w);
}

DampingFit fitDampingLaws(const std::vector<double>& freqHz, const std::vector<double>& sigma) {
    DampingFit fit;
    const size_t n = std::min(freqHz.size(), sigma.size());
    std::vector<double> w, s;
    for (size_t i = 0; i < n; ++i) {
        if (freqHz[i] > 0.0 && sigma[i] > 0.0 && std::isfinite(sigma[i])) {
            w.push_back(2.0 * kPi * freqHz[i]);
            s.push_back(sigma[i]);
        }
    }
    fit.count = static_cast<int>(w.size());
    if (w.size() < 2) return fit;

    // sigma = c w  (constant loss factor)
    {
        double num = 0.0, den = 0.0;
        for (size_t i = 0; i < w.size(); ++i) {
            const double x = w[i] / s[i];
            num += x;
            den += x * x;
        }
        fit.lossFactor = 2.0 * num / den;
        double ss = 0.0;
        for (size_t i = 0; i < w.size(); ++i) {
            const double r = (0.5 * fit.lossFactor * w[i] - s[i]) / s[i];
            ss += r * r;
        }
        fit.lossRmsRel = std::sqrt(ss / static_cast<double>(w.size()));
    }
    // sigma = a + b w^2, both non-negative, least squares on the relative error
    {
        double s11 = 0.0, s12 = 0.0, s22 = 0.0, t1 = 0.0, t2 = 0.0;
        for (size_t i = 0; i < w.size(); ++i) {
            const double x1 = 1.0 / s[i], x2 = w[i] * w[i] / s[i];
            s11 += x1 * x1;
            s12 += x1 * x2;
            s22 += x2 * x2;
            t1 += x1;
            t2 += x2;
        }
        auto cost = [&](double a, double b) {
            double ss = 0.0;
            for (size_t i = 0; i < w.size(); ++i) {
                const double r = (a + b * w[i] * w[i] - s[i]) / s[i];
                ss += r * r;
            }
            return ss;
        };
        double a = 0.0, b = 0.0;
        const double det = s11 * s22 - s12 * s12;
        bool haveFull = false;
        if (std::abs(det) > 1e-30 * std::max(s11 * s22, 1e-300)) {
            a = (t1 * s22 - t2 * s12) / det;
            b = (s11 * t2 - s12 * t1) / det;
            haveFull = (a >= 0.0 && b >= 0.0);
        }
        if (!haveFull) {
            const double aOnly = std::max(t1 / s11, 0.0);
            const double bOnly = std::max(t2 / s22, 0.0);
            if (cost(aOnly, 0.0) <= cost(0.0, bOnly)) {
                a = aOnly;
                b = 0.0;
            } else {
                a = 0.0;
                b = bOnly;
            }
        }
        fit.rayleighA = a;
        fit.rayleighB = b;
        fit.rayleighRmsRel = std::sqrt(cost(a, b) / static_cast<double>(w.size()));
    }
    fit.ok = true;
    return fit;
}

} // namespace ff::analysis
