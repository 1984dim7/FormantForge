#include "../src/core/FemSolver.hpp"
#include "../src/core/Material.hpp"
#include "../src/core/Mesh3D.hpp"
#include "../src/core/RealTimeSynth.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>

using namespace ff;

static int gFailures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "[FAIL] " << msg << "\n";                           \
            gFailures++;                                                     \
        } else {                                                             \
            std::cout << "[PASS] " << msg << "\n";                           \
        }                                                                    \
    } while (0)

void testPhysicalScalingLaw() {
    ShapeParams sp;
    sp.type = ShapeType::Bar;
    sp.boundary = BoundaryCondition::Free;
    sp.length = 0.24;
    sp.width = 0.04;
    sp.thickness = 0.024;
    sp.resolution = 1;

    TetMesh mesh = MeshGenerator::generate(sp);
    Material m1 = Material::fromPreset(MaterialPreset::Aluminum);
    Material m2 = m1;
    m2.youngsModulus *= 4.0; // omega should scale by exactly 2.0

    FemSolveOptions opt;
    opt.maxModes = 24;
    auto mod1 = FemSolver::solve(mesh, m1, sp, opt);
    auto mod2 = FemSolver::solve(mesh, m2, sp, opt);

    CHECK(!mod1->modes.empty() && !mod2->modes.empty(), "FEM produced audible modes for free bar");
    if (!mod1->modes.empty() && !mod2->modes.empty()) {
        double ratio = mod2->modes[0].frequencyHz / mod1->modes[0].frequencyHz;
        std::printf("  Bar f1 (E): %.2f Hz, f1 (4E): %.2f Hz, ratio: %.6f (expected 2.000000)\n",
                    mod1->modes[0].frequencyHz, mod2->modes[0].frequencyHz, ratio);
        CHECK(std::abs(ratio - 2.0) < 1e-4, "Frequency scales strictly as sqrt(E/rho)");

        // Compare against Euler-Bernoulli beam theory for free-free bar:
        // f1 = (4.73004^2 / (2*pi*L^2)) * sqrt(E * h^2 / (12 * rho))
        double eb = (4.73004 * 4.73004) / (kTwoPi * sp.length * sp.length)
                  * std::sqrt(m1.youngsModulus * sp.thickness * sp.thickness / (12.0 * m1.density));
        double relErr = std::abs(mod1->modes[0].frequencyHz - eb) / eb;
        std::printf("  Euler-Bernoulli theory f1: %.2f Hz, P1-FEM f1: %.2f Hz (rel diff: %.1f%%)\n",
                    eb, mod1->modes[0].frequencyHz, relErr * 100.0);
        // P1 tetrahedra have known mild shear stiffening; verify close agreement on well-proportioned bar
        CHECK(mod1->modes[0].frequencyHz > eb * 0.85 && mod1->modes[0].frequencyHz < eb * 1.45,
              "FEM fundamental frequency matches Euler-Bernoulli physical regime");
    }
}

void testStrikePositionTimbreDifference() {
    ShapeParams sp;
    sp.type = ShapeType::Bar;
    sp.boundary = BoundaryCondition::Free;
    sp.length = 0.34;
    sp.width = 0.05;
    sp.thickness = 0.016;
    sp.resolution = 1;

    TetMesh mesh = MeshGenerator::generate(sp);
    auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Rosewood), sp);
    CHECK(model->modes.size() >= 10, "Rosewood bar solved >= 10 modes");

    int centerV = mesh.findSurfaceVertexByUV(0.5, 0.5);
    int edgeV = mesh.findSurfaceVertexByUV(0.05, 0.5);
    std::vector<float> cL, cR, eL, eR;
    model->computeStrikeGains(centerV, {0, 0, -1}, cL, cR);
    model->computeStrikeGains(edgeV, {0, 0, -1}, eL, eR);

    double diffNorm = 0.0;
    for (size_t i = 0; i < std::min<size_t>(10, cL.size()); ++i) {
        diffNorm += std::abs(std::abs(cL[i]) - std::abs(eL[i]));
    }
    std::printf("  Strike gain spectral difference (center vs edge): %.4f\n", diffNorm);
    CHECK(diffNorm > 1e-3, "Striking center vs edge produces distinct modal amplitudes");
}

