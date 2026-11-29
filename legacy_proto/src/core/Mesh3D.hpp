#pragma once

#include "MathTypes.hpp"
#include <string>
#include <vector>

namespace ff {

enum class ShapeType : int {
    Bar = 0,       // Marimba / vibraphone bar with optional arch undercut
    Plate = 1,     // Soundboard / metal plate
    Bell = 2,      // Hollow bell / singing bowl
    Tube = 3,      // Tubular chime / pipe
    HollowBox = 4, // Hollow resonant box / body
    CustomMesh = 5 // Loaded from OBJ / STL
};

enum class BoundaryCondition : int {
    Free = 0,        // Free-free (hanging / nodal foam support)
    Cantilever = 1,  // Clamped at min-X end (kalimba tine / fixed bar)
    ClampedRim = 2,  // Clamped around outer perimeter / crown
    TwoEnds = 3      // Supported at both X ends
};

struct ShapeParams {
    ShapeType type = ShapeType::Bar;
    BoundaryCondition boundary = BoundaryCondition::Free;

    // Dimensions in meters
    double length = 0.32;     // X dimension (or diameter for Bell)
    double width = 0.055;     // Y dimension (or height for Bell)
    double thickness = 0.018; // Z dimension (or wall thickness for Bell/Tube/Box)
    double archDepth = 0.0;   // 0.0..0.65 undercut ratio for Bar, or flare ratio for Bell

    // Mesh resolution hint (higher = more accurate, slower FEM)
    // Kept in sweet spot so 3D DOF ~ 300..1500 for interactive ~0.1s..1.5s solves
    int resolution = 1;       // 0 = Fast, 1 = Balanced, 2 = High

    std::string customMeshPath;
};

struct TetMesh {
    std::vector<Vec3> vertices;
    std::vector<Tet> tets;
    std::vector<Tri> surfaceTris;
    std::vector<int> surfaceVertexIndices; // Unique vertex indices on surface
    std::vector<bool> fixedVertices;       // Dirichlet boundary condition (u = 0)

    Vec3 bboxMin{0, 0, 0};
    Vec3 bboxMax{0, 0, 0};

    void computeBoundsAndSurface();
    void applyBoundaryCondition(BoundaryCondition bc, ShapeType type);

    // Find closest surface vertex to a normalized 3D or 2D point
    int findNearestSurfaceVertex(const Vec3& worldPos) const;
    // Map normalized (u, v) in [0, 1]^2 across bounding box to nearest surface vertex
    int findSurfaceVertexByUV(double u, double v) const;
};

class MeshGenerator {
public:
    static TetMesh generate(const ShapeParams& params);

    static TetMesh generateBar(double length, double width, double thickness,
                               double archDepth, int resolution);
    static TetMesh generatePlate(double length, double width, double thickness,
                                 int resolution);
    static TetMesh generateBell(double diameter, double height, double wallThickness,
                                double flare, int resolution);
    static TetMesh generateTube(double length, double outerDiameter, double wallThickness,
                                int resolution);
    static TetMesh generateHollowBox(double length, double width, double height,
                                     double wallThickness, int resolution);

    // Load arbitrary OBJ or STL surface mesh, normalize to targetMaxDim (meters),
    // voxelize interior/shell, and convert to guaranteed-valid tetrahedral mesh.
    static TetMesh loadAndTetrahedralize(const std::string& filePath,
                                         double targetMaxDim = 0.30,
                                         int voxelGridMax = 10);

    // Helper: write a sample OBJ file (e.g., for testing / user demos)
    static bool exportSurfaceOBJ(const TetMesh& mesh, const std::string& path);
};

} // namespace ff
