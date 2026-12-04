#pragma once

#include "formant/common/Types.hpp"
#include <Eigen/Core>
#include <array>

namespace ff {

// 8-node brick with 9 incompatible (bubble) displacement modes condensed per element (Wilson / Taylor, with Taylor's
// patch-test correction). Unlike a constant-strain tetrahedron it represents bending exactly in a rectangular brick,
// so one or two elements through a wall are enough.
//
// Node b sits at natural coordinates (+-1) given by its bits: bit0 = xi, bit1 = eta, bit2 = zeta. This is the local
// order the mesh builders use for MeshData::hexes. Either orientation is accepted.
// D is the 6x6 Voigt elasticity matrix [xx, yy, zz, xy, yz, xz] (engineering shear), as for assembleTetElement.
// Returns the 24x24 stiffness and a blended consistent + lumped mass matrix (lumpedBlend = lumped fraction), or false
// when the brick is degenerate or inverted (the caller then falls back to tetrahedra).
bool assembleHexElement(const Vec3 p[8],
                        const std::array<std::array<double, 6>, 6>& D,
                        double density,
                        double lumpedBlend,
                        Eigen::Matrix<double, 24, 24>& outKe,
                        Eigen::Matrix<double, 24, 24>& outMe);

// Integrates mode-specific thermoelastic quantities for a 3D hexahedral element (condensed incompatible modes):
//   sumTrSigmaSq     += int_V (sigma_xx + sigma_yy + sigma_zz)^2 dV
//   sumStrainEnergy2 += int_V (eps : sigma) dV
//   sumGradTrSigmaSq += int_V |grad(sigma_xx + sigma_yy + sigma_zz)|^2 dV
// Used by SparseFemSolver to distinguish pure torsion/shear (p3d ~ 0) and width-bending (h_eff ~ width) in 3D solids.
bool accumulateHexModeThermoelastic(const Vec3 p[8],
                                    const std::array<std::array<double, 6>, 6>& D,
                                    const Eigen::Matrix<double, 24, 1>& ue,
                                    double& sumTrSigmaSq,
                                    double& sumStrainEnergy2,
                                    double& sumGradTrSigmaSq);

} // namespace ff
