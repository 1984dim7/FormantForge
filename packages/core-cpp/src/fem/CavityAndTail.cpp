#include "formant/fem/CavityAndTail.hpp"
#include "formant/common/Types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ff {

void appendHelmholtzCavityMode(const MeshData& mesh,
                               const InstrumentSpec& spec,
                               ModalSnapshot& snapshot) {
    if (!spec.cavity.enabled || mesh.vertices.empty()) return;

    constexpr double cAir = 343.0; // m/s at 20C
    double r = std::max(spec.cavity.soundholeRadiusM, 0.008);
    double area = kPi * r * r;
    double V = std::max(spec.cavity.cavityVolumeM3, 5e-4);
    double L_eff = std::max(spec.cavity.neckLengthM, 0.004) + 1.65 * r;

    double fH = (cAir / kTwoPi) * std::sqrt(area / (V * L_eff));
    fH = std::clamp(fH, 32.0, 1200.0);

    AcousticModeData cav;
    cav.frequencyHz = fH;
    cav.omega = kTwoPi * fH;
    cav.dampingRate = std::clamp(0.022 * cav.omega, 2.5, 48.0);
    cav.leftGain = 0.58f;
    cav.rightGain = 0.58f;
    cav.isCavityMode = true;
    cav.isStatisticalTail = false;

    const size_t nv = mesh.vertices.size();
    cav.vertexNormalDisp.assign(nv, 0.0f);
    cav.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});

    // Spatial breathing sensitivity strongest near soundhole UV
    for (size_t i = 0; i < nv; ++i) {
        double du = mesh.uvCoords[i][0] - spec.cavity.soundholeU;
        double dv = mesh.uvCoords[i][1] - spec.cavity.soundholeV;
        double w = std::exp(-(du * du + dv * dv) / 0.14);
        cav.vertexNormalDisp[i] = static_cast<float>(w);
        cav.vertexDisp3D[i] = {
            static_cast<float>(mesh.normals[i].x * w * 0.4),
            static_cast<float>(mesh.normals[i].y * w * 0.4),
            static_cast<float>(mesh.normals[i].z * w * 0.4)
        };
    }

    snapshot.hasCavityMode = true;
    snapshot.helmholtzFreqHz = fH;
    snapshot.modes.push_back(std::move(cav));

    // Internal air column / box standing-wave cavity modes (FF-04)
    const Vec3 boxSize = mesh.bbox.size();
    auto addStandingMode = [&](double dimM, bool alongU, float gain) {
        if (dimM < 0.06) return;
        double fAir = cAir / (2.0 * dimM);
        if (fAir < 45.0 || fAir > 2500.0) return;

        AcousticModeData stMode;
        stMode.frequencyHz = fAir;
        stMode.omega = kTwoPi * fAir;
        stMode.dampingRate = std::clamp(0.018 * stMode.omega, 3.0, 65.0);
        stMode.leftGain = gain;
        stMode.rightGain = gain;
        stMode.isCavityMode = true;
        stMode.isStatisticalTail = false;
        stMode.vertexNormalDisp.resize(nv);
        stMode.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});

        for (size_t i = 0; i < nv; ++i) {
            double coord = alongU ? mesh.uvCoords[i][0] : mesh.uvCoords[i][1];
            float p = static_cast<float>(std::cos(kPi * coord) * 0.65);
            stMode.vertexNormalDisp[i] = p;
        }
        snapshot.modes.push_back(std::move(stMode));
    };

    addStandingMode(boxSize.x, true, 0.42f);
    if (std::abs(boxSize.z - boxSize.x) > 0.08 * std::max(boxSize.x, 0.1)) {
        addStandingMode(boxSize.z, false, 0.34f);
    }
}

void appendWeylStatisticalTail(const MeshData& mesh,
                               const InstrumentSpec& spec,
                               ModalSnapshot& snapshot) {
    const int nTail = std::clamp(spec.statisticalTailModes, 0, 64);
    if (nTail <= 0 || mesh.vertices.empty()) return;

    double maxFemFreq = 350.0;
    for (const auto& m : snapshot.modes) {
        if (!m.isCavityMode) maxFemFreq = std::max(maxFemFreq, m.frequencyHz);
    }

    double fStart = std::min(std::max(maxFemFreq * 1.06, 800.0), spec.maxFreqHz * 0.85);
    double fEnd = std::clamp(spec.maxFreqHz, fStart + 200.0, 18500.0);
    if (fStart >= fEnd) return;

    const size_t nv = mesh.vertices.size();
    uint32_t rng = 0x9E3779B9u;
    auto nextRand = [&]() -> double {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<double>(rng & 0xFFFFFFu) / static_cast<double>(0xFFFFFFu);
    };

    for (int k = 0; k < nTail; ++k) {
        double t = static_cast<double>(k + 1) / static_cast<double>(nTail);
        double jitter = 0.96 + 0.08 * nextRand();
        double f = fStart * std::pow(fEnd / fStart, t) * jitter;
        if (f > spec.maxFreqHz) continue;

        double omega = kTwoPi * f;
        double dRate = 0.5 * (spec.material.rayleighAlpha + spec.material.rayleighBeta * omega * omega)
                     + 0.0018 * f;
        dRate = std::clamp(dRate, 1.5, omega * 0.25);

        AcousticModeData tail;
        tail.frequencyHz = f;
        tail.omega = omega;
        tail.dampingRate = dRate;
        double pan = 0.35 + 0.65 * nextRand();
        double radScale = 0.32 * std::pow(fStart / f, 0.35);
        tail.leftGain = static_cast<float>(radScale * pan);
        tail.rightGain = static_cast<float>(radScale * (1.25 - pan));
        tail.isCavityMode = false;
        tail.isStatisticalTail = true;

        // High-wavenumber Chladni-like spatial pattern across surface UV
        double kx = kPi * (4.0 + 9.0 * nextRand());
        double kz = kPi * (4.0 + 9.0 * nextRand());
        double ph = kTwoPi * nextRand();
        tail.vertexNormalDisp.resize(nv);
        tail.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});
        for (size_t v = 0; v < nv; ++v) {
            float u = mesh.uvCoords[v][0];
            float w = mesh.uvCoords[v][1];
            float val = static_cast<float>(std::sin(kx * u + ph) * std::cos(kz * w - ph) * 0.45);
            tail.vertexNormalDisp[v] = val;
        }

        snapshot.modes.push_back(std::move(tail));
        snapshot.tailModeCount++;
    }
}

} // namespace ff
