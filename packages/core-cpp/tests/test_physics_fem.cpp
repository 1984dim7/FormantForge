#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ObjStlLoader.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/JsonSpecIo.hpp"
#include "formant/schema/ParamRegistry.hpp"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>

using namespace ff;

static void testStiffnessScaling() {
    InstrumentSpec spec = getFactoryPresetByIndex(2).spec; // Rosewood Arch Marimba
    spec.statisticalTailModes = 0;
    spec.cavity.enabled = false;
    spec.maxFemModes = 16;

    MeshData mesh = buildParametricInstrumentMesh(spec);
    ModalSnapshot s1 = SparseFemSolver::solve(mesh, spec);
    assert(s1.femModeCount >= 6);

    // 4x Young's modulus -> frequencies must scale by exactly sqrt(4) = 2.0
    InstrumentSpec spec4x = spec;
    spec4x.material.youngsModulusPa *= 4.0;
    ModalSnapshot s2 = SparseFemSolver::solve(mesh, spec4x);
    assert(s2.femModeCount >= 6);

    double ratio = s2.modes[0].frequencyHz / s1.modes[0].frequencyHz;
    std::cout << "[Physics] Stiffness 4x frequency ratio: " << ratio << " (expected 2.0)\n";
    assert(std::abs(ratio - 2.0) < 1e-4);
}

static void testThinSoundboardAndRibs() {
    InstrumentSpec specNoRib = getFactoryPresetByIndex(0).spec;
    specNoRib.ribCount = 0;
    specNoRib.ribs.clear();
    specNoRib.statisticalTailModes = 0;
    specNoRib.maxFemModes = 24;

    MeshData meshNoRib = buildParametricInstrumentMesh(specNoRib);
    ModalSnapshot solNoRib = SparseFemSolver::solve(meshNoRib, specNoRib);
    assert(solNoRib.femModeCount >= 12);
    assert(solNoRib.solveTimeMs < 1500.0);

    InstrumentSpec specRib = specNoRib;
    specRib.ribCount = 6;
    specRib.ribStiffnessScale = 1.5;
    MeshData meshRib = buildParametricInstrumentMesh(specRib);
    ModalSnapshot solRib = SparseFemSolver::solve(meshRib, specRib);
    assert(solRib.femModeCount >= 12);

    std::cout << "[Physics] Soundboard f0 without ribs = " << solNoRib.modes[0].frequencyHz
              << " Hz, with 6 spruce ribs = " << solRib.modes[0].frequencyHz
              << " Hz (solve " << solRib.solveTimeMs << " ms)\n";
    // Adding ribs must stiffen the fundamental flexural frequency
    assert(solRib.modes[0].frequencyHz > solNoRib.modes[0].frequencyHz * 1.05);
}

static void testHelmholtzAndTail() {
    InstrumentSpec spec = getFactoryPresetByIndex(4).spec; // Braced Acoustic Harp with soundhole
    MeshData mesh = buildParametricInstrumentMesh(spec);
    ModalSnapshot sol = SparseFemSolver::solve(mesh, spec);

    assert(sol.hasCavityMode);
    assert(sol.helmholtzFreqHz > 40.0 && sol.helmholtzFreqHz < 600.0);
    assert(sol.tailModeCount >= 24);
    assert(sol.modes.size() >= 60);
    std::cout << "[Physics] Helmholtz mode = " << sol.helmholtzFreqHz
              << " Hz, total modes = " << sol.modes.size() << "\n";
}

