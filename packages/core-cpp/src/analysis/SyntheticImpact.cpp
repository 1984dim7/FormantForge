#include "formant/analysis/SyntheticImpact.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace ff::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;

// mt19937 is specified bit for bit; the std distributions are not, so build the Gaussian by hand (Box-Muller). The
// same seed then gives the same recording on every platform.
struct Gaussian {
    std::mt19937 gen;
    bool have = false;
    double spare = 0.0;
    explicit Gaussian(uint32_t seed) : gen(seed) {}
    double uniform() { return (static_cast<double>(gen()) + 0.5) / 4294967296.0; }
    double next() {
        if (have) {
            have = false;
            return spare;
        }
        const double u1 = uniform(), u2 = uniform();
        const double r = std::sqrt(-2.0 * std::log(u1));
        spare = r * std::sin(2.0 * kPi * u2);
        have = true;
        return r * std::cos(2.0 * kPi * u2);
    }
};

} // namespace

std::vector<double> synthesizeImpact(const std::vector<SyntheticMode>& modes, const SyntheticImpactOptions& o) {
    const size_t lead = static_cast<size_t>(std::lround(o.leadInSeconds * o.sampleRate));
    const size_t ring = static_cast<size_t>(std::lround(o.ringSeconds * o.sampleRate));
    std::vector<double> x(lead + ring, 0.0);

    for (const auto& m : modes) {
        const double w = 2.0 * kPi * m.frequencyHz / o.sampleRate;
        const double decay = std::exp(-m.sigma / o.sampleRate);
        double env = m.amplitude;
        for (size_t i = lead; i < x.size(); ++i) {
            const double k = static_cast<double>(i - lead);
            x[i] += env * std::cos(w * k + m.phase);
            env *= decay;
        }
    }
    if (o.clickAmplitude != 0.0) {
        const size_t w = std::max<size_t>(2, static_cast<size_t>(std::lround(o.clickMs * 1e-3 * o.sampleRate)));
        for (size_t i = 0; i < w && lead + i < x.size(); ++i) {
            x[lead + i] += o.clickAmplitude * std::sin(kPi * static_cast<double>(i) / static_cast<double>(w));
        }
    }
    if (o.humHz > 0.0 && o.humAmplitude != 0.0) {
        for (size_t i = 0; i < x.size(); ++i) {
            const double t = static_cast<double>(i) / o.sampleRate;
            for (int h = 1; h <= 3; ++h) x[i] += o.humAmplitude / h * std::sin(2.0 * kPi * o.humHz * h * t + 0.3 * h);
        }
    }
    if (o.normalizePeakTo > 0.0) {
        double peak = 0.0;
        for (double v : x) peak = std::max(peak, std::abs(v));
        if (peak > 0.0) {
            const double g = o.normalizePeakTo / peak;
            for (double& v : x) v *= g;
        }
    }
    if (o.noiseRms > 0.0) {
        Gaussian g(o.seed);
        for (double& v : x) v += o.noiseRms * g.next();
    }
    return x;
}

} // namespace ff::analysis
