#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ff {

enum class BodyGeneratorType : int {
    GrandSoundboard  = 0, // Thin-shell piano/harp soundboard + rim + rib stiffeners
    RevolvedBell     = 1, // 3D solid revolved bronze bell / crystal bowl
    ArchMarimbaBar   = 2, // 3D solid bar with parabolic undercut arch
    RectangularPlate = 3, // Thin-shell plate (Chladni / steel resonant plate)
    HollowBox          = 4, // 3D hollow acoustic chamber / guitar-style body
    CustomMesh         = 5, // Imported .OBJ / .STL tetrahedralized mesh
    TubularBore        = 6, // 3D hollow wind tube (flute / clarinet / chime tube)
    AcousticGuitarBody = 7, // Figure-8 acoustic guitar soundboard + soundhole + X-bracing
    ArchedViolinBody   = 8  // Figure-8 carved arched violin/cello belly + f-holes + bass bar
};

enum class MaterialId : int {
    SitkaSpruce          = 0,
    CastBronze           = 1,
    Rosewood             = 2,
    OpticalCrystal       = 3,
    SpringSteel          = 4,
    Aluminum6061         = 5,
    PureGold24K          = 6,
    VolcanicObsidian     = 7,
    SingleCrystalDiamond = 8,
    GlacialIce           = 9,
    TitaniumGrade5       = 10,
    GrenadillaWood       = 11,
    CustomMaterial       = 12
};

enum class BoundaryCondition : int {
    ClampedRim   = 0,
    PinnedEdges  = 1,
    FreeFree     = 2,
    MarimbaNodes = 3,
    BottomMount  = 4
};

enum class ExcitationType : int {
    Hammer     = 0,
    Pluck      = 1,
    Bow        = 2,
    AirJet     = 3, // Flute edge jet + 1D open-open bore waveguide
    SingleReed = 4  // Clarinet/reed pressure valve + 1D closed-open bore waveguide
};

struct RibSpec {
    double uStart = 0.15;
    double vStart = 0.15;
    double uEnd   = 0.85;
    double vEnd   = 0.85;
    double width  = 0.014; // meters
    double height = 0.018; // meters
};

struct StringNetworkSpec {
    bool enabled = false;
    int numDisplayStrings = 18;
    double bridgeU = 0.55;
    double bridgeV = 0.45;
    double anchorU = 0.12;
    double anchorV = 0.12;
    double bridgeCouplingGain = 0.28;
};

struct CavitySpec {
    bool enabled = false;
    double cavityVolumeM3 = 0.018; // ~18 liters
    double soundholeRadiusM = 0.048;
    double neckLengthM = 0.012;
    double soundholeU = 0.42;
    double soundholeV = 0.52;
};

struct MaterialParams {
    MaterialId id = MaterialId::SitkaSpruce;
    std::string name = "Sitka Spruce";
    double youngsModulusPa = 1.35e10;  // E_L (longitudinal)
    double transverseRatio = 0.078;    // E_T / E_L (orthotropic wood anisotropy)
    double poissonRatio = 0.37;
    double densityKgM3 = 430.0;
    double rayleighAlpha = 1.6;
    double rayleighBeta = 1.8e-7;
    double grainAngleDeg = 18.0;
    std::array<float, 3> baseColorRgb{0.58f, 0.41f, 0.24f};
    float metallic = 0.08f;
    float roughness = 0.52f;
};

struct InstrumentSpec {
    std::string presetName = "Grand Spruce Soundboard";
    BodyGeneratorType bodyType = BodyGeneratorType::GrandSoundboard;
    BoundaryCondition boundary = BoundaryCondition::ClampedRim;

    // Parametric dimensions in meters
    double lengthM = 1.15;
    double widthM  = 0.88;
    double thicknessM = 0.0085;
    double archHeightM = 0.014;
    double undercutDepth = 0.45; // Marimba arch ratio or bell wall thickness ratio
    double waistCurve = 0.56;    // Grand/harp contour taper (0=rect .. 1=deep waist)
    double edgeTaperRatio = 1.0; // Shell edge thickness ratio (1.0=uniform .. 0.4=tapered)

    // Virtual stereo microphone placement (PAT radiation)
    double micDistanceRatio = 1.0; // Distance multiplier relative to body span (0.25..3.0)
    double micAngleDeg = 35.0;     // Half-angle from center axis (0=mono .. 90=wide)
    double micHeightRatio = 0.75;  // Vertical elevation ratio (-0.5..1.5)

    // Structural ribs (for thin-shell soundboards & plates)
    int ribCount = 5;
    double ribStiffnessScale = 1.0;
    double ribHeightM = 0.018;
    std::vector<RibSpec> ribs;

    // Orthotropic material
    MaterialParams material;

    // Acoustic cavity + soundhole
    CavitySpec cavity;

    // 1D String Network coupling
    StringNetworkSpec stringNetwork;

    // Solver tuning
    int maxFemModes = 96;
    int statisticalTailModes = 48;
    double minFreqHz = 24.0;
    double maxFreqHz = 18000.0;
    int meshDensity = 16; // grid divisions or circumferential segments
};

struct SynthParams {
    ExcitationType excitation = ExcitationType::Hammer;
    bool pitchTracked = true;

    float strikeU = 0.46f;
    float strikeV = 0.48f;
    float hammerHardness = 0.62f;
    float dampingScale = 0.85f;
    float brightness = 0.58f;

    float stringMix = 0.78f;
    float stringInharmonicity = 0.32f;
    float unisonDetune = 0.22f;

    float nonlinearity = 0.16f;
    float stereoWidth = 1.05f;
    // Mallet roll / bounce [Hz]: 0 = single strike, (0,3] = decaying rebounds, >3 = held tremolo roll.
    float rollRate = 0.0f;
    float masterGain = 0.82f;
};

struct FactoryPreset {
    int id = 0;
    std::string slug;
    std::string name;
    InstrumentSpec spec;
    SynthParams synth;
};

} // namespace ff
