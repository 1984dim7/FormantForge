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
    ArchedViolinBody   = 8, // Figure-8 carved arched violin/cello belly + f-holes + bass bar
    OutlineShell       = 9, // Workshop custom 2D polar-radius shell plate + holes + ribs
    LatheBody          = 10 // Workshop revolved profile shell/solid
};

enum class SupportMode : int {
    Rim    = 0,
    Free   = 1,
    Points = 2
};

struct HoleSpec {
    double u = 0.5;
    double v = 0.5;
    double radiusM = 0.04;
};

struct ClampPoint {
    double u = 0.5;
    double v = 0.5;
    double radiusM = 0.025;
};

struct SupportSpec {
    SupportMode mode = SupportMode::Rim;
    std::vector<ClampPoint> points;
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
    CustomMaterial       = 12,
    WesternRedCedar      = 13,
    FlamedMaple          = 14,
    MosoBamboo           = 15,
    CartridgeBrass       = 16,
    PureCopper           = 17,
    FinePorcelain        = 18,
    CarbonFiber          = 19,
    CastIron             = 20,
    OpticalAcrylic       = 21,
    PureBeryllium        = 22,
    PureTungsten         = 23,
    BulkMetallicGlass    = 24,
    PaulowniaKiri        = 25,
    LeadCrystalGlass     = 26,
    PureLead             = 27,
    Sanukite             = 28,
    MuonionalustaIron    = 29,
    SingleCrystalSilicon = 30,
    StretchedRawhide     = 31,
    MammothIvory         = 32,
    BismuthCrystal       = 33,
    AuxeticMetamaterial  = 34,
    SilicaAerogel        = 35,
    AcousticElastomer    = 36,
    PyrolyticGraphite    = 37,
    NitinolNiTi          = 38,
    UraniumGlass         = 39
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
    int stringMaterial = 0; // 0=Steel, 1=Nylon, 2=PhosphorBronze, 3=Gut, 4=Titanium
    double stringGaugeMm = 0.65;
    double stringTensionN = 75.0;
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
    // Physical damping constants (SI units; used when InstrumentSpec::usePhysicalDamping is true)
    double thermalExpansionPerK = 0.0;    // linear CTE alpha_T [1/K]
    double thermalConductivityWmK = 0.0;  // kappa [W/(m*K)]
    double specificHeatJKgK = 0.0;        // c_p [J/(kg*K)]
    double intrinsicLossFactor = 0.0;     // frequency-independent background loss eta_int [-]
    double ambientTempK = 293.15;         // T_0 [K] (20 C)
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

    // Shape Workshop parametric contours & structural features (W1/W4)
    std::vector<double> outlineRadii;   // 120 normalized radii r(theta) in [0.25, 1.0], empty = legacy
    bool outlineMirror = true;
    std::vector<double> latheRadii;     // 64 revolved profile distances
    double latheOpenAngleRad = 0.0;
    double wallThicknessM = 0.008;
    std::vector<HoleSpec> holes;        // up to 4 planar holes
    SupportSpec support;

    // Solver tuning
    int maxFemModes = 96;
    int statisticalTailModes = 48;
    double minFreqHz = 24.0;
    double maxFreqHz = 18000.0;
    int meshDensity = 16; // grid divisions or circumferential segments
    bool usePhysicalDamping = false; // true: Lifshitz-Roukes TED + intrinsic + radiation damping
    bool usePhysicalRadiation = false; // true: unbaffled Pade Kirchhoff-Helmholtz radiation transfer
    bool useExplicitMicPositions = false;
    std::array<double, 3> explicitMicLM{0.0, 0.30, 0.0}; // offset from mesh center [m]
    std::array<double, 3> explicitMicRM{0.0, 0.30, 0.0}; // offset from mesh center [m]
};

struct SynthParams {
    ExcitationType excitation = ExcitationType::Hammer;
    bool pitchTracked = true;

    float strikeU = 0.46f;
    float strikeV = 0.48f;
    float hammerHardness = 0.62f;
    float dampingScale = 0.85f;
    float brightness = 0.58f;

    float stringMix = 0.0f;
    float stringInharmonicity = 0.32f;
    float unisonDetune = 0.22f;

    float nonlinearity = 0.16f;
    float stereoWidth = 1.05f;
    // Mallet roll / bounce [Hz]: 0 = single strike, (0,3] = decaying rebounds, >3 = held tremolo roll.
    float rollRate = 0.0f;
    float masterGain = 0.82f;

    // 3D Acoustic Room & Radiation Space
    // (0=Anechoic, 1=Workshop, 2=RecitalStudio, 3=ConcertHall, 4=Cathedral, 5=RecordingBooth, 6=TiledRoom, 7=ConcreteWarehouse)
    int roomType = 2;
    float roomMix = 0.28f;
    float roomSize = 1.0f;
    float roomDecay = 0.45f;

    // 3 Playing Architectures: 0=Instrument, 1=SpatialPercussion, 2=ForgeSampler
    int playMode = 0;
    int samplerRoot = 60;
    float samplerAttack = 0.004f;
    float samplerRelease = 0.45f;
    bool samplerLoop = false;

    // Pillar 3: Physical Realism (Strike Angle, Azimuth Direction, Hand Grip Mute & Surface Micro-Texture)
    float strikeAngle = 12.0f;    // degrees: 0 = perpendicular normal, 85 = grazing scrape
    float strikeAzimuth = 0.0f;   // degrees: 0..360 directional tangent azimuth around strike point
    float surfaceTexture = 0.45f; // 0..1: contact micro-asperity friction & scrape transient
    float handDamping = 0.0f;     // 0..1: viscoelastic hand/contact grip mute

    // Pillar 2: Corpus-Style 3D Resonator FX parameters
    float fxMix = 0.65f;          // 0..1: Dry/Wet resonator blend
    float fxInputGain = 1.0f;     // 0..2: External input excitation drive
    float fxInputHpf = 60.0f;     // 20..2000 Hz: Input high-pass filter cutoff

    // Validation mode: bypass performance colorations (tilts, detuning, room, limiter, tail, scrape)
    bool physicsMode = false;
};

struct FactoryPreset {
    int id = 0;
    std::string slug;
    std::string name;
    InstrumentSpec spec;
    SynthParams synth;
};

} // namespace ff
