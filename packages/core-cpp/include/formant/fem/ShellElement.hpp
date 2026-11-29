#pragma once

#include "formant/geometry/MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <vector>

namespace ff {

// Computes a Mindlin/DKT stabilized 9-DOF triangular plate bending element
// (DOFs per node: [w, theta_x, theta_y]) with orthotropic wood stiffness.
void assembleMindlinShellElement(const Vec3 p[3],
                                 double thickness,
                                 const MaterialParams& mat,
                                 Eigen::Matrix<double, 9, 9>& outKe,
                                 Eigen::Matrix<double, 9, 9>& outMe);

// Computes a 2-node 6-DOF rib beam stiffener element ([w, theta_x, theta_y] at each node)
// representing bending EI and torsional GJ along the rib axis.
void assembleRibBeamElement(const Vec3& p0,
                            const Vec3& p1,
                            double width,
                            double height,
                            double stiffnessScale,
                            const MaterialParams& mat,
                            Eigen::Matrix<double, 6, 6>& outKe,
                            Eigen::Matrix<double, 6, 6>& outMe);

} // namespace ff
