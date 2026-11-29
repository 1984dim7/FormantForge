#pragma once

#include "SparseFemSolver.hpp"
#include "formant/geometry/MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"

namespace ff {

// Computes theoretical Helmholtz cavity mode f_H = (c / 2pi) * sqrt(A / (V * L_eff))
// and appends it to snapshot if spec.cavity.enabled is true.
void appendHelmholtzCavityMode(const MeshData& mesh,
                               const InstrumentSpec& spec,
                               ModalSnapshot& snapshot);

// Appends Weyl asymptotic high-frequency statistical modal tail up to spec.maxFreqHz
// for crisp metallic/wood transients beyond the sparse FEM cutoff.
void appendWeylStatisticalTail(const MeshData& mesh,
                               const InstrumentSpec& spec,
                               ModalSnapshot& snapshot);

} // namespace ff