static void testObjBellImport() {
    std::string objPath = std::string(FORMANT_SOURCE_DIR) + "/legacy_proto/samples/bronze_bell.obj";
    std::ifstream ifs(objPath, std::ios::binary);
    if (!ifs) {
        std::cout << "[Physics] Skipping OBJ import test (sample not found at " << objPath << ")\n";
        return;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    MeshData mesh;
    std::string err;
    bool ok = loadObjOrStlFromMemory(bytes.data(), bytes.size(), "bronze_bell.obj",
                                     0.42, 7, BoundaryCondition::BottomMount, mesh, err);
    assert(ok);
    assert(!mesh.tets.empty());

    InstrumentSpec spec = getFactoryPresetByIndex(1).spec;
    spec.bodyType = BodyGeneratorType::CustomMesh;
    ModalSnapshot sol = SparseFemSolver::solve(mesh, spec);
    assert(sol.femModeCount >= 8);
    std::cout << "[Physics] Imported bronze_bell.obj -> tets=" << mesh.tets.size()
              << ", femModes=" << sol.femModeCount
              << ", f0=" << sol.modes[0].frequencyHz << " Hz\n";
}

static void testExoticMaterialsWaveSpeed() {
    InstrumentSpec steelSpec = getFactoryPresetByIndex(5).spec; // Arch bar
    steelSpec.material = getMaterialPreset(MaterialId::SpringSteel);
    steelSpec.statisticalTailModes = 0;
    steelSpec.maxFemModes = 12;

    InstrumentSpec goldSpec = steelSpec;
    goldSpec.material = getMaterialPreset(MaterialId::PureGold24K);

    InstrumentSpec diamondSpec = steelSpec;
    diamondSpec.material = getMaterialPreset(MaterialId::SingleCrystalDiamond);

    MeshData mesh = buildParametricInstrumentMesh(steelSpec);
    ModalSnapshot sSteel = SparseFemSolver::solve(mesh, steelSpec);
    ModalSnapshot sGold = SparseFemSolver::solve(mesh, goldSpec);
    ModalSnapshot sDiamond = SparseFemSolver::solve(mesh, diamondSpec);

    assert(sSteel.femModeCount >= 4 && sGold.femModeCount >= 4 && sDiamond.femModeCount >= 4);
    double fSteel = sSteel.modes[0].frequencyHz;
    double fGold = sGold.modes[0].frequencyHz;
    double fDiamond = sDiamond.modes[0].frequencyHz;

    double cSteel = std::sqrt(steelSpec.material.youngsModulusPa / steelSpec.material.densityKgM3);
    double cGold = std::sqrt(goldSpec.material.youngsModulusPa / goldSpec.material.densityKgM3);
    double expectedRatio = cGold / cSteel; // ~0.396
    double actualRatio = fGold / fSteel;

    std::cout << "[Physics] Gold vs Steel f0 ratio = " << actualRatio
              << " (wave-speed theory ~ " << expectedRatio << "), Diamond f0 = " << fDiamond << " Hz\n";
    assert(std::abs(actualRatio - expectedRatio) < 0.08);
    assert(fDiamond > fSteel * 3.0);
}

static void testTubularBoreAndJsonIo() {
    FactoryPreset flute = getFactoryPresetByIndex(6); // Volcanic Obsidian Flute
    MeshData mesh = buildParametricInstrumentMesh(flute.spec);
    assert(!mesh.tets.empty() && !mesh.surfaceTriangles.empty());

    ModalSnapshot snap = SparseFemSolver::solve(mesh, flute.spec);
    assert(snap.femModeCount >= 12);

    std::string json = serializeInstrumentJson(flute);
    FactoryPreset roundTrip;
    std::string err;
    assert(parseInstrumentJson(json, roundTrip, err));
    assert(roundTrip.spec.bodyType == BodyGeneratorType::TubularBore);
    assert(roundTrip.spec.material.id == MaterialId::VolcanicObsidian);
    assert(roundTrip.synth.excitation == ExcitationType::AirJet);
    assert(std::abs(roundTrip.spec.material.densityKgM3 - 2400.0) < 1e-6);

    std::cout << "[Physics] Obsidian Flute TubularBore tets=" << mesh.tets.size()
              << ", wall f0=" << snap.modes[0].frequencyHz << " Hz, JSON round-trip OK.\n";
}

static void testContourTaperAndCavityAndMics() {
    // 1. Edge thickness taper lowers flexural fundamental
    InstrumentSpec uniformSpec = getFactoryPresetByIndex(0).spec;
    uniformSpec.statisticalTailModes = 0;
    uniformSpec.maxFemModes = 16;
    uniformSpec.edgeTaperRatio = 1.0;

    InstrumentSpec taperedSpec = uniformSpec;
    taperedSpec.edgeTaperRatio = 0.55;
    taperedSpec.waistCurve = 0.85;

    ModalSnapshot sUniform = SparseFemSolver::solve(buildParametricInstrumentMesh(uniformSpec), uniformSpec);
    ModalSnapshot sTapered = SparseFemSolver::solve(buildParametricInstrumentMesh(taperedSpec), taperedSpec);
    assert(sUniform.femModeCount >= 8 && sTapered.femModeCount >= 8);
    assert(sTapered.modes[0].frequencyHz < sUniform.modes[0].frequencyHz);

    // 2. Multi-mode acoustic cavity (Helmholtz + standing waves)
    InstrumentSpec cavShort = getFactoryPresetByIndex(4).spec;
    cavShort.statisticalTailModes = 0;
    cavShort.lengthM = 0.65;
    cavShort.widthM = 0.40;
    ModalSnapshot sCavShort = SparseFemSolver::solve(buildParametricInstrumentMesh(cavShort), cavShort);

    int cavCount = 0;
    double maxCavShort = 0.0;
    for (const auto& m : sCavShort.modes) {
        if (m.isCavityMode) {
            cavCount++;
            maxCavShort = std::max(maxCavShort, m.frequencyHz);
        }
    }
    assert(cavCount >= 2);

    InstrumentSpec cavLong = cavShort;
    cavLong.lengthM = 1.30;
    ModalSnapshot sCavLong = SparseFemSolver::solve(buildParametricInstrumentMesh(cavLong), cavLong);
    double minStandingLong = 1e9;
    for (const auto& m : sCavLong.modes) {
        if (m.isCavityMode && std::abs(m.frequencyHz - sCavLong.helmholtzFreqHz) > 1.0) {
            minStandingLong = std::min(minStandingLong, m.frequencyHz);
        }
    }
    assert(minStandingLong < maxCavShort);

    // 3. Stereo virtual microphone placement symmetry vs asymmetry
    InstrumentSpec monoMic = uniformSpec;
    monoMic.micAngleDeg = 0.0;
    ModalSnapshot sMono = SparseFemSolver::solve(buildParametricInstrumentMesh(monoMic), monoMic);
    for (const auto& m : sMono.modes) {
        assert(std::abs(m.leftGain - m.rightGain) < 1e-5f);
    }

    InstrumentSpec wideMic = uniformSpec;
    wideMic.micAngleDeg = 60.0;
    wideMic.micDistanceRatio = 0.55;
    ModalSnapshot sWide = SparseFemSolver::solve(buildParametricInstrumentMesh(wideMic), wideMic);
    double maxDiff = 0.0;
    for (const auto& m : sWide.modes) {
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(m.leftGain - m.rightGain)));
    }
    assert(maxDiff > 1e-4);

    std::cout << "[Physics] Taper/Cavity/Mic PAT checks passed (uniform=" << sUniform.modes[0].frequencyHz
              << " Hz, tapered=" << sTapered.modes[0].frequencyHz
              << " Hz, cavModes=" << cavCount << ", wideMicDiff=" << maxDiff << ").\n";
}

