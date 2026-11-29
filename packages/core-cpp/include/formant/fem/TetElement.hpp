#pragma once

#include "formant/common/Types.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <Eigen/Core>
#include <array>

namespace ff {

// Builds orthotropic 6x6 elasticity matrix D in Voigt notation (guaranteed SPD).
std::array<std::array<double, 6>, 6> buildOrthotropicElasticity(const MaterialParams& mat);

// Computes 12x12 stiffness and blended consistent+lumped mass matrices for a 4-node P1 tetrahedron.
void assembleTetElement(const Vec3 p[4],
                        const std::array<std::array<double, 6>, 6>& D,
                        double density,
                        double lumpedBlend,
                        Eigen::Matrix<double, 12, 12>& outKe,
                        Eigen::Matrix<double, 12, 12>& outMe);

} // namespace ff
