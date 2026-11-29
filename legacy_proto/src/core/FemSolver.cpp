#include "FemSolver.hpp"

#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <iostream>
#include <numeric>

namespace ff {

namespace {

// Invert 3x3 matrix; returns determinant (0 if singular)
double invert3x3(const double m[3][3], double inv[3][3]) {
    double det = m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2])
               - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
               + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (std::abs(det) < 1e-22) return 0.0;
    double invDet = 1.0 / det;

    inv[0][0] =  (m[1][1] * m[2][2] - m[2][1] * m[1][2]) * invDet;
    inv[0][1] = -(m[0][1] * m[2][2] - m[0][2] * m[2][1]) * invDet;
    inv[0][2] =  (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * invDet;
    inv[1][0] = -(m[1][0] * m[2][2] - m[1][2] * m[2][0]) * invDet;
    inv[1][1] =  (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * invDet;
    inv[1][2] = -(m[0][0] * m[1][2] - m[1][0] * m[0][2]) * invDet;
    inv[2][0] =  (m[1][0] * m[2][1] - m[2][0] * m[1][1]) * invDet;
    inv[2][1] = -(m[0][0] * m[2][1] - m[2][0] * m[0][1]) * invDet;
    inv[2][2] =  (m[0][0] * m[1][1] - m[1][0] * m[0][1]) * invDet;
    return det;
}

// Assemble 12x12 element stiffness matrix Ke and consistent+lumped mass matrix Me
// for a 4-node linear tetrahedron (P1 element).
void computeTetMatrices(const Vec3 p[4],
                        const std::array<std::array<double, 6>, 6>& D,
                        double density,
                        double lumpedBlend,
                        double Ke[12][12],
                        double Me[12][12]) {
    for (int i = 0; i < 12; ++i) {
        for (int j = 0; j < 12; ++j) {
            Ke[i][j] = 0.0;
            Me[i][j] = 0.0;
        }
    }

    // Jacobian J = [p1-p0, p2-p0, p3-p0] (columns)
    double J[3][3] = {
        {p[1].x - p[0].x, p[2].x - p[0].x, p[3].x - p[0].x},
        {p[1].y - p[0].y, p[2].y - p[0].y, p[3].y - p[0].y},
        {p[1].z - p[0].z, p[2].z - p[0].z, p[3].z - p[0].z}
    };
    double Jinv[3][3];
    double detJ = invert3x3(J, Jinv);
    double volume = std::abs(detJ) / 6.0;
    if (volume < 1e-18) return;

    // Shape function gradients grad(N_a) = [dN/dx, dN/dy, dN/dz]
    // For reference tet: N1=xi, N2=eta, N3=zeta, N0=1-xi-eta-zeta
    // grad_x(N_k) = J^{-T} * grad_xi(N_k), so rows of Jinv give grad_x(N_1), grad_x(N_2), grad_x(N_3)
    double grad[4][3];
    for (int c = 0; c < 3; ++c) {
        grad[1][c] = Jinv[0][c];
        grad[2][c] = Jinv[1][c];
        grad[3][c] = Jinv[2][c];
        grad[0][c] = -(grad[1][c] + grad[2][c] + grad[3][c]);
    }

    // Strain-displacement matrix B (6 x 12)
    // Strain order: [exx, eyy, ezz, gamma_xy, gamma_yz, gamma_zx]
    double B[6][12] = {};
    for (int a = 0; a < 4; ++a) {
        int col = a * 3;
        double bx = grad[a][0];
        double by = grad[a][1];
        double bz = grad[a][2];

        B[0][col + 0] = bx;
        B[1][col + 1] = by;
        B[2][col + 2] = bz;

        B[3][col + 0] = by;
        B[3][col + 1] = bx;

        B[4][col + 1] = bz;
        B[4][col + 2] = by;

        B[5][col + 0] = bz;
        B[5][col + 2] = bx;
    }

    // DB = D * B (6 x 12)
    double DB[6][12] = {};
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 12; ++j) {
            double s = 0.0;
            for (int k = 0; k < 6; ++k) {
                s += D[i][k] * B[k][j];
            }
            DB[i][j] = s;
        }
    }

