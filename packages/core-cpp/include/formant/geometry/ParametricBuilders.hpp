#pragma once

#include "MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"

namespace ff {

// Builds any parametric body defined in InstrumentSpec (GrandSoundboard, RevolvedBell,
// ArchMarimbaBar, RectangularPlate, HollowBox) with boundary conditions, ribs, and visual strings.
MeshData buildParametricInstrumentMesh(const InstrumentSpec& spec);

// Generates default ribs when spec.ribs is empty and spec.ribCount > 0.
std::vector<RibSpec> generateDefaultRibs(const InstrumentSpec& spec);

// Converts compatible parametric presets (plate, grand soundboard, guitar, violin) to OutlineShell.
InstrumentSpec convertPresetToOutlineShell(const InstrumentSpec& src);

// ---- Test specimens: plain free-free objects with explicit divisions and no minimum sizes -----------------------
// They exist to compare the solver with a real bar or plate that was hit and recorded (see docs/validation).
// Units are meters; nothing is pinned. The instrument builders above clamp their sizes (a bar is at least 8 mm thick)
// and fix their divisions, which is right for instruments but not for a 3 mm strip of aluminium.

// Solid bar of bricks with its length along x, thickness along y and width along z, centred on the origin:
// nx divisions along the length, ny through the thickness, nz across the width.
MeshData buildSpecimenBar(double lengthM, double widthM, double thicknessM, int nx, int ny, int nz);

// Divisions for buildSpecimenBar that keep the bricks close to cubes through the thickness. refine = 1 is the default
// mesh, 2 is about twice as fine in every direction.
struct SpecimenDivisions {
    int nx = 1;
    int ny = 1;
    int nz = 1;
};
SpecimenDivisions suggestSpecimenBarDivisions(double lengthM, double widthM, double thicknessM, int refine = 1);

// Thin rectangular plate (shell) in the X-Z plane, normal along y, centred on the origin: nx divisions along the
// length (x) and nz along the width (z).
MeshData buildSpecimenPlate(double lengthM, double widthM, double thicknessM, int nx, int nz);

// Divisions for buildSpecimenPlate with roughly square cells.
SpecimenDivisions suggestSpecimenPlateDivisions(double lengthM, double widthM, double thicknessM, int refine = 1);

} // namespace ff
