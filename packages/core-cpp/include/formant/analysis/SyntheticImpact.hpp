#pragma once

// Recordings made up from known modes: the ground truth for testing the analysis, and the "ideal tap" that
// formant_measure synth writes so the whole procedure can be tried before anything is measured.

#include <cstdint>
#include <vector>

namespace ff::analysis {

struct SyntheticMode {
    double frequencyHz = 0.0;
    double sigma = 1.0;        // amplitude decay rate, 1/s
    double amplitude = 0.1;    // full scale = 1
    double phase = 0.0;        // radians
};

struct SyntheticImpactOptions {
    double sampleRate = 48000.0;
    double leadInSeconds = 0.6;     // silence (and noise) before the strike
    double ringSeconds = 6.0;       // after the strike
    double noiseRms = 0.0;          // white Gaussian noise, full scale = 1
    double clickAmplitude = 0.0;    // short broadband contact transient at the strike
    double clickMs = 0.4;
    double humHz = 0.0;             // mains hum: this frequency and its 2nd and 3rd harmonics, present throughout
    double humAmplitude = 0.0;
    double normalizePeakTo = 0.0;   // > 0: scale the signal (not the noise) so that its largest sample is this
    uint32_t seed = 1;
};

std::vector<double> synthesizeImpact(const std::vector<SyntheticMode>& modes, const SyntheticImpactOptions& options);

} // namespace ff::analysis
