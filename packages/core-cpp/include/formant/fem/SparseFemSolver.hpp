#pragma once

#include "formant/geometry/MeshTypes.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <vector>

namespace ff {

struct AcousticModeData {
    double frequencyHz = 0.0;
    double omega = 0.0;
    double dampingRate = 1.0;
    float leftGain = 1.0f;
    float rightGain = 1.0f;
    bool isCavityMode = false;
    bool isStatisticalTail = false;

    // Normalized normal displacement at each mesh vertex (for DSP excitation & shader rendering)
    std::vector<float> vertexNormalDisp;
    // 3D modal displacement vector per vertex (for WebGL vertex displacement shader)
    std::vector<Vec3f> vertexDisp3D;
};

struct ModalSnapshot {
    double solveTimeMs = 0.0;
    int dofCount = 0;
    int femModeCount = 0;
    int tailModeCount = 0;
    bool hasCavityMode = false;
    double helmholtzFreqHz = 0.0;

    std::vector<AcousticModeData> modes;
};

class SparseFemSolver {
public:
    static ModalSnapshot solve(const MeshData& mesh, const InstrumentSpec& spec);
};

} // namespace ff
