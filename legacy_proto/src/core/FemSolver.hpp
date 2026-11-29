#pragma once

#include "Material.hpp"
#include "Mesh3D.hpp"
#include <memory>
#include <vector>

namespace ff {

struct AcousticMode {
    double frequencyHz = 0.0;   // f_i = omega_i / (2*pi)
    double omega = 0.0;         // angular frequency [rad/s]
    double dampingRate = 0.0;   // d_i = zeta_i * omega_i [1/s]
    double radiationL = 1.0;    // Precomputed Acoustic Transfer gain (Left ear/mic)
    double radiationR = 1.0;    // Precomputed Acoustic Transfer gain (Right ear/mic)
    double modalMassScale = 1.0;

    // Mode shape vector phi_i at every vertex of the TetMesh (3D displacement, mass-normalized)
    // Indexed by vertexId -> Vec3f
    std::vector<Vec3f> shape;
};

struct ModalModel {
    TetMesh mesh;
    Material material;
    ShapeParams shapeParams;

    std::vector<AcousticMode> modes;

    double fundamentalHz = 440.0;
    double solveTimeMs = 0.0;
    int totalDof = 0;
    int freeDof = 0;

    // Convenience: get mode gains for striking vertexId along direction dir (unit vector)
    void computeStrikeGains(int vertexId, const Vec3& strikeDir,
                            std::vector<float>& outGainsL,
                            std::vector<float>& outGainsR) const;
};

struct FemSolveOptions {
    int maxModes = 160;           // Max audible modes to extract
    double minFreqHz = 25.0;      // Skip rigid body / sub-audible modes
    double maxFreqHz = 18000.0;   // Audible upper bound
    double lumpedMassBlend = 0.25; // Blend of lumped vs consistent mass for accuracy
    Vec3 micLeft{-0.35, 0.25, 0.55};
    Vec3 micRight{0.35, 0.25, 0.55};
};

class FemSolver {
public:
    static std::shared_ptr<ModalModel> solve(const TetMesh& mesh,
                                             const Material& material,
                                             const ShapeParams& shapeParams,
                                             const FemSolveOptions& options = {});
};

} // namespace ff
