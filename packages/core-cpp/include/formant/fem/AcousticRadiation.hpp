#pragma once

#include "formant/common/Types.hpp"
#include "formant/geometry/MeshTypes.hpp"
#include <complex>
#include <vector>

namespace ff {

struct RadiationPatchData {
    bool isOpenSheet = true;
    std::vector<Vec3> triCentroids;
    std::vector<Vec3> triNormals;
    std::vector<double> triDipoleLengthM; // l_dip [m] per surface triangle
};

RadiationPatchData precomputeRadiationPatches(const MeshData& mesh);

// Exact unbaffled Pade-regularized Kirchhoff-Helmholtz transfer T_m(mic) = p(mic) / v_{n,max} [Pa / (m/s)].
// Uses mode.vertexDisp3D dotted with exact per-triangle face normal st.normal (avoids corner normal averaging on SolidTet).
std::complex<double> computeUnbaffledModeTransfer(const MeshData& mesh,
                                                 const RadiationPatchData& patches,
                                                 const std::vector<Vec3f>& vertexDisp3D,
                                                 double omega,
                                                 const Vec3& micPos,
                                                 double rhoAir = kAirDensityKgM3,
                                                 double cAir = kSpeedOfSoundMps);

// Convenience overload for scalar normal velocity fields (e.g. analytical piston/ribbon checks).
std::complex<double> computeUnbaffledModeTransferScalar(const MeshData& mesh,
                                                       const RadiationPatchData& patches,
                                                       const std::vector<float>& vertexNormalVel,
                                                       double omega,
                                                       const Vec3& micPos,
                                                       double rhoAir = kAirDensityKgM3,
                                                       double cAir = kSpeedOfSoundMps);

} // namespace ff
