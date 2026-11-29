#pragma once

#include "MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <string>

namespace ff {

// Parses an OBJ or STL (ASCII or binary) memory buffer, normalizes scale to targetSizeM,
// and voxel-tetrahedralizes it into a valid positive-volume MeshData.
bool loadObjOrStlFromMemory(const uint8_t* data,
                            size_t sizeBytes,
                            const std::string& filenameHint,
                            double targetSizeM,
                            int voxelResolution,
                            BoundaryCondition bc,
                            MeshData& outMesh,
                            std::string& outError);

} // namespace ff
