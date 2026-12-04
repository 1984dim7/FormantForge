#pragma once

#include "formant/common/Types.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace ff {

struct SurfaceTriangle {
    int v[3]{0, 0, 0};
    Vec3 normal{0.0, 1.0, 0.0};
    double area = 0.0;
    bool isRadiatingStructural = true;
};

struct ShellTriangle {
    int v[3]{0, 0, 0};
    double thickness = 0.008;
};

struct RibSegment {
    int v0 = 0;
    int v1 = 0;
    double width = 0.014;
    double height = 0.018;
    double stiffnessScale = 1.0;
    // A rib is glued to the plate face, so its centroid sits (plateThickness + height) / 2 from the plate midsurface and
    // the section acts as a T-beam with part of the plate (flangeWidth wide) as its flange. plateThickness = 0 keeps the
    // rib centred on the midsurface, without the parallel-axis term.
    double plateThickness = 0.0;
    double flangeWidth = 0.0;
};

struct TetElementData {
    int v[4]{0, 0, 0, 0};
};

// 8-node brick; node b has natural coordinates (+-1) given by its bits (bit0 = xi, bit1 = eta, bit2 = zeta).
struct HexElementData {
    int v[8]{0, 0, 0, 0, 0, 0, 0, 0};
};

struct VisualStringSegment {
    Vec3 p0{};
    Vec3 p1{};
    int bridgeVertex = 0;
};

enum class MeshTopologyKind : int {
    ThinShellAndRibs = 0,
    SolidTet = 1
};

struct MeshData {
    MeshTopologyKind topology = MeshTopologyKind::SolidTet;
    std::vector<Vec3> vertices;
    std::vector<Vec3> normals;
    std::vector<std::array<float, 2>> uvCoords;
    std::vector<uint8_t> pinnedVertices;
    // Per-vertex bitmask of constrained DOFs (bit0..2 -> DOFs 0..2; 0x07 = all clamped).
    // If empty, SparseFemSolver falls back to pinnedVertices[v] ? 0x07 : 0x00.
    std::vector<uint8_t> constrainedDofMask;

    std::vector<SurfaceTriangle> surfaceTriangles;
    std::vector<ShellTriangle> shellTriangles;
    std::vector<RibSegment> ribSegments;
    std::vector<TetElementData> tets;
    // Every brick the builders split into `tets`. When present, the solver assembles these instead of `tets`
    // (the tets stay for boundary extraction and as the fallback for degenerate bricks).
    std::vector<HexElementData> hexes;
    std::vector<VisualStringSegment> visualStrings;

    BoundingBox bbox;

    int findNearestVertex(double u, double v) const;
    void recomputeNormalsAndBounds();
};

} // namespace ff