    // Ke = volume * B^T * DB
    for (int i = 0; i < 12; ++i) {
        for (int j = i; j < 12; ++j) {
            double s = 0.0;
            for (int k = 0; k < 6; ++k) {
                s += B[k][i] * DB[k][j];
            }
            double val = volume * s;
            Ke[i][j] = val;
            Ke[j][i] = val;
        }
    }

    // Mass matrix: blend of consistent (rho*V/20 * (1 + delta_ab)) and lumped (rho*V/4 * delta_ab)
    double elemMass = density * volume;
    double wCons = 1.0 - lumpedBlend;
    double wLump = lumpedBlend;

    for (int a = 0; a < 4; ++a) {
        for (int b = 0; b < 4; ++b) {
            double mCons = (a == b) ? (elemMass / 10.0) : (elemMass / 20.0);
            double mLump = (a == b) ? (elemMass / 4.0) : 0.0;
            double mVal = wCons * mCons + wLump * mLump;
            for (int d = 0; d < 3; ++d) {
                Me[a * 3 + d][b * 3 + d] = mVal;
            }
        }
    }
}

} // namespace

void ModalModel::computeStrikeGains(int vertexId, const Vec3& strikeDir,
                                    std::vector<float>& outGainsL,
                                    std::vector<float>& outGainsR) const {
    outGainsL.resize(modes.size());
    outGainsR.resize(modes.size());
    if (modes.empty() || mesh.vertices.empty()) return;

    int clampedVid = std::clamp(vertexId, 0, static_cast<int>(mesh.vertices.size()) - 1);
    Vec3 dir = strikeDir.normalized();
    if (dir.lengthSq() < 1e-6) dir = {0.0, 0.0, -1.0};

    for (size_t i = 0; i < modes.size(); ++i) {
        const auto& m = modes[i];
        const auto& phi = m.shape[clampedVid];
        // Modal excitation amplitude: phi_i(x_strike) . f_dir
        double coupling = phi.x * dir.x + phi.y * dir.y + phi.z * dir.z;
        // Also add a small isotropic component from tangential impact friction
        double mag = std::sqrt(phi.x * phi.x + phi.y * phi.y + phi.z * phi.z);
        double effCoupling = coupling + 0.15 * (coupling >= 0.0 ? mag : -mag);

        outGainsL[i] = static_cast<float>(effCoupling * m.radiationL);
        outGainsR[i] = static_cast<float>(effCoupling * m.radiationR);
    }
}

