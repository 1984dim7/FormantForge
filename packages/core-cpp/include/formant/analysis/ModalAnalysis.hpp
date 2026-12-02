#pragma once

// Modal parameters of a struck object from one recording: frequency, decay rate and relative level of every ringing
// mode. Offline code for the measurement tools (formant_measure); the audio engine never includes it.
//
// Model of the recording after the strike:  x(t) = sum_k A_k exp(-sigma_k t) cos(2 pi f_k t + phi_k) + noise.
// Frequencies come from a Blackman-Harris spectrum of the ringing part (peak interpolation, then refined from the phase
// of a sliding single-frequency transform). Decay rates come from the envelope of the same transform: the energy of each
// mode is fitted with  P exp(-2 sigma t) + N  (N is a constant noise power), so a mode that sinks into the noise does not
// bend the estimate.

#include <string>
#include <vector>

namespace ff::analysis {

struct ImpactAnalysisOptions {
    double minFreqHz = 60.0;
    double maxFreqHz = 0.0;        // 0 = the lower of 0.45 x sample rate and 20 kHz
    double skipMs = 10.0;          // ignored after the strike (contact noise, hammer still touching)
    double maxSeconds = 12.0;      // longest stretch analysed
    double peakSnrDb = 15.0;       // a spectral peak must stand this far above the local noise floor
    int maxModes = 40;             // strongest peaks kept
    bool fitDamping = true;
};

struct MeasuredMode {
    double frequencyHz = 0.0;
    double amplitude = 0.0;        // sinusoid amplitude at the start of the analysis, full scale = 1
    double levelDb = 0.0;          // relative to the strongest mode
    double peakSnrDb = 0.0;        // spectral peak over the local noise floor

    // Decay: amplitude ~ exp(-sigma t).
    bool decayValid = false;
    double sigma = 0.0;            // 1/s
    double zeta = 0.0;             // sigma / omega, damping ratio
    double t60Sec = 0.0;           // time for 60 dB of amplitude: ln(1000) / sigma
    double decayDropDb = 0.0;      // how far the mode fell over the frames that were fitted
    double fitRmsLog = 0.0;        // rms residual of ln(energy) over the frames well above the noise
    double windowSec = 0.0;        // length of the sliding window used for this mode
    int framesUsed = 0;

    bool beating = false;          // the energy does not fall as one clean exponential (two close modes, or noise)
    bool stationary = false;       // already present before the strike: hum, ventilation, not the object
    bool decayWeak = false;        // fell by less than 3 dB in the record: sigma is poorly determined
    std::string note;
};

struct ImpactAnalysis {
    double sampleRate = 0.0;
    double durationSec = 0.0;
    double onsetSec = 0.0;
    double analysisStartSec = 0.0;
    double analysisEndSec = 0.0;
    double peakFullScale = 0.0;    // largest |sample|
    double clippedFraction = 0.0;
    double noiseFloorDbfs = 0.0;   // rms of the lead-in before the strike; -300 if there is no usable lead-in
    double binHz = 0.0;            // frequency spacing of the spectrum
    std::vector<MeasuredMode> modes;   // ascending in frequency
    std::vector<std::string> warnings;

    // Magnitude spectrum of the ringing part for plotting: dB relative to the strongest peak, max-held to at most a few
    // thousand points from spectrumStartHz in steps of spectrumStepHz.
    double spectrumStartHz = 0.0;
    double spectrumStepHz = 0.0;
    std::vector<float> spectrumDb;
};

// x: mono samples (full scale = 1). Returns false with a message when there is nothing to analyse.
bool analyzeImpact(const std::vector<double>& x, double sampleRate, const ImpactAnalysisOptions& options,
                   ImpactAnalysis& out, std::string& error);

// Pieces exposed for the tests.

// Fits E(t) = P exp(-2 sigma (t - t[0])) + N to the energies of equally spaced frames (least squares on the relative
// residual, Levenberg-Marquardt). Returns false if there are fewer than 5 frames.
struct DecayFit {
    double sigma = 0.0;
    double power0 = 0.0;           // P, energy at t[0]
    double noisePower = 0.0;       // N
    double rmsLog = 0.0;           // rms of ln(E / model) over frames at least 10 dB above N
    double dropDb = 0.0;           // amplitude drop of the signal part from the first to the last frame
    int framesAboveNoise = 0;
};
bool fitEnergyDecay(const std::vector<double>& t, const std::vector<double>& energy, DecayFit& out);

} // namespace ff::analysis