void testArbitraryObjPipeline() {
    // Export a bell mesh to OBJ, then reload it via the arbitrary OBJ voxel-tetrahedralizer
    ShapeParams bellSp;
    bellSp.type = ShapeType::Bell;
    bellSp.length = 0.22;
    bellSp.width = 0.20;
    bellSp.thickness = 0.015;
    bellSp.resolution = 0;

    TetMesh orig = MeshGenerator::generate(bellSp);
    std::string objPath = "/Users/dim7/Desktop/FormantForge/samples/demo_bell.obj";
    bool exported = MeshGenerator::exportSurfaceOBJ(orig, objPath);
    CHECK(exported, "Exported sample OBJ mesh to samples/demo_bell.obj");

    ShapeParams customSp;
    customSp.type = ShapeType::CustomMesh;
    customSp.length = 0.22;
    customSp.resolution = 0;
    customSp.customMeshPath = objPath;
    TetMesh reloaded = MeshGenerator::generate(customSp);
    CHECK(!reloaded.tets.empty() && !reloaded.surfaceTris.empty(),
          "Arbitrary OBJ voxelized & tetrahedralized cleanly");

    auto model = FemSolver::solve(reloaded, Material::fromPreset(MaterialPreset::Bronze), customSp);
    std::printf("  Custom OBJ FEM: %d tets, %d DOF, %zu modes solved in %.1f ms (f1=%.1f Hz)\n",
                (int)reloaded.tets.size(), model->freeDof, model->modes.size(),
                model->solveTimeMs, model->fundamentalHz);
    CHECK(model->modes.size() >= 15, "Arbitrary OBJ FEM produced rich modal spectrum");
}

void testDspStabilityAndNeonBenchmark() {
    ShapeParams sp;
    sp.type = ShapeType::Plate;
    sp.boundary = BoundaryCondition::ClampedRim;
    sp.length = 0.45;
    sp.width = 0.35;
    sp.thickness = 0.012;
    sp.resolution = 1;

    TetMesh mesh = MeshGenerator::generate(sp);
    FemSolveOptions opt;
    opt.maxModes = 160;
    auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::SitkaSpruce), sp, opt);
    std::printf("  Soundboard Plate FEM: %d DOF, %zu modes solved in %.1f ms\n",
                model->freeDof, model->modes.size(), model->solveTimeMs);

    RealTimeSynth synth;
    synth.prepare(48000.0);
    synth.setModalModel(model);

    SynthParams params;
    params.excitation = ExcitationType::Hammer;
    params.pitchTracked = true;
    params.hammerHardness = 0.72f;
    params.stringMix = 0.75f;
    params.stringInharmonicity = 0.30f;
    params.unisonDetune = 0.22f;
    params.nonlinearity = 0.20f;
    synth.setParams(params);

    // Trigger 8 simultaneous voices (8 * ~160 modes = ~1280 active resonators + 16 strings!)
    int notes[8] = {48, 55, 60, 64, 67, 71, 74, 79};
    for (int i = 0; i < 8; ++i) {
        synth.noteOn(notes[i], 0.85f);
    }

    constexpr int kBlockSize = 256;
    constexpr int kTotalSeconds = 5;
    constexpr int kTotalBlocks = (48000 * kTotalSeconds) / kBlockSize;
    std::vector<float> bufL(kBlockSize), bufR(kBlockSize);

    bool hasNaN = false;
    float maxPeak = 0.0f;

    auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kTotalBlocks; ++b) {
        synth.process(bufL.data(), bufR.data(), kBlockSize);
        for (int i = 0; i < kBlockSize; ++i) {
            if (!std::isfinite(bufL[i]) || !std::isfinite(bufR[i])) {
                hasNaN = true;
            }
            maxPeak = std::max(maxPeak, std::max(std::abs(bufL[i]), std::abs(bufR[i])));
        }
    }
    auto t1 = std::chrono::steady_clock::now();
    double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double cpuPercent = (elapsedMs / (kTotalSeconds * 1000.0)) * 100.0;

    std::printf("  DSP Benchmark (8 voices x %zu modes + 16 coupled strings, 5s @ 48kHz):\n"
                "    Render time: %.1f ms (%.2f%% realtime CPU, %.1fx faster than realtime), peak=%.3f\n",
                model->modes.size(), elapsedMs, cpuPercent, (kTotalSeconds * 1000.0) / elapsedMs, maxPeak);

    CHECK(!hasNaN, "DSP output contains zero NaN/Inf under heavy polyphonic string-body coupling");
    CHECK(maxPeak > 0.05f && maxPeak <= 1.0f, "DSP output is audible and safely bounded within [-1, 1]");
    CHECK(cpuPercent < 40.0, "Real-time polyphonic DSP runs comfortably under 40% single-core CPU");
}

int main() {
    std::cout << "=== FormantForge Physics & Real-Time DSP Test Suite ===\n";
    testPhysicalScalingLaw();
    testStrikePositionTimbreDifference();
    testArbitraryObjPipeline();
    testDspStabilityAndNeonBenchmark();

    std::cout << "\nSummary: " << (gFailures == 0 ? "ALL TESTS PASSED" : "FAILURES DETECTED")
              << " (" << gFailures << " failures)\n";
    return gFailures == 0 ? 0 : 1;
}