static void testGuitarAndViolinBodies() {
    FactoryPreset guitar = getFactoryPresetByIndex(7);
    assert(guitar.spec.bodyType == BodyGeneratorType::AcousticGuitarBody);
    MeshData gMesh = buildParametricInstrumentMesh(guitar.spec);
    assert(!gMesh.shellTriangles.empty() && !gMesh.ribSegments.empty() && !gMesh.visualStrings.empty());
    ModalSnapshot gSnap = SparseFemSolver::solve(gMesh, guitar.spec);
    assert(gSnap.femModeCount >= 16);
    assert(std::isfinite(gSnap.modes[0].frequencyHz) && gSnap.modes[0].frequencyHz > 40.0);
    assert(gSnap.hasCavityMode);

    InstrumentSpec violin = guitar.spec;
    violin.bodyType = BodyGeneratorType::ArchedViolinBody;
    violin.lengthM = 0.356;
    violin.widthM = 0.208;
    violin.archHeightM = 0.015;
    violin.ribCount = 2;
    violin.cavity.cavityVolumeM3 = 0.0019;
    violin.cavity.soundholeRadiusM = 0.018;
    violin.stringNetwork.numDisplayStrings = 4;
    violin.stringNetwork.bridgeU = 0.48;
    MeshData vMesh = buildParametricInstrumentMesh(violin);
    assert(!vMesh.shellTriangles.empty() && !vMesh.ribSegments.empty());
    ModalSnapshot vSnap = SparseFemSolver::solve(vMesh, violin);
    assert(vSnap.femModeCount >= 16);
    assert(std::isfinite(vSnap.modes[0].frequencyHz) && vSnap.modes[0].frequencyHz > 40.0);

    std::cout << "[Physics] Guitar & Violin bodies passed (guitar f0=" << gSnap.modes[0].frequencyHz
              << " Hz, violin f0=" << vSnap.modes[0].frequencyHz << " Hz).\n";
}

int main() {
    testStiffnessScaling();
    testThinSoundboardAndRibs();
    testHelmholtzAndTail();
    testObjBellImport();
    testExoticMaterialsWaveSpeed();
    testTubularBoreAndJsonIo();
    testContourTaperAndCavityAndMics();
    testGuitarAndViolinBodies();
    std::cout << "[PASS] All physics & FEM tests passed.\n";
    return 0;
}
