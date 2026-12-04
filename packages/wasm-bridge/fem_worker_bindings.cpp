#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ObjStlLoader.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/JsonSpecIo.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

using namespace ff;
using namespace emscripten;

namespace {

InstrumentSpec parseSpecFromJson(const std::string& json) {
    return parseFlatSpecJson(json, getFactoryPresetByIndex(0).spec);
}

val packageSolutionToJs(const MeshData& mesh,
                        const ModalSnapshot& snap,
                        const InstrumentSpec& spec) {
    auto bankPtr = std::make_unique<dsp::ModalBankData>();
    dsp::ModalBankData& bank = *bankPtr;
    dsp::packModalBankData(mesh, snap, spec, bank);

    const int nv = static_cast<int>(mesh.vertices.size());
    const int nt = static_cast<int>(mesh.surfaceTriangles.size());

    // 1. Render geometry buffers
    val positions = val::global("Float32Array").new_(nv * 3);
    val normals = val::global("Float32Array").new_(nv * 3);
    val uvs = val::global("Float32Array").new_(nv * 2);
    for (int i = 0; i < nv; ++i) {
        positions.set(i * 3 + 0, static_cast<float>(mesh.vertices[static_cast<size_t>(i)].x));
        positions.set(i * 3 + 1, static_cast<float>(mesh.vertices[static_cast<size_t>(i)].y));
        positions.set(i * 3 + 2, static_cast<float>(mesh.vertices[static_cast<size_t>(i)].z));
        normals.set(i * 3 + 0, static_cast<float>(mesh.normals[static_cast<size_t>(i)].x));
        normals.set(i * 3 + 1, static_cast<float>(mesh.normals[static_cast<size_t>(i)].y));
        normals.set(i * 3 + 2, static_cast<float>(mesh.normals[static_cast<size_t>(i)].z));
        uvs.set(i * 2 + 0, mesh.uvCoords[static_cast<size_t>(i)][0]);
        uvs.set(i * 2 + 1, mesh.uvCoords[static_cast<size_t>(i)][1]);
    }

    val triIndices = val::global("Uint32Array").new_(nt * 3);
    for (int i = 0; i < nt; ++i) {
        triIndices.set(i * 3 + 0, static_cast<uint32_t>(mesh.surfaceTriangles[static_cast<size_t>(i)].v[0]));
        triIndices.set(i * 3 + 1, static_cast<uint32_t>(mesh.surfaceTriangles[static_cast<size_t>(i)].v[1]));
        triIndices.set(i * 3 + 2, static_cast<uint32_t>(mesh.surfaceTriangles[static_cast<size_t>(i)].v[2]));
    }

    // Visual ribs (p0, p1)
    const int nRibs = static_cast<int>(mesh.ribSegments.size());
    val ribSegments = val::global("Float32Array").new_(nRibs * 6);
    for (int i = 0; i < nRibs; ++i) {
        const auto& r = mesh.ribSegments[static_cast<size_t>(i)];
        const Vec3& a = mesh.vertices[static_cast<size_t>(r.v0)];
        const Vec3& b = mesh.vertices[static_cast<size_t>(r.v1)];
        ribSegments.set(i * 6 + 0, static_cast<float>(a.x));
        ribSegments.set(i * 6 + 1, static_cast<float>(a.y));
        ribSegments.set(i * 6 + 2, static_cast<float>(a.z));
        ribSegments.set(i * 6 + 3, static_cast<float>(b.x));
        ribSegments.set(i * 6 + 4, static_cast<float>(b.y));
        ribSegments.set(i * 6 + 5, static_cast<float>(b.z));
    }

    // Visual strings (p0, p1)
    const int nStrings = static_cast<int>(mesh.visualStrings.size());
    val stringSegments = val::global("Float32Array").new_(nStrings * 6);
    for (int i = 0; i < nStrings; ++i) {
        const auto& s = mesh.visualStrings[static_cast<size_t>(i)];
        stringSegments.set(i * 6 + 0, static_cast<float>(s.p0.x));
        stringSegments.set(i * 6 + 1, static_cast<float>(s.p0.y));
        stringSegments.set(i * 6 + 2, static_cast<float>(s.p0.z));
        stringSegments.set(i * 6 + 3, static_cast<float>(s.p1.x));
        stringSegments.set(i * 6 + 4, static_cast<float>(s.p1.y));
        stringSegments.set(i * 6 + 5, static_cast<float>(s.p1.z));
    }

    // Top 16 FEM mode normal displacements per vertex for real-time WebGL modal visualization
    const int visModes = std::min(16, static_cast<int>(snap.modes.size()));
    val modeShapes = val::global("Float32Array").new_(visModes * nv);
    for (int m = 0; m < visModes; ++m) {
        const auto& disp = snap.modes[static_cast<size_t>(m)].vertexNormalDisp;
        for (int v = 0; v < nv; ++v) {
            float d = (v < static_cast<int>(disp.size())) ? disp[static_cast<size_t>(v)] : 0.0f;
            modeShapes.set(m * nv + v, d);
        }
    }

    // 2. Flat DSP upload payloads matching dsp_worklet_abi.cpp
    const int nm = bank.numModes;
    const int ns = bank.numSpatialSlots;
    const int f32Len = 5 + nm * 7 + ns * nm * 3;
    val dspF32 = val::global("Float32Array").new_(f32Len);
    int off = 0;
    dspF32.set(off++, bank.globalMaxGain);
    dspF32.set(off++, bank.physGlobalMaxGain);
    dspF32.set(off++, bank.surfaceRoughness);
    dspF32.set(off++, bank.surfaceHardness);
    dspF32.set(off++, static_cast<float>(bank.isAxisymmetric));
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.freqHz[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.dampingRate[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.leftGain[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.rightGain[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.bridgeGain[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, bank.eigenvectorScale[static_cast<size_t>(i)]);
    for (int i = 0; i < nm; ++i) dspF32.set(off++, static_cast<float>(bank.modeFlags[static_cast<size_t>(i)]));
    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            dspF32.set(off++, bank.spatialGains[static_cast<size_t>(s) * dsp::kMaxModes + static_cast<size_t>(m)]);
        }
    }
    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            dspF32.set(off++, bank.spatialGainsT1[static_cast<size_t>(s) * dsp::kMaxModes + static_cast<size_t>(m)]);
        }
    }
    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            dspF32.set(off++, bank.spatialGainsT2[static_cast<size_t>(s) * dsp::kMaxModes + static_cast<size_t>(m)]);
        }
    }

    const int u16Len = bank.numVertices + dsp::kUvGridSize * dsp::kUvGridSize;
    val dspU16 = val::global("Uint16Array").new_(u16Len);
    int uOff = 0;
    for (int v = 0; v < bank.numVertices; ++v) dspU16.set(uOff++, bank.vertexToSlot[static_cast<size_t>(v)]);
    for (int g = 0; g < dsp::kUvGridSize * dsp::kUvGridSize; ++g) {
        dspU16.set(uOff++, bank.uvGridToSlot[static_cast<size_t>(g)]);
    }

    // 3. Mode frequency list for UI spectrum overlay
    val modeFreqs = val::global("Float32Array").new_(nm);
    for (int i = 0; i < nm; ++i) modeFreqs.set(i, bank.freqHz[static_cast<size_t>(i)]);

    val res = val::object();
    res.set("positions", positions);
    res.set("normals", normals);
    res.set("uvs", uvs);
    res.set("triIndices", triIndices);
    res.set("ribSegments", ribSegments);
    res.set("stringSegments", stringSegments);
    res.set("modeShapes", modeShapes);
    res.set("visModeCount", visModes);
    res.set("vertexCount", nv);
    res.set("dspF32", dspF32);
    res.set("dspU16", dspU16);
    res.set("numModes", nm);
    res.set("numVertices", bank.numVertices);
    res.set("numSpatialSlots", ns);
    res.set("bridgeSlot", bank.bridgeSlot);
    res.set("meanFreqHz", bank.meanFreqHz);
    res.set("solveTimeMs", snap.solveTimeMs);
    res.set("dofCount", snap.dofCount);
    res.set("femModeCount", snap.femModeCount);
    res.set("tailModeCount", snap.tailModeCount);
    res.set("helmholtzFreqHz", snap.helmholtzFreqHz);
    res.set("modeFreqs", modeFreqs);
    res.set("materialColor", val::array(std::vector<float>{
        spec.material.baseColorRgb[0], spec.material.baseColorRgb[1], spec.material.baseColorRgb[2]
    }));
    res.set("materialMetallic", spec.material.metallic);
    res.set("materialRoughness", spec.material.roughness);
    res.set("materialId", static_cast<int>(spec.material.id));
    res.set("bodyType", static_cast<int>(spec.bodyType));
    res.set("boundary", static_cast<int>(spec.boundary));
    res.set("presetName", spec.presetName);
    res.set("stringMaterial", spec.stringNetwork.stringMaterial);
    res.set("stringGaugeMm", spec.stringNetwork.stringGaugeMm);
    return res;
}

} // namespace

