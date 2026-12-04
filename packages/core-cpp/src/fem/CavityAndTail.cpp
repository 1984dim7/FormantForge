#include "formant/fem/CavityAndTail.hpp"
#include "formant/common/Types.hpp"
#include <Eigen/Dense>
#include <Eigen/Eigenvalues>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ff {

namespace {

std::vector<float> computeVertexFemMobility(const MeshData& mesh, const ModalSnapshot& snapshot) {
    const size_t nv = mesh.vertices.size();
    std::vector<float> mob(nv, 0.0f);
    if (nv == 0) return mob;

    bool hasFem = false;
    float maxMob = 0.0f;
    for (const auto& m : snapshot.modes) {
        if (m.isCavityMode || m.isStatisticalTail) continue;
        hasFem = true;
        for (size_t i = 0; i < nv; ++i) {
            if (i < mesh.pinnedVertices.size() && mesh.pinnedVertices[i] != 0) {
                mob[i] = 0.0f;
                continue;
            }
            float d = (i < m.vertexNormalDisp.size()) ? std::abs(m.vertexNormalDisp[i]) : 0.0f;
            if (i < m.vertexDisp3D.size()) {
                const auto& u = m.vertexDisp3D[i];
                const float mag3 = std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z);
                d = std::max(d, mag3);
            }
            if (d > mob[i]) mob[i] = d;
            if (mob[i] > maxMob) maxMob = mob[i];
        }
    }

    if (!hasFem || maxMob <= 1e-9f) {
        for (size_t i = 0; i < nv; ++i) {
            const bool pinned = (i < mesh.pinnedVertices.size() && mesh.pinnedVertices[i] != 0);
            mob[i] = pinned ? 0.0f : 1.0f;
        }
        return mob;
    }

    const float invMax = 1.0f / maxMob;
    for (size_t i = 0; i < nv; ++i) {
        const bool pinned = (i < mesh.pinnedVertices.size() && mesh.pinnedVertices[i] != 0);
        mob[i] = pinned ? 0.0f : std::clamp(mob[i] * invMax, 0.0f, 1.0f);
    }
    return mob;
}

} // namespace