std::shared_ptr<ModalModel> FemSolver::solve(const TetMesh& mesh,
                                             const Material& material,
                                             const ShapeParams& shapeParams,
                                             const FemSolveOptions& options) {
    auto t0 = std::chrono::steady_clock::now();

    auto model = std::make_shared<ModalModel>();
    model->mesh = mesh;
    model->material = material;
    model->shapeParams = shapeParams;

    int numVerts = static_cast<int>(mesh.vertices.size());
    model->totalDof = numVerts * 3;
    if (numVerts == 0 || mesh.tets.empty()) return model;

    // Map free vertices to compressed DOF indices
    std::vector<int> dofMap(numVerts * 3, -1);
    int freeDof = 0;
    for (int v = 0; v < numVerts; ++v) {
        bool fixed = (v < static_cast<int>(mesh.fixedVertices.size())) && mesh.fixedVertices[v];
        if (!fixed) {
            dofMap[v * 3 + 0] = freeDof++;
            dofMap[v * 3 + 1] = freeDof++;
            dofMap[v * 3 + 2] = freeDof++;
        }
    }
    model->freeDof = freeDof;
    if (freeDof < 6) return model;

    // Column-major dense matrices for LAPACK dsygvx_ (only lower triangle needed)
    std::vector<double> K(static_cast<size_t>(freeDof) * freeDof, 0.0);
    std::vector<double> M(static_cast<size_t>(freeDof) * freeDof, 0.0);

    auto D = material.computeElasticityMatrix();

    for (const auto& tet : mesh.tets) {
        Vec3 p[4] = {
            mesh.vertices[tet.v[0]],
            mesh.vertices[tet.v[1]],
            mesh.vertices[tet.v[2]],
            mesh.vertices[tet.v[3]]
        };
        double Ke[12][12];
        double Me[12][12];
        computeTetMatrices(p, D, material.density, options.lumpedMassBlend, Ke, Me);

        int localDofs[12];
        for (int a = 0; a < 4; ++a) {
            int vid = tet.v[a];
            localDofs[a * 3 + 0] = dofMap[vid * 3 + 0];
            localDofs[a * 3 + 1] = dofMap[vid * 3 + 1];
            localDofs[a * 3 + 2] = dofMap[vid * 3 + 2];
        }

        for (int i = 0; i < 12; ++i) {
            int gi = localDofs[i];
            if (gi < 0) continue;
            for (int j = 0; j < 12; ++j) {
                int gj = localDofs[j];
                if (gj < 0 || gj > gi) continue; // Fill lower triangle (gi >= gj) in col-major
                size_t idx = static_cast<size_t>(gj) * freeDof + gi;
                K[idx] += Ke[i][j];
                M[idx] += Me[i][j];
            }
        }
    }

    // Add tiny diagonal regularization to M for numerical safety against degenerate vertices
    double avgDiagM = 0.0;
    for (int i = 0; i < freeDof; ++i) {
        avgDiagM += M[static_cast<size_t>(i) * freeDof + i];
    }
    avgDiagM = std::max(avgDiagM / freeDof, 1e-12);
    for (int i = 0; i < freeDof; ++i) {
        size_t diag = static_cast<size_t>(i) * freeDof + i;
        if (M[diag] < avgDiagM * 1e-9) M[diag] = avgDiagM * 1e-9;
    }

    // Solve generalized eigenvalue problem K * phi = lambda * M * phi using Accelerate dsygvx_
    // We request indices 1 .. min(freeDof, maxModes + 8) so we capture rigid modes + audible modes
    __LAPACK_int itype = 1;
    char jobz = 'V';
    char range = 'I';
    char uplo = 'L';
    __LAPACK_int n = static_cast<__LAPACK_int>(freeDof);
    __LAPACK_int lda = n;
    __LAPACK_int ldb = n;
    double vl = 0.0, vu = 0.0;
    __LAPACK_int il = 1;
    __LAPACK_int iu = static_cast<__LAPACK_int>(std::min(freeDof, options.maxModes + 10));
    double abstol = 1e-10;
    __LAPACK_int mFound = 0;

    std::vector<double> W(freeDof, 0.0);
    __LAPACK_int numCols = iu - il + 1;
    std::vector<double> Z(static_cast<size_t>(freeDof) * numCols, 0.0);
    __LAPACK_int ldz = n;

    // Workspace query
    double workQuery = 0.0;
    __LAPACK_int lwork = -1;
    std::vector<__LAPACK_int> iwork(5 * freeDof, 0);
    std::vector<__LAPACK_int> ifail(freeDof, 0);
    __LAPACK_int info = 0;

    dsygvx_(&itype, &jobz, &range, &uplo, &n, K.data(), &lda, M.data(), &ldb,
            &vl, &vu, &il, &iu, &abstol, &mFound, W.data(), Z.data(), &ldz,
            &workQuery, &lwork, iwork.data(), ifail.data(), &info);

    lwork = std::max(static_cast<__LAPACK_int>(workQuery), 8 * n);
    std::vector<double> work(lwork, 0.0);

    dsygvx_(&itype, &jobz, &range, &uplo, &n, K.data(), &lda, M.data(), &ldb,
            &vl, &vu, &il, &iu, &abstol, &mFound, W.data(), Z.data(), &ldz,
            work.data(), &lwork, iwork.data(), ifail.data(), &info);

    if (info != 0 || mFound <= 0) {
        auto t1 = std::chrono::steady_clock::now();
        model->solveTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return model;
    }

    // Precompute Acoustic Transfer (PAT) via Rayleigh surface integral
    Vec3 meshCenter = (mesh.bboxMin + mesh.bboxMax) * 0.5;
    Vec3 micL = meshCenter + options.micLeft;
    Vec3 micR = meshCenter + options.micRight;

    double maxRad = 0.0;
    model->modes.reserve(std::min(static_cast<int>(mFound), options.maxModes));

    for (int k = 0; k < mFound && static_cast<int>(model->modes.size()) < options.maxModes; ++k) {
        double lambda = W[k];
        if (lambda <= 1.0) continue; // Rigid-body mode (omega ~ 0)
        double omega = std::sqrt(lambda);
        double freqHz = omega / kTwoPi;
        if (freqHz < options.minFreqHz || freqHz > options.maxFreqHz) continue;

        AcousticMode mode;
        mode.omega = omega;
        mode.frequencyHz = freqHz;

        // Rayleigh damping: d_i = 0.5 * (alpha + beta * omega^2)
        // Clamped to keep audible resonance physically plausible
        double dRate = 0.5 * (material.rayleighAlpha + material.rayleighBeta * lambda);
        mode.dampingRate = std::clamp(dRate, 0.08, omega * 0.25);

        mode.shape.assign(numVerts, Vec3f{0.0f, 0.0f, 0.0f});
        const double* col = &Z[static_cast<size_t>(k) * freeDof];
        for (int v = 0; v < numVerts; ++v) {
            int dx = dofMap[v * 3 + 0];
            if (dx >= 0) {
                mode.shape[v] = Vec3f{
                    static_cast<float>(col[dx + 0]),
                    static_cast<float>(col[dx + 1]),
                    static_cast<float>(col[dx + 2])
                };
            }
        }

        // Rayleigh integral acoustic radiation transfer to virtual stereo microphones
        double waveNum = omega / kSpeedOfSound;
        std::complex<double> pL(0.0, 0.0);
        std::complex<double> pR(0.0, 0.0);
        double surfaceRms = 0.0;

        for (const auto& tri : mesh.surfaceTris) {
            const auto& s0 = mode.shape[tri.v[0]];
            const auto& s1 = mode.shape[tri.v[1]];
            const auto& s2 = mode.shape[tri.v[2]];
            Vec3 avgDisp{
                (s0.x + s1.x + s2.x) / 3.0,
                (s0.y + s1.y + s2.y) / 3.0,
                (s0.z + s1.z + s2.z) / 3.0
            };
            double un = avgDisp.dot(tri.normal);
            double weight = un * tri.area;
            surfaceRms += weight * weight;

            double rL = std::max((micL - tri.centroid).length(), 0.05);
            double rR = std::max((micR - tri.centroid).length(), 0.05);

            double phaseL = -waveNum * rL;
            double phaseR = -waveNum * rR;

            pL += std::complex<double>(std::cos(phaseL), std::sin(phaseL)) * (weight / rL);
            pR += std::complex<double>(std::cos(phaseR), std::sin(phaseR)) * (weight / rR);
        }

        // Far-field pressure amplitude proportional to omega * |integral|
        // Blend small near-field dipole floor so antisymmetric modes remain audible
        double radScale = (kAirDensity / kTwoPi) * omega;
        double nearFloor = 0.12 * std::sqrt(surfaceRms) * std::sqrt(omega);
        mode.radiationL = radScale * std::abs(pL) + nearFloor;
        mode.radiationR = radScale * std::abs(pR) + nearFloor;

        maxRad = std::max({maxRad, mode.radiationL, mode.radiationR});
        model->modes.push_back(std::move(mode));
    }

    // Normalize radiation gains so typical strike output lands near unity headroom
    if (!model->modes.empty()) {
        model->fundamentalHz = model->modes[0].frequencyHz;
        double norm = (maxRad > 1e-12) ? (1.0 / maxRad) : 1.0;
        for (auto& m : model->modes) {
            m.radiationL *= norm;
            m.radiationR *= norm;
        }
    }

    auto t1 = std::chrono::steady_clock::now();
    model->solveTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return model;
}

} // namespace ff
