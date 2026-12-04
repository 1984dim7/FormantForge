#include "formant/fem/SparseFemSolver.hpp"
#include "formant/common/Types.hpp"
#include "formant/fem/CavityAndTail.hpp"
#include "formant/fem/HexElement.hpp"
#include "formant/fem/AcousticRadiation.hpp"
#include "formant/fem/PhysicalDamping.hpp"
#include "formant/fem/ShellElement.hpp"
#include "formant/fem/TetElement.hpp"

#include <Eigen/Dense>
#include <Eigen/SparseCore>
#include <Spectra/MatOp/SparseSymMatProd.h>
#include <Spectra/MatOp/SymShiftInvert.h>
#include <Spectra/SymGEigsShiftSolver.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <vector>

namespace ff {

ModalSnapshot SparseFemSolver::solve(const MeshData& mesh, const InstrumentSpec& spec) {
    auto t0 = std::chrono::steady_clock::now();
    ModalSnapshot snapshot;

    const int numVerts = static_cast<int>(mesh.vertices.size());
    if (numVerts < 4) return snapshot;

    const bool isShell = (mesh.topology == MeshTopologyKind::ThinShellAndRibs && !mesh.shellTriangles.empty());
    const int dofsPerNode = 3; // [w, theta_x, theta_y] for Shell; [u, v, w] for SolidTet

    // Pre-exclude isolated / decorative vertices not referenced by any structural element so they
    // cannot consume eigenvalue slots or introduce spurious near-zero DOFs.
    std::vector<uint8_t> usedVert(static_cast<size_t>(numVerts), 0);
    if (isShell) {
        for (const auto& tri : mesh.shellTriangles) {
            for (int k = 0; k < 3; ++k) {
                if (tri.v[k] >= 0 && tri.v[k] < numVerts) usedVert[static_cast<size_t>(tri.v[k])] = 1;
            }
        }
        for (const auto& rib : mesh.ribSegments) {
            if (rib.v0 >= 0 && rib.v0 < numVerts) usedVert[static_cast<size_t>(rib.v0)] = 1;
            if (rib.v1 >= 0 && rib.v1 < numVerts) usedVert[static_cast<size_t>(rib.v1)] = 1;
        }
    } else if (!mesh.hexes.empty()) {
        for (const auto& hex : mesh.hexes) {
            for (int k = 0; k < 8; ++k) {
                if (hex.v[k] >= 0 && hex.v[k] < numVerts) usedVert[static_cast<size_t>(hex.v[k])] = 1;
            }
        }
    } else {
        for (const auto& tet : mesh.tets) {
            for (int k = 0; k < 4; ++k) {
                if (tet.v[k] >= 0 && tet.v[k] < numVerts) usedVert[static_cast<size_t>(tet.v[k])] = 1;
            }
        }
    }

    std::vector<int> dofMap(static_cast<size_t>(numVerts) * dofsPerNode, -1);
    int freeDof = 0;
    for (int v = 0; v < numVerts; ++v) {
        if (usedVert[static_cast<size_t>(v)] == 0) continue;
        const uint8_t mask = (v < static_cast<int>(mesh.constrainedDofMask.size()))
            ? mesh.constrainedDofMask[static_cast<size_t>(v)]
            : ((v < static_cast<int>(mesh.pinnedVertices.size()) && mesh.pinnedVertices[static_cast<size_t>(v)] != 0) ? 0x07 : 0x00);
        for (int d = 0; d < dofsPerNode; ++d) {
            if ((mask & (1u << d)) == 0) {
                dofMap[static_cast<size_t>(v) * dofsPerNode + d] = freeDof++;
            }
        }
    }

    snapshot.dofCount = freeDof;
    if (freeDof < 12) return snapshot;

    std::vector<Eigen::Triplet<double>> tripsK;
    std::vector<Eigen::Triplet<double>> tripsM;
    std::array<std::array<double, 6>, 6> solidD{};
    bool hasSolidD = false;

    if (isShell) {
        tripsK.reserve(mesh.shellTriangles.size() * 81 + mesh.ribSegments.size() * 36);
        tripsM.reserve(mesh.shellTriangles.size() * 81 + mesh.ribSegments.size() * 36);

        Eigen::Matrix<double, 9, 9> Ke, Me;
        for (const auto& tri : mesh.shellTriangles) {
            Vec3 pts[3] = {
                mesh.vertices[static_cast<size_t>(tri.v[0])],
                mesh.vertices[static_cast<size_t>(tri.v[1])],
                mesh.vertices[static_cast<size_t>(tri.v[2])]
            };
            assembleMindlinShellElement(pts, tri.thickness, spec.material, Ke, Me);

            int ldofs[9];
            for (int a = 0; a < 3; ++a) {
                int vid = tri.v[a];
                ldofs[a * 3 + 0] = dofMap[static_cast<size_t>(vid) * 3 + 0];
                ldofs[a * 3 + 1] = dofMap[static_cast<size_t>(vid) * 3 + 1];
                ldofs[a * 3 + 2] = dofMap[static_cast<size_t>(vid) * 3 + 2];
            }
            for (int i = 0; i < 9; ++i) {
                if (ldofs[i] < 0) continue;
                for (int j = 0; j < 9; ++j) {
                    if (ldofs[j] < 0) continue;
                    double kv = Ke(i, j);
                    double mv = Me(i, j);
                    if (kv != 0.0) tripsK.emplace_back(ldofs[i], ldofs[j], kv);
                    if (mv != 0.0) tripsM.emplace_back(ldofs[i], ldofs[j], mv);
                }
            }
        }

        // Couple 1D structural rib stiffeners directly onto shared shell DOFs
        Eigen::Matrix<double, 6, 6> Krib, Mrib;
        for (const auto& rib : mesh.ribSegments) {
            assembleRibBeamElement(mesh.vertices[static_cast<size_t>(rib.v0)],
                                   mesh.vertices[static_cast<size_t>(rib.v1)],
                                   rib.width, rib.height, rib.stiffnessScale,
                                   spec.material, Krib, Mrib, rib.plateThickness, rib.flangeWidth);
            int ldofs[6] = {
                dofMap[static_cast<size_t>(rib.v0) * 3 + 0],
                dofMap[static_cast<size_t>(rib.v0) * 3 + 1],
                dofMap[static_cast<size_t>(rib.v0) * 3 + 2],
                dofMap[static_cast<size_t>(rib.v1) * 3 + 0],
                dofMap[static_cast<size_t>(rib.v1) * 3 + 1],
                dofMap[static_cast<size_t>(rib.v1) * 3 + 2]
            };
            for (int i = 0; i < 6; ++i) {
                if (ldofs[i] < 0) continue;
                for (int j = 0; j < 6; ++j) {
                    if (ldofs[j] < 0) continue;
                    double kv = Krib(i, j);
                    double mv = Mrib(i, j);
                    if (kv != 0.0) tripsK.emplace_back(ldofs[i], ldofs[j], kv);
                    if (mv != 0.0) tripsM.emplace_back(ldofs[i], ldofs[j], mv);
                }
            }
        }
    } else {
        if (mesh.tets.empty() && mesh.hexes.empty()) return snapshot;
        solidD = buildOrthotropicElasticity(spec.material);
        hasSolidD = true;
        const auto& D = solidD;
        const double rho = spec.material.densityKgM3;

        // Scatter an element (nn nodes, 3 DOF each) into the triplet lists, skipping pinned DOFs.
        auto scatter = [&](const auto& Ke, const auto& Me, const int* nodes, int nn) {
            int ldofs[24];
            for (int a = 0; a < nn; ++a) {
                for (int d = 0; d < 3; ++d) ldofs[a * 3 + d] = dofMap[static_cast<size_t>(nodes[a]) * 3 + d];
            }
            for (int i = 0; i < nn * 3; ++i) {
                if (ldofs[i] < 0) continue;
                for (int j = 0; j < nn * 3; ++j) {
                    if (ldofs[j] < 0) continue;
                    const double kv = Ke(i, j);
                    const double mv = Me(i, j);
                    if (kv != 0.0) tripsK.emplace_back(ldofs[i], ldofs[j], kv);
                    if (mv != 0.0) tripsM.emplace_back(ldofs[i], ldofs[j], mv);
                }
            }
        };

        Eigen::Matrix<double, 12, 12> Ke4, Me4;
        auto addTet = [&](const int v[4]) {
            Vec3 pts[4] = {
                mesh.vertices[static_cast<size_t>(v[0])],
                mesh.vertices[static_cast<size_t>(v[1])],
                mesh.vertices[static_cast<size_t>(v[2])],
                mesh.vertices[static_cast<size_t>(v[3])]
            };
            assembleTetElement(pts, D, rho, 0.35, Ke4, Me4);
            scatter(Ke4, Me4, v, 4);
        };

        if (!mesh.hexes.empty()) {
            // Bricks with incompatible modes (no bending locking). A degenerate or inverted brick falls back to the
            // six tetrahedra it is made of.
            static constexpr int kSplit[6][4] = {{0, 1, 3, 7}, {0, 1, 7, 5}, {0, 4, 5, 7},
                                                 {0, 4, 7, 6}, {0, 2, 6, 7}, {0, 2, 3, 7}};
            tripsK.reserve(mesh.hexes.size() * 576);
            tripsM.reserve(mesh.hexes.size() * 576);
            Eigen::Matrix<double, 24, 24> Ke8, Me8;
            for (const auto& hex : mesh.hexes) {
                Vec3 pts[8];
                for (int i = 0; i < 8; ++i) pts[i] = mesh.vertices[static_cast<size_t>(hex.v[i])];
                bool distinct = true;
                for (int i = 0; i < 8 && distinct; ++i) {
                    for (int j = i + 1; j < 8; ++j) {
                        if (hex.v[i] == hex.v[j]) {
                            distinct = false;
                            break;
                        }
                    }
                }
                if (distinct && assembleHexElement(pts, D, rho, 0.35, Ke8, Me8)) {
                    scatter(Ke8, Me8, hex.v, 8);
                } else {
                    for (const auto& s : kSplit) {
                        const int tv[4] = {hex.v[s[0]], hex.v[s[1]], hex.v[s[2]], hex.v[s[3]]};
                        addTet(tv);
                    }
                }
            }
        } else {
            tripsK.reserve(mesh.tets.size() * 144);
            tripsM.reserve(mesh.tets.size() * 144);
            for (const auto& tet : mesh.tets) addTet(tet.v);
        }
    }

    Eigen::SparseMatrix<double> K(freeDof, freeDof);
    Eigen::SparseMatrix<double> M(freeDof, freeDof);
    K.setFromTriplets(tripsK.begin(), tripsK.end());
    M.setFromTriplets(tripsM.begin(), tripsM.end());

    // Compute average diagonal of M for numerical regularization against isolated nodes
    double avgDiagM = 0.0;
    for (int i = 0; i < freeDof; ++i) {
        avgDiagM += M.coeff(i, i);
    }
    avgDiagM = std::max(avgDiagM / static_cast<double>(freeDof), 1e-12);
    double epsM = avgDiagM * 1e-7;
    double epsK = epsM * 1e-2;
    for (int i = 0; i < freeDof; ++i) {
        if (M.coeff(i, i) < epsM) M.coeffRef(i, i) += epsM;
        if (K.coeff(i, i) <= 0.0) K.coeffRef(i, i) += epsK;
    }
    K.makeCompressed();
    M.makeCompressed();

    // Request lowest audible modes using Spectra Shift-Invert Lanczos
    int maxReq = std::clamp(spec.maxFemModes, 8, 120);
    int nev = std::min(maxReq + 8, freeDof - 2);
    int ncv = std::min(freeDof, std::max(2 * nev + 10, nev + 24));
    if (nev <= 0 || ncv <= nev) return snapshot;

    // Dynamic negative shift scaled from spec.minFreqHz ensures (K - sigma M) stays SPD & well-conditioned
    const double shiftFreqHz = std::clamp(spec.minFreqHz * 0.5, 5.0, 200.0);
    const double sigma = -std::pow(kTwoPi * shiftFreqHz, 2.0);
    using OpType = Spectra::SymShiftInvert<double, Eigen::Sparse, Eigen::Sparse>;
    using BOpType = Spectra::SparseSymMatProd<double>;

    OpType op(K, M);
    BOpType Bop(M);

    Spectra::SymGEigsShiftSolver<OpType, BOpType, Spectra::GEigsMode::ShiftInvert> eigs(op, Bop, nev, ncv, sigma);
    eigs.init();
    int nconv = eigs.compute(Spectra::SortRule::LargestMagn, 1000, 1e-8, Spectra::SortRule::SmallestAlge);

    if (eigs.info() != Spectra::CompInfo::Successful && nconv <= 0) {
        auto t1 = std::chrono::steady_clock::now();
        snapshot.solveTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return snapshot;
    }

    Eigen::VectorXd evals = eigs.eigenvalues();
    Eigen::MatrixXd evecs = eigs.eigenvectors();

    // Sort eigenvalues ascending (SmallestAlge may already do this, ensure strictly sorted)
    std::vector<int> order(static_cast<size_t>(evals.size()));
    for (int i = 0; i < evals.size(); ++i) order[static_cast<size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return evals(a) < evals(b); });

