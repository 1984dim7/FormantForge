#pragma once

#include "formant/geometry/MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <vector>

namespace ff {

// Computes a 9-DOF triangular plate bending element (DOFs per node: [w, theta_x, theta_y], shear strain
// gamma = grad(w) + theta) with orthotropic wood stiffness. Discrete-Kirchhoff bending with Timoshenko edge
// shear flexibility: converges for thin plates and handles thick ones.
void assembleMindlinShellElement(const Vec3 p[3],
                                 double thickness,
                                 const MaterialParams& mat,
                                 Eigen::Matrix<double, 9, 9>& outKe,
                                 Eigen::Matrix<double, 9, 9>& outMe);

// Integrates (kappa_1 + kappa_2)^2 dA and (kappa_1 * kappa_2) dA over one shell triangle for Norris-Photiadis TED.
void accumulateShellModeCurvature(const Vec3 p[3],
                                  double thickness,
                                  const MaterialParams& mat,
                                  const Eigen::Matrix<double, 9, 1>& ue,
                                  double& sumTraceSq,
                                  double& sumDet);

// Computes a 2-node 6-DOF rib beam stiffener element ([w, theta_x, theta_y] at each node)
// representing bending EI and torsional GJ along the rib axis.
// plateThickness > 0 and flangeWidth > width make the rib a T-beam glued to the plate face: the bending stiffness
// gains the parallel-axis term E A_f A_r / (A_f + A_r) d^2 with d = (plateThickness + height) / 2 and the flange area
// A_f scaled by the plate's modulus along the rib over the rib's modulus. With the defaults (0) the rib is centred on
// the plate midsurface and carries only its own EI. The plate has no in-plane DOFs, so the composite action is applied
// here as an equivalent bending stiffness instead of through an offset link.
void assembleRibBeamElement(const Vec3& p0,
                            const Vec3& p1,
                            double width,
                            double height,
                            double stiffnessScale,
                            const MaterialParams& mat,
                            Eigen::Matrix<double, 6, 6>& outKe,
                            Eigen::Matrix<double, 6, 6>& outMe,
                            double plateThickness = 0.0,
                            double flangeWidth = 0.0);

} // namespace ff
