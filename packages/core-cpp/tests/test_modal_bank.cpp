// Strike position in the modal bank: a vertex must play through the spatial slot whose gains come from (nearly)
// the same place. Meshes with more than kMaxSpatialSlots vertices share slots; before 2026-12-04 a vertex was sent
// to slot floor(v * nSlots / nv), whose gains come from vertex floor(slot * nv / nSlots), up to two indices away,
// which on the revolved bell is the next profile row (4-5 cm on a 46 cm bell).
//
// Method, no FEM solve needed: three synthetic modes whose normal displacement is the vertex's x, y and z. The
// bank's per-slot gains for those modes are then the slot's representative position, so each vertex's slot can be
// checked against every slot's representative.
#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace ff;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "[ok]   " : "[FAIL] ") << what << "\n";
    if (!ok) ++failures;
}

struct P3 {
    double x, y, z;
};

double dist(const P3& a, const P3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// maxFreeMm: ratchet on the farthest a movable (unpinned) vertex may be from the slot it plays through. Clamped
// (pinned) vertices are not spread candidates; they share one slot whose representative is a clamped vertex, so a
// strike on the clamp stays silent as it is on meshes with a slot per vertex.
void checkMesh(const std::string& name, const MeshData& mesh, const InstrumentSpec& spec, double maxFreeMm) {
    ModalSnapshot snap;
    for (int axis = 0; axis < 3; ++axis) {
        AcousticModeData m;
        m.frequencyHz = 200.0 * (axis + 1);
        m.omega = 2.0 * 3.14159265358979 * m.frequencyHz;
        m.vertexNormalDisp.resize(mesh.vertices.size());
        for (size_t v = 0; v < mesh.vertices.size(); ++v) {
            const Vec3& p = mesh.vertices[v];
            m.vertexNormalDisp[v] = static_cast<float>(axis == 0 ? p.x : axis == 1 ? p.y : p.z);
        }
        snap.modes.push_back(m);
    }
    auto bank = std::make_unique<dsp::ModalBankData>();
    dsp::packModalBankData(mesh, snap, spec, *bank);

    const int nv = bank->numVertices;
    const int ns = bank->numSpatialSlots;
    std::vector<P3> rep(static_cast<size_t>(ns));
    for (int s = 0; s < ns; ++s) {
        const size_t o = static_cast<size_t>(s) * dsp::kMaxModes;
        rep[static_cast<size_t>(s)] = {bank->spatialGains[o], bank->spatialGains[o + 1], bank->spatialGains[o + 2]};
    }
    // float gains: positions agree to ~1e-7 m
    constexpr double kTol = 1e-5;
    auto isPinned = [&](int v) {
        return v < static_cast<int>(mesh.pinnedVertices.size()) && mesh.pinnedVertices[static_cast<size_t>(v)] != 0;
    };
    // which representatives are clamped vertices
    std::vector<bool> repPinned(static_cast<size_t>(ns), false);
    for (int v = 0; v < nv; ++v) {
        if (!isPinned(v)) continue;
        const Vec3& q = mesh.vertices[static_cast<size_t>(v)];
        for (int k = 0; k < ns; ++k)
            if (dist({q.x, q.y, q.z}, rep[static_cast<size_t>(k)]) < kTol) repPinned[static_cast<size_t>(k)] = true;
    }
    int nClampSlots = 0;
    for (int k = 0; k < ns; ++k) nClampSlots += repPinned[static_cast<size_t>(k)] ? 1 : 0;
    auto dMinFree = [&](const P3& p) {
        double m = 1e9;
        for (int k = 0; k < ns; ++k)
            if (!repPinned[static_cast<size_t>(k)]) m = std::min(m, dist(p, rep[static_cast<size_t>(k)]));
        return m;
    };
    int notNearest = 0;
    int pinnedOff = 0;
    double worst = 0.0;
    double worstFree = 0.0;
    for (int v = 0; v < nv; ++v) {
        const Vec3& q = mesh.vertices[static_cast<size_t>(v)];
        const P3 p{q.x, q.y, q.z};
        const int s = bank->vertexToSlot[static_cast<size_t>(v)];
        const double d = dist(p, rep[static_cast<size_t>(s)]);
        double dMin = d;
        for (int k = 0; k < ns; ++k) dMin = std::min(dMin, dist(p, rep[static_cast<size_t>(k)]));
        worst = std::max(worst, d);
        if (isPinned(v)) {
            // clamped vertices share the slot whose representative is itself clamped
            if (!repPinned[static_cast<size_t>(s)]) ++pinnedOff;
            continue;
        }
        if (d > dMinFree(p) + kTol) ++notNearest;
        worstFree = std::max(worstFree, d);
    }
    std::cout << name << ": " << nv << " vertices, " << ns << " slots, farthest movable vertex to its slot "
              << worstFree * 1000.0 << " mm (any vertex " << worst * 1000.0 << " mm)\n";
    check(nv > dsp::kMaxSpatialSlots, name + " has more vertices than slots (the case under test)");
    check(nClampSlots == 1, name + " one slot for the clamped vertices (" + std::to_string(nClampSlots) + ")");
    check(pinnedOff == 0, name + " clamped vertices play through the clamp slot (" + std::to_string(pinnedOff) + " not)");
    check(notNearest == 0, name + " every movable vertex plays through its nearest movable slot (" + std::to_string(notNearest) + " not)");
    check(worstFree * 1000.0 <= maxFreeMm, name + " movable vertices within " + std::to_string(maxFreeMm) + " mm of their slot");

    // a vertex that is itself a slot's representative plays through that slot exactly
    int selfOff = 0;
    for (int v = 0; v < nv; ++v) {
        const Vec3& q = mesh.vertices[static_cast<size_t>(v)];
        const int s = bank->vertexToSlot[static_cast<size_t>(v)];
        bool isRep = false;
        for (int k = 0; k < ns && !isRep; ++k) isRep = dist({q.x, q.y, q.z}, rep[static_cast<size_t>(k)]) < kTol;
        if (isRep && dist({q.x, q.y, q.z}, rep[static_cast<size_t>(s)]) > kTol) ++selfOff;
    }
    check(selfOff == 0, name + " slot vertices map to their own slot");
}

} // namespace

int main() {
    // The app's bronze cathedral bell: 792 vertices, (inner, outer) pairs along each profile row.
    {
        FactoryPreset bell = getFactoryPresetByIndex(1);
        check(bell.spec.bodyType == BodyGeneratorType::RevolvedBell, "preset 1 is the revolved bell");
        const MeshData mesh = buildParametricInstrumentMesh(bell.spec);
        // before the fix: index-stride slots, 41 mm; now farthest-point slots (one step around the rim is ~38 mm)
        checkMesh("bell", mesh, bell.spec, 22.0);
    }
    // The guitar: 1,738 vertices, most of them pinned rim and strings; the bridge must play at its own point.
    {
        FactoryPreset guitar = getFactoryPresetByIndex(7);
        const MeshData mesh = buildParametricInstrumentMesh(guitar.spec);
        checkMesh("guitar", mesh, guitar.spec, 13.0);
    }
    std::cout << (failures == 0 ? "modal_bank: all passed\n" : "modal_bank: FAILED\n");
    return failures == 0 ? 0 : 1;
}