    // Virtual stereo microphone positions for Rayleigh / unbaffled KHI radiation transfer
    Vec3 meshCenter = mesh.bbox.center();
    double span = std::max(mesh.bbox.size().norm(), 0.35);
    double micDist = span * std::clamp(spec.micDistanceRatio, 0.25, 3.0);
    double micAng = std::clamp(spec.micAngleDeg, 0.0, 90.0) * (kPi / 180.0);
    double micY = span * std::clamp(spec.micHeightRatio, -0.5, 1.5);
    Vec3 micL = spec.useExplicitMicPositions
        ? (meshCenter + Vec3{spec.explicitMicLM[0], spec.explicitMicLM[1], spec.explicitMicLM[2]})
        : (meshCenter + Vec3{-micDist * std::sin(micAng), micY, micDist * std::cos(micAng)});
    Vec3 micR = spec.useExplicitMicPositions
        ? (meshCenter + Vec3{spec.explicitMicRM[0], spec.explicitMicRM[1], spec.explicitMicRM[2]})
        : (meshCenter + Vec3{ micDist * std::sin(micAng), micY, micDist * std::cos(micAng)});

    // Build M-orthonormal basis of true nullspace rigid-body modes (filtered by Rayleigh quotient so
    // constrained boundary modes are never misclassified as rigid body).
    std::vector<Eigen::VectorXd> rigidBasis;
    {
        const double rigidMaxOmegaSq = std::pow(kTwoPi * std::max(spec.minFreqHz * 0.5, 5.0), 2.0);
        const int numCand = isShell ? 3 : 6;
        for (int c = 0; c < numCand; ++c) {
            Eigen::VectorXd cand = Eigen::VectorXd::Zero(freeDof);
            for (int v = 0; v < numVerts; ++v) {
                const Vec3& vp = mesh.vertices[static_cast<size_t>(v)];
                const Vec3 r = vp - meshCenter;
                double vals[3]{0.0, 0.0, 0.0};
                if (isShell) {
                    if (c == 0) { vals[0] = 1.0; }
                    else if (c == 1) { vals[0] = r.x; vals[1] = -1.0; }
                    else { vals[0] = r.z; vals[2] = -1.0; }
                } else {
                    if (c == 0) vals[0] = 1.0;
                    else if (c == 1) vals[1] = 1.0;
                    else if (c == 2) vals[2] = 1.0;
                    else if (c == 3) { vals[1] = -r.z; vals[2] = r.y; }
                    else if (c == 4) { vals[0] = r.z; vals[2] = -r.x; }
                    else { vals[0] = -r.y; vals[1] = r.x; }
                }
                for (int d = 0; d < 3; ++d) {
                    const int gd = dofMap[static_cast<size_t>(v) * 3 + static_cast<size_t>(d)];
                    if (gd >= 0) cand(gd) = vals[d];
                }
            }
            const Eigen::VectorXd mCand = M * cand;
            const double rawNormSq = cand.dot(mCand);
            if (rawNormSq <= 1e-20) continue;
            const double rayleighLambda = cand.dot(K * cand) / rawNormSq;
            if (rayleighLambda > rigidMaxOmegaSq) continue;

            for (const auto& rk : rigidBasis) {
                const double proj = rk.dot(mCand);
                cand -= proj * rk;
            }
            const Eigen::VectorXd mOrth = M * cand;
            const double normSq = cand.dot(mOrth);
            if (normSq > 1e-16 * rawNormSq) {
                rigidBasis.push_back(cand / std::sqrt(normSq));
            }
        }
    }

