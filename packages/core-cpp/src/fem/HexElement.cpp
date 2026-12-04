#include "formant/fem/HexElement.hpp"
#include <Eigen/Dense>
#include <algorithm>
#include <cmath>

namespace ff {

bool assembleHexElement(const Vec3 p[8],
                        const std::array<std::array<double, 6>, 6>& Darr,
                        double density,
                        double lumpedBlend,
                        Eigen::Matrix<double, 24, 24>& outKe,
                        Eigen::Matrix<double, 24, 24>& outMe) {
    using Eigen::Matrix;
    using Mat3 = Eigen::Matrix3d;
    outKe.setZero();
    outMe.setZero();

    Matrix<double, 6, 6> D;
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) D(i, j) = Darr[static_cast<size_t>(i)][static_cast<size_t>(j)];
    }

    double sx[8], sy[8], sz[8];
    for (int b = 0; b < 8; ++b) {
        sx[b] = (b & 1) ? 1.0 : -1.0;
        sy[b] = (b & 2) ? 1.0 : -1.0;
        sz[b] = (b & 4) ? 1.0 : -1.0;
    }

    // Trilinear shape functions and their derivatives with respect to the natural coordinates (3 x 8).
    auto shape = [&](double xi, double eta, double zeta, double* N, Matrix<double, 3, 8>& dN) {
        for (int b = 0; b < 8; ++b) {
            const double a = 1.0 + sx[b] * xi, c = 1.0 + sy[b] * eta, d = 1.0 + sz[b] * zeta;
            N[b] = 0.125 * a * c * d;
            dN(0, b) = 0.125 * sx[b] * c * d;
            dN(1, b) = 0.125 * sy[b] * a * d;
            dN(2, b) = 0.125 * sz[b] * a * c;
        }
    };
    auto jacobian = [&](const Matrix<double, 3, 8>& dN) {
        Mat3 J = Mat3::Zero();
        for (int b = 0; b < 8; ++b) {
            const double xyz[3] = {p[b].x, p[b].y, p[b].z};
            for (int i = 0; i < 3; ++i) {
                for (int m = 0; m < 3; ++m) J(i, m) += xyz[i] * dN(m, b);
            }
        }
        return J;
    };

    double Nc[8];
    Matrix<double, 3, 8> dNc;
    shape(0.0, 0.0, 0.0, Nc, dNc);
    Mat3 J0 = jacobian(dNc);
    if (J0.determinant() < 0.0) {
        // Left-handed brick (the revolved builders produce them): reverse zeta. The bubble modes are even in zeta,
        // so nothing else changes.
        for (int b = 0; b < 8; ++b) sz[b] = -sz[b];
        shape(0.0, 0.0, 0.0, Nc, dNc);
        J0 = jacobian(dNc);
    }
    const double detJ0 = J0.determinant();
    if (!(detJ0 > 1e-24)) return false;
    const Mat3 J0inv = J0.inverse();

    const double g = 1.0 / std::sqrt(3.0);
    const double gp[2] = {-g, g};

    Matrix<double, 24, 24> Kuu = Matrix<double, 24, 24>::Zero();
    Matrix<double, 24, 9> Kua = Matrix<double, 24, 9>::Zero();
    Matrix<double, 9, 9> Kaa = Matrix<double, 9, 9>::Zero();
    Matrix<double, 24, 24> Mc = Matrix<double, 24, 24>::Zero();
    double lump[8] = {0, 0, 0, 0, 0, 0, 0, 0};

    for (int ia = 0; ia < 2; ++ia) {
        for (int ib = 0; ib < 2; ++ib) {
            for (int ic = 0; ic < 2; ++ic) {
                const double xi[3] = {gp[ia], gp[ib], gp[ic]};
                double N[8];
                Matrix<double, 3, 8> dN;
                shape(xi[0], xi[1], xi[2], N, dN);
                const Mat3 J = jacobian(dN);
                const double detJ = J.determinant();
                if (!(detJ > 1e-24)) return false;
                const Mat3 Jinv = J.inverse();

                Matrix<double, 6, 24> B = Matrix<double, 6, 24>::Zero();
                for (int b = 0; b < 8; ++b) {
                    double gx = 0.0, gy = 0.0, gz = 0.0;
                    for (int m = 0; m < 3; ++m) {
                        gx += dN(m, b) * Jinv(m, 0);
                        gy += dN(m, b) * Jinv(m, 1);
                        gz += dN(m, b) * Jinv(m, 2);
                    }
                    const int col = 3 * b;
                    B(0, col + 0) = gx;
                    B(1, col + 1) = gy;
                    B(2, col + 2) = gz;
                    B(3, col + 0) = gy; B(3, col + 1) = gx;
                    B(4, col + 1) = gz; B(4, col + 2) = gy;
                    B(5, col + 0) = gz; B(5, col + 2) = gx;
                }
                const Matrix<double, 6, 24> DB = D * B;
                Kuu += (B.transpose() * DB) * detJ;

                // Incompatible modes u_c += (1 - xi_m^2) alpha_{c,m}. Taylor's correction (centre Jacobian, scaled by
                // detJ0 / detJ) makes the element pass the constant-strain patch test on distorted shapes.
                Matrix<double, 6, 9> G = Matrix<double, 6, 9>::Zero();
                for (int c = 0; c < 3; ++c) {
                    for (int m = 0; m < 3; ++m) {
                        const int k = 3 * c + m;
                        double gr[3];
                        for (int j = 0; j < 3; ++j) gr[j] = -2.0 * xi[m] * J0inv(m, j) * (detJ0 / detJ);
                        if (c == 0) { G(0, k) += gr[0]; G(3, k) += gr[1]; G(5, k) += gr[2]; }
                        if (c == 1) { G(1, k) += gr[1]; G(3, k) += gr[0]; G(4, k) += gr[2]; }
                        if (c == 2) { G(2, k) += gr[2]; G(4, k) += gr[1]; G(5, k) += gr[0]; }
                    }
                }
                const Matrix<double, 6, 9> DG = D * G;
                Kua += (B.transpose() * DG) * detJ;
                Kaa += (G.transpose() * DG) * detJ;

                for (int a = 0; a < 8; ++a) {
                    lump[a] += N[a] * detJ;
                    for (int b = 0; b < 8; ++b) {
                        for (int d = 0; d < 3; ++d) Mc(3 * a + d, 3 * b + d) += N[a] * N[b] * detJ;
                    }
                }
            }
        }
    }

    // Condense the bubble modes out of the element.
    const Eigen::LDLT<Matrix<double, 9, 9>> ldlt(Kaa);
    if (ldlt.info() == Eigen::Success && ldlt.isPositive()) {
        outKe = Kuu - Kua * ldlt.solve(Kua.transpose());
    } else {
        outKe = Kuu;
    }
    outKe = 0.5 * (outKe + outKe.transpose()).eval();

    const double rho = std::max(density, 50.0);
    for (int a = 0; a < 8; ++a) {
        for (int b = 0; b < 8; ++b) {
            for (int d = 0; d < 3; ++d) {
                const double cons = rho * Mc(3 * a + d, 3 * b + d);
                const double lmp = (a == b) ? rho * lump[a] : 0.0;
                outMe(3 * a + d, 3 * b + d) = (1.0 - lumpedBlend) * cons + lumpedBlend * lmp;
            }
        }
    }
    return true;
}

