#pragma once

// A real bar or plate described in millimetres and grams (the numbers a person measures), turned into the engine's FEM
// model so that its predicted modes can be compared with a recording of the same object being struck.

#include "formant/analysis/SyntheticImpact.hpp"
#include "formant/schema/InstrumentSpec.hpp"

#include <string>
#include <vector>

namespace ff::analysis {

struct SpecimenSpec {
    std::string name = "specimen";
    std::string shape = "bar";     // "bar" (solid, length x width x thickness) or "plate" (thin shell, free edges)
    double lengthM = 0.0;
    double widthM = 0.0;
    double thicknessM = 0.0;
    double massKg = 0.0;           // 0 = not measured; then the density comes from the material
    MaterialParams material;       // E (along the length / grain), nu, density, E_T / E_L, grain angle, Rayleigh damping
    double strikeU = 0.5;          // where the object was hit: fraction of the length from one end
    double strikeV = 0.5;          //                          fraction of the width from one edge
    bool hasSensor = false;        // two-point FRF/accelerometer response if true
    double sensorU = 0.5;
    double sensorV = 0.5;
    // One-standard-deviation uncertainty of the measured numbers (calipers, kitchen scale), for the error bars.
    double uLengthM = 3.0e-4;
    double uWidthM = 2.0e-4;
    double uThicknessM = 3.0e-5;
    double uMassKg = 2.0e-4;
    double uDensityRel = 0.02;     // used instead of the mass when the mass is not known
    std::string notes;
};

// Reads the specimen file (see docs/validation). Lengths in mm, mass in g, moduli in GPa, as people measure them.
bool parseSpecimenJson(const std::string& text, SpecimenSpec& out, std::string& error);

// Density the model uses: mass / (length x width x thickness) when the mass is known, else the material's.
double specimenDensity(const SpecimenSpec& spec);

// A mode hit at the strike point is "excited" when its response is within this many dB of the best excited mode.
constexpr double kExcitationThresholdDb = -30.0;

struct PredictOptions {
    int maxModes = 24;             // modes kept, lowest first
    double maxFreqHz = 12000.0;
    int refine = 2;                // mesh refinement of the reported frequencies (1 = default mesh)
    bool checkConvergence = true;  // also solve with refine = 1 and report the difference
    bool sensitivity = true;       // propagate the uncertainty of the measured dimensions and mass
    double youngsScale = 1.0;      // multiplies E: a stand-in for an object that is stiffer or softer than assumed
    bool physicalDamping = false;  // use Lifshitz-Roukes TED + Norris-Photiadis plate + radiation damping
};

struct PredictedMode {
    double frequencyHz = 0.0;
    double excitationDb = 0.0;     // response to a force at the strike point, relative to the best excited mode
    double response = 0.0;         // unnormalized |phi(strike)| (or |phi(strike)*phi(sensor)|) for cross-strike comparisons
    bool excited = true;
    std::string kind;              // bar: "bend-thickness", "bend-width", "torsion", "axial", "mixed"; plate: "plate"
    int order = 0;                 // bending: number of antinodes along the length; torsion/axial: number of nodes
    double sigma = 0.0;            // decay rate (1/s) the engine would give this mode from the material's Rayleigh damping
    double inputUncertaintyPct = 0.0;   // 1 sigma, from the uncertainty of the measured dimensions and mass
    double discretizationPct = 0.0;     // difference between the default mesh and the refined one
};

struct SensitivityExponent {
    std::string parameter;         // "length", "width", "thickness", "density", "youngs modulus"
    double firstMode = 0.0;        // d ln f / d ln parameter for the lowest mode
};

struct SpecimenPrediction {
    double densityKgM3 = 0.0;
    double modelMassKg = 0.0;
    int elements = 0;
    int dofs = 0;
    double solveMs = 0.0;
    double strikeX = 0.0;          // strike point in the model, metres from the centre
    double strikeZ = 0.0;
    std::vector<PredictedMode> modes;                // ascending in frequency
    std::vector<SensitivityExponent> exponents;
    std::vector<std::string> notes;
};

bool predictSpecimen(const SpecimenSpec& spec, const PredictOptions& options, SpecimenPrediction& out, std::string& error);

// What an ideal tap on the model would sound like: every predicted mode below 45% of the sample rate with the decay rate
// the engine gives it and a level from its response at the strike point, tilted down above a few kHz like a hammer with a
// soft tip. The strongest mode has amplitude 0.3.
std::vector<SyntheticMode> idealTapModes(const SpecimenPrediction& prediction, double sampleRate);

} // namespace ff::analysis