    const double minLambda = std::pow(kTwoPi * std::max(spec.minFreqHz * 0.2, 0.7), 2.0);
    constexpr double cAir = kSpeedOfSoundMps;
    constexpr double rhoAir = kAirDensityKgM3;
    double maxRad = 0.0;
    RadiationPatchData radPatches;
    if (spec.usePhysicalRadiation) {
        radPatches = precomputeRadiationPatches(mesh);
    }

    for (int idx : order) {
        if (static_cast<int>(snapshot.modes.size()) >= maxReq) break;
        double lambda = evals(idx);
        if (lambda <= minLambda) continue; // Rigid-body mode
        if (!rigidBasis.empty()) {
            const Eigen::VectorXd phi = evecs.col(idx);
            const Eigen::VectorXd mPhi = M * phi;
            const double normSqM = std::max(phi.dot(mPhi), 1e-30);
            double rigidPart = 0.0;
            for (const auto& rk : rigidBasis) {
                const double proj = rk.dot(mPhi);
                rigidPart += proj * proj;
            }
            if (rigidPart / normSqM > 0.75) continue;
        }
        double omega = std::sqrt(lambda);
        double freqHz = omega / kTwoPi;
        if (freqHz < spec.minFreqHz || freqHz > spec.maxFreqHz) continue;

        AcousticModeData mode;
        mode.omega = omega;
        mode.frequencyHz = freqHz;
        if (spec.usePhysicalDamping) {
            if (isShell) {
                double sumTraceSq = 0.0;
                double sumDet = 0.0;
                for (const auto& st : mesh.shellTriangles) {
                    const Vec3 pts[3] = {
                        mesh.vertices[static_cast<size_t>(st.v[0])],
                        mesh.vertices[static_cast<size_t>(st.v[1])],
                        mesh.vertices[static_cast<size_t>(st.v[2])]
                    };
                    Eigen::Matrix<double, 9, 1> ue = Eigen::Matrix<double, 9, 1>::Zero();
                    for (int k = 0; k < 3; ++k) {
                        for (int d = 0; d < 3; ++d) {
                            const int gd = dofMap[static_cast<size_t>(st.v[k]) * 3 + static_cast<size_t>(d)];
                            if (gd >= 0) ue(3 * k + d) = evecs(gd, idx);
                        }
                    }
                    accumulateShellModeCurvature(pts, st.thickness, spec.material, ue, sumTraceSq, sumDet);
                }
                const double participation = (sumTraceSq > 1e-30 || std::abs(sumDet) > 1e-30)
                    ? plateThermoelasticParticipation(spec.material.poissonRatio, sumTraceSq, sumDet)
                    : ((1.0 + spec.material.poissonRatio) / (1.0 - spec.material.poissonRatio));
                const double dRate = computePhysicalDampingRate(
                    freqHz, spec.lengthM, spec.widthM, spec.thicknessM, spec.material, true, participation);
                mode.dampingRate = std::clamp(dRate, 1e-4, omega * 0.25);
            } else if (!mesh.hexes.empty() && hasSolidD) {
                double sumTrSigmaSq = 0.0;
                double sumStrainEnergy2 = 0.0;
                double sumGradTrSigmaSq = 0.0;
                for (const auto& hex : mesh.hexes) {
                    Vec3 pts[8];
                    Eigen::Matrix<double, 24, 1> ue = Eigen::Matrix<double, 24, 1>::Zero();
                    for (int k = 0; k < 8; ++k) {
                        pts[k] = mesh.vertices[static_cast<size_t>(hex.v[k])];
                        for (int d = 0; d < 3; ++d) {
                            const int gd = dofMap[static_cast<size_t>(hex.v[k]) * 3 + static_cast<size_t>(d)];
                            if (gd >= 0) ue(3 * k + d) = evecs(gd, idx);
                        }
                    }
                    accumulateHexModeThermoelastic(pts, solidD, ue, sumTrSigmaSq, sumStrainEnergy2, sumGradTrSigmaSq);
                }
                const double EMod = std::max(spec.material.youngsModulusPa, 1.0e6);
                const double p3d = (sumStrainEnergy2 > 1e-30)
                    ? std::clamp(sumTrSigmaSq / (EMod * sumStrainEnergy2), 0.0, 3.0)
                    : 1.0;
                const double hMin = 0.5 * std::min({spec.thicknessM, spec.widthM, spec.lengthM});
                const double hMax = 2.0 * std::max({spec.thicknessM, spec.widthM, spec.lengthM});
                const double hEff = (sumGradTrSigmaSq > 1e-30 && sumTrSigmaSq > 1e-30)
                    ? std::clamp(std::sqrt(12.0 * sumTrSigmaSq / sumGradTrSigmaSq), hMin, hMax)
                    : spec.thicknessM;
                const double etaTed = p3d * thermoelasticLossBeam(freqHz, hEff, spec.material);
                const double etaInt = std::max(0.0, spec.material.intrinsicLossFactor);
                const double sigmaRad = unbaffledRadiationEfficiency(
                    freqHz, spec.lengthM, spec.widthM, spec.thicknessM, spec.material, false);
                const double etaRad = radiationLossFactor(
                    freqHz, sigmaRad, spec.material.densityKgM3, spec.thicknessM);
                const double dRate = kPi * freqHz * (etaTed + etaInt + etaRad);
                mode.dampingRate = std::clamp(dRate, 1e-4, omega * 0.25);
            } else {
                const double dRate = computePhysicalDampingRate(
                    freqHz, spec.lengthM, spec.widthM, spec.thicknessM, spec.material, false, 1.0);
                mode.dampingRate = std::clamp(dRate, 1e-4, omega * 0.25);
            }
        } else {
            double dRate = 0.5 * (spec.material.rayleighAlpha + spec.material.rayleighBeta * lambda);
            mode.dampingRate = std::clamp(dRate, 0.08, omega * 0.25);
        }

        mode.vertexNormalDisp.assign(static_cast<size_t>(numVerts), 0.0f);
        mode.vertexDisp3D.assign(static_cast<size_t>(numVerts), Vec3f{0.0f, 0.0f, 0.0f});

        double maxNormDisp = 1e-12;
        for (int v = 0; v < numVerts; ++v) {
            if (isShell) {
                int dw = dofMap[static_cast<size_t>(v) * 3 + 0];
                double w = (dw >= 0) ? evecs(dw, idx) : 0.0;
                mode.vertexNormalDisp[static_cast<size_t>(v)] = static_cast<float>(w);
                mode.vertexDisp3D[static_cast<size_t>(v)] = {
                    static_cast<float>(mesh.normals[static_cast<size_t>(v)].x * w),
                    static_cast<float>(mesh.normals[static_cast<size_t>(v)].y * w),
                    static_cast<float>(mesh.normals[static_cast<size_t>(v)].z * w)
                };
                maxNormDisp = std::max(maxNormDisp, std::abs(w));
            } else {
                int dx = dofMap[static_cast<size_t>(v) * 3 + 0];
                int dy = dofMap[static_cast<size_t>(v) * 3 + 1];
                int dz = dofMap[static_cast<size_t>(v) * 3 + 2];
                Vec3 u{
                    dx >= 0 ? evecs(dx, idx) : 0.0,
                    dy >= 0 ? evecs(dy, idx) : 0.0,
                    dz >= 0 ? evecs(dz, idx) : 0.0
                };
                double un = u.dot(mesh.normals[static_cast<size_t>(v)]);
                mode.vertexNormalDisp[static_cast<size_t>(v)] = static_cast<float>(un);
                mode.vertexDisp3D[static_cast<size_t>(v)] = {
                    static_cast<float>(u.x), static_cast<float>(u.y), static_cast<float>(u.z)
                };
                maxNormDisp = std::max(maxNormDisp, std::abs(un));
            }
        }

        mode.eigenvectorScale = maxNormDisp;
        double invMax = 1.0 / maxNormDisp;
        for (int v = 0; v < numVerts; ++v) {
            mode.vertexNormalDisp[static_cast<size_t>(v)] *= static_cast<float>(invMax);
            mode.vertexDisp3D[static_cast<size_t>(v)].x *= static_cast<float>(invMax);
            mode.vertexDisp3D[static_cast<size_t>(v)].y *= static_cast<float>(invMax);
            mode.vertexDisp3D[static_cast<size_t>(v)].z *= static_cast<float>(invMax);
        }

        // Precomputed Acoustic Transfer (Unbaffled Pade KHI or legacy Rayleigh integral)
        double radL = 0.0;
        double radR = 0.0;
        if (spec.usePhysicalRadiation) {
            const std::complex<double> pL = computeUnbaffledModeTransfer(
                mesh, radPatches, mode.vertexDisp3D, omega, micL, rhoAir, cAir);
            const std::complex<double> pR = computeUnbaffledModeTransfer(
                mesh, radPatches, mode.vertexDisp3D, omega, micR, rhoAir, cAir);
            auto signedMagnitude = [&](const std::complex<double>& p, const Vec3& micPos) -> double {
                const double dist = std::max((micPos - meshCenter).norm(), 0.01);
                const std::complex<double> pUnwrapped = p * std::polar(1.0, (omega / cAir) * dist);
                const double sgn = (std::abs(pUnwrapped.imag()) >= std::abs(pUnwrapped.real()))
                    ? (pUnwrapped.imag() >= 0.0 ? 1.0 : -1.0)
                    : (pUnwrapped.real() >= 0.0 ? 1.0 : -1.0);
                return sgn * std::abs(p);
            };
            radL = signedMagnitude(pL, micL);
            radR = signedMagnitude(pR, micR);
        } else {
            std::complex<double> pL(0.0, 0.0);
            std::complex<double> pR(0.0, 0.0);
            double kWave = omega / cAir;
            for (const auto& st : mesh.surfaceTriangles) {
                if (!st.isRadiatingStructural) continue;
                Vec3 centroid = (mesh.vertices[static_cast<size_t>(st.v[0])] +
                                 mesh.vertices[static_cast<size_t>(st.v[1])] +
                                 mesh.vertices[static_cast<size_t>(st.v[2])]) * (1.0 / 3.0);
                double unAvg = (mode.vertexNormalDisp[static_cast<size_t>(st.v[0])] +
                                mode.vertexNormalDisp[static_cast<size_t>(st.v[1])] +
                                mode.vertexNormalDisp[static_cast<size_t>(st.v[2])]) / 3.0;
                double dL = std::max((micL - centroid).norm(), 0.08);
                double dR = std::max((micR - centroid).norm(), 0.08);
                std::complex<double> jw(0.0, omega * rhoAir / kTwoPi);
                pL += jw * std::exp(std::complex<double>(0.0, -kWave * dL)) * (unAvg * st.area / dL);
                pR += jw * std::exp(std::complex<double>(0.0, -kWave * dR)) * (unAvg * st.area / dR);
            }
            radL = std::max(std::abs(pL), 1e-6);
            radR = std::max(std::abs(pR), 1e-6);
        }
        mode.leftGain = static_cast<float>(radL);
        mode.rightGain = static_cast<float>(radR);
        maxRad = std::max({maxRad, std::abs(radL), std::abs(radR)});

        snapshot.modes.push_back(std::move(mode));
        snapshot.femModeCount++;
    }

    if (!spec.usePhysicalRadiation && maxRad > 1e-12) {
        float invRad = static_cast<float>(1.0 / maxRad);
        for (auto& m : snapshot.modes) {
            m.leftGain *= invRad;
            m.rightGain *= invRad;
        }
    }

    // Add Helmholtz air cavity mode & Weyl statistical high-frequency tail
    appendHelmholtzCavityMode(mesh, spec, snapshot);
    appendWeylStatisticalTail(mesh, spec, snapshot);

    std::sort(snapshot.modes.begin(), snapshot.modes.end(),
              [](const AcousticModeData& a, const AcousticModeData& b) {
                  return a.frequencyHz < b.frequencyHz;
              });

    auto t1 = std::chrono::steady_clock::now();
    snapshot.solveTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return snapshot;
}

} // namespace ff