val solveParametricSpec(const std::string& specJson) {
    InstrumentSpec spec = parseSpecFromJson(specJson);
    MeshData mesh = buildParametricInstrumentMesh(spec);
    ModalSnapshot snap = SparseFemSolver::solve(mesh, spec);
    return packageSolutionToJs(mesh, snap, spec);
}

val solveCustomMeshBuffer(const val& uint8Array, const std::string& filename, const std::string& specJson) {
    InstrumentSpec spec = parseSpecFromJson(specJson);
    spec.bodyType = BodyGeneratorType::CustomMesh;

    const unsigned len = uint8Array["length"].as<unsigned>();
    std::vector<uint8_t> bytes(len);
    val memoryView = val(typed_memory_view(len, bytes.data()));
    memoryView.call<void>("set", uint8Array);

    MeshData mesh;
    std::string err;
    if (!loadObjOrStlFromMemory(bytes.data(), bytes.size(), filename,
                                spec.lengthM, 7, spec.boundary, mesh, err)) {
        val out = val::object();
        out.set("error", err);
        return out;
    }

    ModalSnapshot snap = SparseFemSolver::solve(mesh, spec);
    return packageSolutionToJs(mesh, snap, spec);
}

std::string getFactoryPresetsJson() {
    auto presets = getFactoryPresets();
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < presets.size(); ++i) {
        const auto& p = presets[i];
        if (i > 0) oss << ",";
        oss << "{"
            << "\"id\":" << p.id << ","
            << "\"slug\":\"" << p.slug << "\","
            << "\"name\":\"" << p.name << "\","
            << "\"spec\":{"
            << "\"presetId\":" << p.id << ","
            << "\"bodyType\":" << static_cast<int>(p.spec.bodyType) << ","
            << "\"boundary\":" << static_cast<int>(p.spec.boundary) << ","
            << "\"lengthM\":" << p.spec.lengthM << ","
            << "\"widthM\":" << p.spec.widthM << ","
            << "\"thicknessM\":" << p.spec.thicknessM << ","
            << "\"archHeightM\":" << p.spec.archHeightM << ","
            << "\"undercutDepth\":" << p.spec.undercutDepth << ","
            << "\"waistCurve\":" << p.spec.waistCurve << ","
            << "\"edgeTaperRatio\":" << p.spec.edgeTaperRatio << ","
            << "\"micDistanceRatio\":" << p.spec.micDistanceRatio << ","
            << "\"micAngleDeg\":" << p.spec.micAngleDeg << ","
            << "\"micHeightRatio\":" << p.spec.micHeightRatio << ","
            << "\"ribCount\":" << p.spec.ribCount << ","
            << "\"ribStiffnessScale\":" << p.spec.ribStiffnessScale << ","
            << "\"ribHeightM\":" << p.spec.ribHeightM << ","
            << "\"materialId\":" << static_cast<int>(p.spec.material.id) << ","
            << "\"youngsModulusGPa\":" << (p.spec.material.youngsModulusPa / 1e9) << ","
            << "\"anisotropyRatio\":" << p.spec.material.transverseRatio << ","
            << "\"poissonRatio\":" << p.spec.material.poissonRatio << ","
            << "\"densityKgM3\":" << p.spec.material.densityKgM3 << ","
            << "\"rayleighAlpha\":" << p.spec.material.rayleighAlpha << ","
            << "\"grainAngleDeg\":" << p.spec.material.grainAngleDeg << ","
            << "\"cavityEnabled\":" << (p.spec.cavity.enabled ? "true" : "false") << ","
            << "\"soundholeRadiusM\":" << p.spec.cavity.soundholeRadiusM << ","
            << "\"stringsEnabled\":" << (p.spec.stringNetwork.enabled ? "true" : "false") << ","
            << "\"stringCount\":" << p.spec.stringNetwork.numDisplayStrings << ","
            << "\"stringMaterial\":" << p.spec.stringNetwork.stringMaterial << ","
            << "\"stringGaugeMm\":" << p.spec.stringNetwork.stringGaugeMm << ","
            << "\"stringTensionN\":" << p.spec.stringNetwork.stringTensionN << ","
            << "\"bridgeU\":" << p.spec.stringNetwork.bridgeU << ","
            << "\"bridgeV\":" << p.spec.stringNetwork.bridgeV
            << "},"
            << "\"synth\":{"
            << "\"excitation\":" << static_cast<int>(p.synth.excitation) << ","
            << "\"pitchTracked\":" << (p.synth.pitchTracked ? "true" : "false") << ","
            << "\"strikeU\":" << p.synth.strikeU << ","
            << "\"strikeV\":" << p.synth.strikeV << ","
            << "\"hammerHardness\":" << p.synth.hammerHardness << ","
            << "\"dampingScale\":" << p.synth.dampingScale << ","
            << "\"brightness\":" << p.synth.brightness << ","
            << "\"stringMix\":" << p.synth.stringMix << ","
            << "\"inharmonicity\":" << p.synth.stringInharmonicity << ","
            << "\"unisonDetune\":" << p.synth.unisonDetune << ","
            << "\"nonlinearity\":" << p.synth.nonlinearity << ","
            << "\"stereoWidth\":" << p.synth.stereoWidth << ","
            << "\"masterGain\":" << p.synth.masterGain << ","
            << "\"rollRate\":" << p.synth.rollRate << ","
            << "\"roomType\":" << p.synth.roomType << ","
            << "\"roomMix\":" << p.synth.roomMix << ","
            << "\"roomSize\":" << p.synth.roomSize << ","
            << "\"roomDecay\":" << p.synth.roomDecay << ","
            << "\"playMode\":" << p.synth.playMode << ","
            << "\"samplerRoot\":" << p.synth.samplerRoot << ","
            << "\"samplerAttack\":" << p.synth.samplerAttack << ","
            << "\"samplerRelease\":" << p.synth.samplerRelease << ","
            << "\"samplerLoop\":" << (p.synth.samplerLoop ? "true" : "false") << ","
            << "\"strikeAngle\":" << p.synth.strikeAngle << ","
            << "\"strikeAzimuth\":" << p.synth.strikeAzimuth << ","
            << "\"surfaceTexture\":" << p.synth.surfaceTexture << ","
            << "\"handDamping\":" << p.synth.handDamping << ","
            << "\"fxMix\":" << p.synth.fxMix << ","
            << "\"fxInputGain\":" << p.synth.fxInputGain << ","
            << "\"fxInputHpf\":" << p.synth.fxInputHpf << ","
            << "\"physicsMode\":" << (p.synth.physicsMode ? "true" : "false")
            << "}"
            << "}";
    }
    oss << "]";
    return oss.str();
}

EMSCRIPTEN_BINDINGS(formant_fem_bindings) {
    function("solveParametricSpec", &solveParametricSpec);
    function("solveCustomMeshBuffer", &solveCustomMeshBuffer);
    function("getFactoryPresetsJson", &getFactoryPresetsJson);
}