bool accumulateHexModeThermoelastic(const Vec3 p[8],
                                    const std::array<std::array<double, 6>, 6>& Darr,
                                    const Eigen::Matrix<double, 24, 1>& ue,
                                    double& sumTrSigmaSq,
                                    double& sumStrainEnergy2,
                                    double& sumGradTrSigmaSq) {
    using Eigen::Matrix;
    using Mat3 = Eigen::Matrix3d;

    Matrix<double, 6, 6> D;
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) D(i, j) = Darr[static_cast<size_t>(i)][static_cast<size_t>(j)];
    }

    double sx[8], sy[8], sz[8];
    for (int b = 0; b < 8; ++b) {
        sx[b] = (b & 1) ? 1.0 : -1.0;
        sy[b] = (b & 2) ? 1.0 : -1.0;
        sz[b] = (b & 4) ? 1.0 : -1.0;
    }

    auto shape = [&](double xi, double eta, double zeta, Matrix<double, 3, 8>& dN) {
        for (int b = 0; b < 8; ++b) {
            const double a = 1.0 + sx[b] * xi, c = 1.0 + sy[b] * eta, d = 1.0 + sz[b] * zeta;
            dN(0, b) = 0.125 * sx[b] * c * d;
            dN(1, b) = 0.125 * sy[b] * a * d;
            dN(2, b) = 0.125 * sz[b] * a * c;
        }
    };
    auto jacobian = [&](const Matrix<double, 3, 8>& dN) {
        Mat3 J = Mat3::Zero();
        for (int b = 0; b < 8; ++b) {
            const double xyz[3] = {p[b].x, p[b].y, p[b].z};
            for (int i = 0; i < 3; ++i) {
                for (int m = 0; m < 3; ++m) J(i, m) += xyz[i] * dN(m, b);
            }
        }
        return J;
    };

    Matrix<double, 3, 8> dNc;
    shape(0.0, 0.0, 0.0, dNc);
    Mat3 J0 = jacobian(dNc);
    if (J0.determinant() < 0.0) {
        for (int b = 0; b < 8; ++b) sz[b] = -sz[b];
        shape(0.0, 0.0, 0.0, dNc);
        J0 = jacobian(dNc);
    }
    const double detJ0 = J0.determinant();
    if (!(detJ0 > 1e-24)) return false;
    const Mat3 J0inv = J0.inverse();

    const double g = 1.0 / std::sqrt(3.0);
    const double gp[2] = {-g, g};

    struct GpData {
        Matrix<double, 6, 24> B;
        Matrix<double, 6, 9> G;
        double detJ = 0.0;
    };
    GpData gps[2][2][2];
    Matrix<double, 9, 24> KuaT = Matrix<double, 9, 24>::Zero();
    Matrix<double, 9, 9> Kaa = Matrix<double, 9, 9>::Zero();

    for (int ia = 0; ia < 2; ++ia) {
        for (int ib = 0; ib < 2; ++ib) {
            for (int ic = 0; ic < 2; ++ic) {
                const double xi[3] = {gp[ia], gp[ib], gp[ic]};
                Matrix<double, 3, 8> dN;
                shape(xi[0], xi[1], xi[2], dN);
                const Mat3 J = jacobian(dN);
                const double detJ = J.determinant();
                if (!(detJ > 1e-24)) return false;
                const Mat3 Jinv = J.inverse();

                auto& gpEntry = gps[ia][ib][ic];
                gpEntry.detJ = detJ;
                gpEntry.B.setZero();
                for (int b = 0; b < 8; ++b) {
                    double gx = 0.0, gy = 0.0, gz = 0.0;
                    for (int m = 0; m < 3; ++m) {
                        gx += dN(m, b) * Jinv(m, 0);
                        gy += dN(m, b) * Jinv(m, 1);
                        gz += dN(m, b) * Jinv(m, 2);
                    }
                    const int col = 3 * b;
                    gpEntry.B(0, col + 0) = gx;
                    gpEntry.B(1, col + 1) = gy;
                    gpEntry.B(2, col + 2) = gz;
                    gpEntry.B(3, col + 0) = gy; gpEntry.B(3, col + 1) = gx;
                    gpEntry.B(4, col + 1) = gz; gpEntry.B(4, col + 2) = gy;
                    gpEntry.B(5, col + 0) = gz; gpEntry.B(5, col + 2) = gx;
                }
                gpEntry.G.setZero();
                for (int c = 0; c < 3; ++c) {
                    for (int m = 0; m < 3; ++m) {
                        const int k = 3 * c + m;
                        double gr[3];
                        for (int j = 0; j < 3; ++j) gr[j] = -2.0 * xi[m] * J0inv(m, j) * (detJ0 / detJ);
                        if (c == 0) { gpEntry.G(0, k) += gr[0]; gpEntry.G(3, k) += gr[1]; gpEntry.G(5, k) += gr[2]; }
                        if (c == 1) { gpEntry.G(1, k) += gr[1]; gpEntry.G(3, k) += gr[0]; gpEntry.G(4, k) += gr[2]; }
                        if (c == 2) { gpEntry.G(2, k) += gr[2]; gpEntry.G(4, k) += gr[1]; gpEntry.G(5, k) += gr[0]; }
                    }
                }
                const Matrix<double, 6, 9> DG = D * gpEntry.G;
                KuaT += (DG.transpose() * gpEntry.B) * detJ;
                Kaa += (gpEntry.G.transpose() * DG) * detJ;
            }
        }
    }

    Matrix<double, 9, 1> alpha = Matrix<double, 9, 1>::Zero();
    const Eigen::LDLT<Matrix<double, 9, 9>> ldlt(Kaa);
    if (ldlt.info() == Eigen::Success && ldlt.isPositive()) {
        alpha = -ldlt.solve(KuaT * ue);
    }

    double tr[2][2][2]{};
    double vol = 0.0;
    for (int ia = 0; ia < 2; ++ia) {
        for (int ib = 0; ib < 2; ++ib) {
            for (int ic = 0; ic < 2; ++ic) {
                const auto& gpEntry = gps[ia][ib][ic];
                const Matrix<double, 6, 1> eps = gpEntry.B * ue + gpEntry.G * alpha;
                const Matrix<double, 6, 1> sig = D * eps;
                const double trSig = sig(0) + sig(1) + sig(2);
                tr[ia][ib][ic] = trSig;
                sumTrSigmaSq += trSig * trSig * gpEntry.detJ;
                sumStrainEnergy2 += eps.dot(sig) * gpEntry.detJ;
                vol += gpEntry.detJ;
            }
        }
    }

    const double inv2g = 0.5 / g;
    double dTrDxi = 0.0, dTrDeta = 0.0, dTrDzeta = 0.0;
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            dTrDxi += (tr[1][i][j] - tr[0][i][j]) * inv2g;
            dTrDeta += (tr[i][1][j] - tr[i][0][j]) * inv2g;
            dTrDzeta += (tr[i][j][1] - tr[i][j][0]) * inv2g;
        }
    }
    const Eigen::Vector3d dNat(0.25 * dTrDxi, 0.25 * dTrDeta, 0.25 * dTrDzeta);
    const Eigen::Vector3d gradTr = J0inv.transpose() * dNat;
    sumGradTrSigmaSq += gradTr.squaredNorm() * vol;
    return true;
}

} // namespace ff