void appendHelmholtzCavityMode(const MeshData& mesh,
                               const InstrumentSpec& spec,
                               ModalSnapshot& snapshot) {
    if (!spec.cavity.enabled || mesh.vertices.empty()) return;

    constexpr double cAir = kSpeedOfSoundMps;
    constexpr double rhoAir = kAirDensityKgM3;
    double r = std::max(spec.cavity.soundholeRadiusM, 0.008);
    double Ah = kPi * r * r;
    double V = std::max(spec.cavity.cavityVolumeM3, 5e-4);
    double L_eff = std::max(spec.cavity.neckLengthM, 0.004) + 1.65 * r;

    const size_t nv = mesh.vertices.size();
    const std::vector<float> mob = computeVertexFemMobility(mesh, snapshot);
    const bool threeBodyBox =
        spec.bodyType == BodyGeneratorType::AcousticGuitarBody ||
        spec.bodyType == BodyGeneratorType::ArchedViolinBody ||
        spec.bodyType == BodyGeneratorType::HollowBox ||
        (spec.bodyType == BodyGeneratorType::OutlineShell && spec.cavity.enabled);

    // Structural shell bounding box (excludes decorative necks/headstocks/lids)
    BoundingBox shellBox;
    if (!mesh.shellTriangles.empty()) {
        for (const auto& tri : mesh.shellTriangles) {
            for (int k = 0; k < 3; ++k) {
                const int vid = tri.v[k];
                if (vid >= 0 && vid < static_cast<int>(nv)) {
                    shellBox.expand(mesh.vertices[static_cast<size_t>(vid)]);
                }
            }
        }
    } else {
        shellBox = mesh.bbox;
    }

    // Select the structural FEM mode (within the first 6 modes) with largest net piston volume
    // displacement integral_shell(phi_m * dA), rather than blindly altering mode 0.
    int topModeIdx = -1;
    double bestPistonVol = -1.0;
    int structuralSeen = 0;
    for (size_t i = 0; i < snapshot.modes.size() && structuralSeen < 6; ++i) {
        const auto& md = snapshot.modes[i];
        if (md.isCavityMode || md.isStatisticalTail) continue;
        structuralSeen++;
        if (mesh.shellTriangles.empty()) {
            topModeIdx = static_cast<int>(i);
            break;
        }
        double volDisp = 0.0;
        for (const auto& tri : mesh.shellTriangles) {
            double triArea = 0.0;
            const int v0 = tri.v[0], v1 = tri.v[1], v2 = tri.v[2];
            if (v0 >= 0 && v1 >= 0 && v2 >= 0 &&
                v0 < static_cast<int>(nv) && v1 < static_cast<int>(nv) && v2 < static_cast<int>(nv)) {
                const Vec3 e1 = mesh.vertices[static_cast<size_t>(v1)] - mesh.vertices[static_cast<size_t>(v0)];
                const Vec3 e2 = mesh.vertices[static_cast<size_t>(v2)] - mesh.vertices[static_cast<size_t>(v0)];
                triArea = 0.5 * e1.cross(e2).norm();
                const double avgW = (static_cast<double>(md.vertexNormalDisp[static_cast<size_t>(v0)]) +
                                     static_cast<double>(md.vertexNormalDisp[static_cast<size_t>(v1)]) +
                                     static_cast<double>(md.vertexNormalDisp[static_cast<size_t>(v2)])) / 3.0;
                volDisp += avgW * triArea;
            }
        }
        const double absVol = std::abs(volDisp);
        if (absVol > bestPistonVol) {
            bestPistonVol = absVol;
            topModeIdx = static_cast<int>(i);
        }
    }

    double fH = (cAir / kTwoPi) * std::sqrt(Ah / (V * L_eff));
    fH = std::clamp(fH, 32.0, 1200.0);

    if (threeBodyBox && topModeIdx >= 0) {
        AcousticModeData& topMode = snapshot.modes[static_cast<size_t>(topModeIdx)];
        const double fTopUncoupled = std::clamp(topMode.frequencyHz, 55.0, 900.0);
        const double omegaT = kTwoPi * fTopUncoupled;
        // Back plate (typically stiffer hardwood) sits ~1.30x above uncoupled spruce top fundamental
        const double omegaB = kTwoPi * (fTopUncoupled * 1.30);

        const Vec3 sz = shellBox.size();
        const double plateArea = std::max(0.02, sz.x * sz.z * 0.72);
        const double At = 0.55 * plateArea;
        const double Ab = 0.50 * plateArea;
        const double mt = std::max(0.012, 0.25 * spec.material.densityKgM3 * std::max(spec.thicknessM, 0.002) * plateArea);
        const double mb = std::max(0.015, 0.25 * 840.0 * 0.0028 * plateArea);

        // Volume-displacement generalized mass matrix M_q and stiffness matrix K_q
        const double M_t = mt / (At * At);
        const double M_b = mb / (Ab * Ab);
        const double M_h = (rhoAir * L_eff) / Ah;
        const double gammaA = (rhoAir * cAir * cAir) / V;

        const double K_t = M_t * omegaT * omegaT;
        const double K_b = M_b * omegaB * omegaB;

        Eigen::Matrix3d M = Eigen::Matrix3d::Zero();
        M(0, 0) = M_t;
        M(1, 1) = M_b;
        M(2, 2) = M_h;

        Eigen::Matrix3d K;
        K << K_t + gammaA, gammaA,       gammaA,
             gammaA,       K_b + gammaA, gammaA,
             gammaA,       gammaA,       gammaA;

        Eigen::GeneralizedSelfAdjointEigenSolver<Eigen::Matrix3d> ges(K, M);
        if (ges.info() == Eigen::Success) {
            const auto evals = ges.eigenvalues();
            const auto evecs = ges.eigenvectors();

            double f0Coupled = std::sqrt(std::max(100.0, evals(0))) / kTwoPi;
            double f1Coupled = std::sqrt(std::max(100.0, evals(1))) / kTwoPi;
            double f2Coupled = std::sqrt(std::max(100.0, evals(2))) / kTwoPi;
            f0Coupled = std::clamp(f0Coupled, 35.0, 1000.0);
            f1Coupled = std::clamp(f1Coupled, f0Coupled + 8.0, 1500.0);
            f2Coupled = std::clamp(f2Coupled, f1Coupled + 8.0, 2200.0);

            fH = f0Coupled;
            // Update fundamental top-plate mode to the true cavity+back coupled T(1,1) frequency
            topMode.frequencyHz = f1Coupled;
            topMode.omega = kTwoPi * f1Coupled;

            auto makeCavityShape = [&](double holeWeight, double plateWeight) {
                std::vector<float> disp(nv, 0.0f);
                for (size_t i = 0; i < nv; ++i) {
                    double du = mesh.uvCoords[i][0] - spec.cavity.soundholeU;
                    double dv = mesh.uvCoords[i][1] - spec.cavity.soundholeV;
                    double wHole = std::exp(-(du * du + dv * dv) / 0.14);
                    double u = mesh.uvCoords[i][0];
                    double v = mesh.uvCoords[i][1];
                    double wPlate = std::sin(kPi * u) * std::sin(kPi * v);
                    disp[i] = static_cast<float>(holeWeight * wHole + plateWeight * wPlate) * mob[i];
                }
                return disp;
            };

            // Coupled A0 (Helmholtz air + out-of-phase plate compliance)
            const double radA0 = std::clamp(std::abs(evecs(0, 0) + 0.45 * evecs(1, 0) + evecs(2, 0)) * std::sqrt(M_h), 0.25, 0.95);
            AcousticModeData modeA0;
            modeA0.frequencyHz = f0Coupled;
            modeA0.omega = kTwoPi * f0Coupled;
            modeA0.dampingRate = std::clamp(0.020 * modeA0.omega, 2.2, 42.0);
            modeA0.leftGain = static_cast<float>(0.62 * radA0);
            modeA0.rightGain = static_cast<float>(0.62 * radA0);
            modeA0.isCavityMode = true;
            modeA0.isStatisticalTail = false;
            modeA0.vertexNormalDisp = makeCavityShape(0.85, -0.25);
            modeA0.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});
            for (size_t i = 0; i < nv; ++i) {
                float s = modeA0.vertexNormalDisp[i] * 0.35f;
                modeA0.vertexDisp3D[i] = {
                    static_cast<float>(mesh.normals[i].x * s),
                    static_cast<float>(mesh.normals[i].y * s),
                    static_cast<float>(mesh.normals[i].z * s)
                };
            }
            snapshot.modes.push_back(std::move(modeA0));

            // Coupled B(1,1) (Hardwood Back-plate coupled breathing resonance)
            const double radB11 = std::clamp(std::abs(evecs(0, 2) + 0.55 * evecs(1, 2) + evecs(2, 2)) * std::sqrt(M_b), 0.20, 0.85);
            AcousticModeData modeB11;
            modeB11.frequencyHz = f2Coupled;
            modeB11.omega = kTwoPi * f2Coupled;
            modeB11.dampingRate = std::clamp(0.024 * modeB11.omega, 3.0, 58.0);
            modeB11.leftGain = static_cast<float>(0.44 * radB11);
            modeB11.rightGain = static_cast<float>(0.40 * radB11);
            modeB11.isCavityMode = true;
            modeB11.isStatisticalTail = false;
            modeB11.vertexNormalDisp = makeCavityShape(-0.20, 0.72);
            modeB11.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});
            snapshot.modes.push_back(std::move(modeB11));
        }
    } else {
        AcousticModeData cav;
        cav.frequencyHz = fH;
        cav.omega = kTwoPi * fH;
        cav.dampingRate = std::clamp(0.022 * cav.omega, 2.5, 48.0);
        float cavGain = 0.58f;
        if (topModeIdx >= 0 && topModeIdx < static_cast<int>(snapshot.modes.size())) {
            const auto& refM = snapshot.modes[static_cast<size_t>(topModeIdx)];
            const float refRad = 0.5f * (std::abs(refM.leftGain) + std::abs(refM.rightGain));
            if (refRad > 1e-4f) {
                cavGain = std::min(0.58f, refRad * 1.6f);
            }
        }
        cav.leftGain = cavGain;
        cav.rightGain = cavGain;
        cav.isCavityMode = true;
        cav.isStatisticalTail = false;
        cav.vertexNormalDisp.assign(nv, 0.0f);
        cav.vertexDisp3D.assign(nv, Vec3f{0.0f, 0.0f, 0.0f});

        for (size_t i = 0; i < nv; ++i) {
            double du = mesh.uvCoords[i][0] - spec.cavity.soundholeU;
            double dv = mesh.uvCoords[i][1] - spec.cavity.soundholeV;
            double w = std::exp(-(du * du + dv * dv) / 0.14) * static_cast<double>(mob[i]);
            cav.vertexNormalDisp[i] = static_cast<float>(w);
            cav.vertexDisp3D[i] = {
                static_cast<float>(mesh.normals[i].x * w * 0.4),
                static_cast<float>(mesh.normals[i].y * w * 0.4),
                static_cast<float>(mesh.normals[i].z * w * 0.4)
            };
        }
        snapshot.modes.push_back(std::move(cav));
    }

    snapshot.hasCavityMode = true;
    snapshot.helmholtzFreqHz = fH;

    // Internal air column / box standing-wave cavity modes (FF-04) using shellBox (excludes neck)
    const Vec3 boxSize = shellBox.size();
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
            float p = static_cast<float>(std::cos(kPi * coord) * 0.65) * mob[i];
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
    const std::vector<float> mob = computeVertexFemMobility(mesh, snapshot);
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
            float val = static_cast<float>(std::sin(kx * u + ph) * std::cos(kz * w - ph) * 0.45) * mob[v];
            tail.vertexNormalDisp[v] = val;
        }

        snapshot.modes.push_back(std::move(tail));
        snapshot.tailModeCount++;
    }
}

} // namespace ff
