#include "formant/fem/TetElement.hpp"
#include "formant/common/Types.hpp"
#include <Eigen/Dense>
#include <algorithm>
#include <cmath>

namespace ff {

namespace {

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

} // namespace

std::array<std::array<double, 6>, 6> buildOrthotropicElasticity(const MaterialParams& mat) {
    const double E1 = std::max(mat.youngsModulusPa, 1e6);
    const double nu = std::clamp(mat.poissonRatio, -0.45, 0.475);
    const double ratio = std::clamp(mat.transverseRatio, 0.03, 1.0);
    const double E2 = E1 * ratio;

    // Transversely isotropic wood: grain along x (axis 1), isotropic in the y-z plane (axes 2 and 3). The stiffness
    // matrix is the exact inverse of the compliance matrix below, so E_L, E_T, nu and both shear moduli come out as
    // given. G_LT is the same shear modulus the plate elements use; E_T = E_L gives the isotropic Lame matrix.
    const double G12 = 0.5 * std::sqrt(E1 * E2) / (1.0 + nu);
    const double G23 = E2 / (2.0 * (1.0 + nu));
    Eigen::Matrix<double, 6, 6> S = Eigen::Matrix<double, 6, 6>::Zero();
    S(0, 0) = 1.0 / E1;
    S(1, 1) = S(2, 2) = 1.0 / E2;
    S(0, 1) = S(1, 0) = S(0, 2) = S(2, 0) = -nu / E1;
    S(1, 2) = S(2, 1) = -nu / E2;
    S(3, 3) = 1.0 / G12;
    S(4, 4) = 1.0 / G23;
    S(5, 5) = 1.0 / G12;

    Eigen::Matrix<double, 6, 6> Dm;
    if (Eigen::LLT<Eigen::Matrix<double, 6, 6>>(S).info() == Eigen::Success) {
        Dm = S.inverse();
    } else {
        // Not positive definite (cannot happen inside the clamped ranges): fall back to the isotropic matrix.
        const double lame1 = E1 * nu / ((1.0 + nu) * (1.0 - 2.0 * nu));
        const double lame2 = 0.5 * E1 / (1.0 + nu);
        Dm.setZero();
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) Dm(i, j) = (i == j) ? lame1 + 2.0 * lame2 : lame1;
            Dm(i + 3, i + 3) = lame2;
        }
    }

    // Rotate 6x6 orthotropic elasticity matrix about Y (X-Z plane) by grainAngleDeg to match ShellElement.
    if (std::abs(mat.grainAngleDeg) > 1e-9) {
        const double ang = mat.grainAngleDeg * (kPi / 180.0);
        const double c = std::cos(ang);
        const double s = std::sin(ang);
        Eigen::Matrix<double, 6, 6> T = Eigen::Matrix<double, 6, 6>::Zero();
        T(0, 0) = c * c;        T(0, 2) = s * s;        T(0, 5) = c * s;
        T(1, 1) = 1.0;
        T(2, 0) = s * s;        T(2, 2) = c * c;        T(2, 5) = -c * s;
        T(3, 3) = c;            T(3, 4) = s;
        T(4, 3) = -s;           T(4, 4) = c;
        T(5, 0) = -2.0 * c * s; T(5, 2) = 2.0 * c * s;  T(5, 5) = c * c - s * s;
        Dm = (T.transpose() * Dm * T).eval();
    }

    std::array<std::array<double, 6>, 6> D{};
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) D[static_cast<size_t>(i)][static_cast<size_t>(j)] = Dm(i, j);
    }
    return D;
}

void assembleTetElement(const Vec3 p[4],
                        const std::array<std::array<double, 6>, 6>& D,
                        double density,
                        double lumpedBlend,
                        Eigen::Matrix<double, 12, 12>& outKe,
                        Eigen::Matrix<double, 12, 12>& outMe) {
    outKe.setZero();
    outMe.setZero();

    double J[3][3] = {
        {p[1].x - p[0].x, p[2].x - p[0].x, p[3].x - p[0].x},
        {p[1].y - p[0].y, p[2].y - p[0].y, p[3].y - p[0].y},
        {p[1].z - p[0].z, p[2].z - p[0].z, p[3].z - p[0].z}
    };
    double Jinv[3][3];
    double detJ = invert3x3(J, Jinv);
    double volume = std::abs(detJ) / 6.0;
    if (volume < 1e-18) return;

    double grad[4][3];
    for (int c = 0; c < 3; ++c) {
        grad[1][c] = Jinv[0][c];
        grad[2][c] = Jinv[1][c];
        grad[3][c] = Jinv[2][c];
        grad[0][c] = -(grad[1][c] + grad[2][c] + grad[3][c]);
    }

    double B[6][12] = {};
    for (int a = 0; a < 4; ++a) {
        int col = a * 3;
        double bx = grad[a][0];
        double by = grad[a][1];
        double bz = grad[a][2];

        B[0][col + 0] = bx;
        B[1][col + 1] = by;
        B[2][col + 2] = bz;
        B[3][col + 0] = by; B[3][col + 1] = bx;
        B[4][col + 1] = bz; B[4][col + 2] = by;
        B[5][col + 0] = bz; B[5][col + 2] = bx;
    }

    double DB[6][12] = {};
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 12; ++j) {
            double s = 0.0;
            for (int k = 0; k < 6; ++k) s += D[i][k] * B[k][j];
            DB[i][j] = s;
        }
    }

    for (int i = 0; i < 12; ++i) {
        for (int j = i; j < 12; ++j) {
            double s = 0.0;
            for (int k = 0; k < 6; ++k) s += B[k][i] * DB[k][j];
            double val = volume * s;
            outKe(i, j) = val;
            outKe(j, i) = val;
        }
    }

    double mTotal = std::max(density, 50.0) * volume;
    double mCons = mTotal / 20.0;
    double mLump = mTotal / 4.0;
    for (int a = 0; a < 4; ++a) {
        for (int b = 0; b < 4; ++b) {
            double cVal = (a == b) ? (2.0 * mCons) : mCons;
            double lVal = (a == b) ? mLump : 0.0;
            double mVal = (1.0 - lumpedBlend) * cVal + lumpedBlend * lVal;
            for (int d = 0; d < 3; ++d) {
                outMe(a * 3 + d, b * 3 + d) = mVal;
            }
        }
    }
}

} // namespace ff
