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
};

struct TetElementData {
    int v[4]{0, 0, 0, 0};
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

    std::vector<SurfaceTriangle> surfaceTriangles;
    std::vector<ShellTriangle> shellTriangles;
    std::vector<RibSegment> ribSegments;
    std::vector<TetElementData> tets;
    std::vector<VisualStringSegment> visualStrings;

    BoundingBox bbox;

    int findNearestVertex(double u, double v) const;
    void recomputeNormalsAndBounds();
};

} // namespace ff
