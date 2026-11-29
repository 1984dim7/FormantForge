#pragma once

#include "MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"

namespace ff {

// Builds any parametric body defined in InstrumentSpec (GrandSoundboard, RevolvedBell,
// ArchMarimbaBar, RectangularPlate, HollowBox) with boundary conditions, ribs, and visual strings.
MeshData buildParametricInstrumentMesh(const InstrumentSpec& spec);

// Generates default ribs when spec.ribs is empty and spec.ribCount > 0.
std::vector<RibSpec> generateDefaultRibs(const InstrumentSpec& spec);

} // namespace ff
