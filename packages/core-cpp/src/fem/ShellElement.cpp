#include "formant/fem/ShellElement.hpp"
#include "formant/common/Types.hpp"
#include <Eigen/Dense>
#include <algorithm>
#include <cmath>

namespace ff {

namespace {

// Plane-stress stiffness of an orthotropic layer whose axis 1 makes angle `ang` with the plate x-axis
// (classical laminate transformation, engineering shear strain). Isotropic input is invariant under `ang`.
Eigen::Matrix3d rotatedPlaneStress(double Q11, double Q22, double Q12, double Q66, double ang) {
    const double c = std::cos(ang), s = std::sin(ang);
    const double c2 = c * c, s2 = s * s, c4 = c2 * c2, s4 = s2 * s2, s2c2 = s2 * c2;
    Eigen::Matrix3d Q;
    Q(0, 0) = Q11 * c4 + 2.0 * (Q12 + 2.0 * Q66) * s2c2 + Q22 * s4;
    Q(1, 1) = Q11 * s4 + 2.0 * (Q12 + 2.0 * Q66) * s2c2 + Q22 * c4;
    Q(0, 1) = Q(1, 0) = (Q11 + Q22 - 4.0 * Q66) * s2c2 + Q12 * (s4 + c4);
    Q(2, 2) = (Q11 + Q22 - 2.0 * Q12 - 2.0 * Q66) * s2c2 + Q66 * (s4 + c4);
    const double a = Q11 - Q12 - 2.0 * Q66;
    const double b = Q12 - Q22 + 2.0 * Q66;
    Q(0, 2) = Q(2, 0) = a * c2 * c * s + b * c * s2 * s;
    Q(1, 2) = Q(2, 1) = a * c * s2 * s + b * c2 * c * s;
    return Q;
}

// Plane-stress constants of the plate material (grain along x before rotation by grainAngleDeg).
struct PlateConstants {
    double nu, EL, ET, GLT;
};

PlateConstants plateConstants(const MaterialParams& mat) {
    PlateConstants c;
    c.nu = std::clamp(mat.poissonRatio, -0.45, 0.48);
    c.EL = std::max(mat.youngsModulusPa, 1e6);
    c.ET = c.EL * std::clamp(mat.transverseRatio, 0.02, 1.0);
    c.GLT = 0.5 * std::sqrt(c.EL * c.ET) / (1.0 + c.nu);
    return c;
}

Eigen::Matrix3d platePlaneStress(const MaterialParams& mat) {
    const PlateConstants c = plateConstants(mat);
    const double denom = std::max(1.0 - c.nu * c.nu * (c.ET / c.EL), 0.25);
    return rotatedPlaneStress(c.EL / denom, c.ET / denom, c.nu * c.ET / denom, c.GLT, mat.grainAngleDeg * (kPi / 180.0));
}

// Uniaxial modulus of the plate along the direction (cx, cz): 1 / (a^T S a) with a = [c^2, s^2, c s].
double plateUniaxialModulusAlong(const MaterialParams& mat, double cx, double cz) {
    const Eigen::Matrix3d S = platePlaneStress(mat).inverse();
    const Eigen::Vector3d a(cx * cx, cz * cz, cx * cz);
    return 1.0 / std::max(a.dot(S * a), 1e-30);
}

static constexpr double kShellGp[3][3] = {{1.0 / 6.0, 1.0 / 6.0, 2.0 / 3.0},
                                          {1.0 / 6.0, 2.0 / 3.0, 1.0 / 6.0},
                                          {2.0 / 3.0, 1.0 / 6.0, 1.0 / 6.0}};

struct ShellKinematics {
    double area = 0.0;
    double thickness = 0.008;
    double gLx[3]{0.0, 0.0, 0.0};
    double gLy[3]{0.0, 0.0, 0.0};
    double len[3]{0.0, 0.0, 0.0};
    double phi[3]{0.0, 0.0, 0.0};
    Eigen::Vector2d tang[3];
    Eigen::Matrix3d Db = Eigen::Matrix3d::Zero();
    double Gs = 0.0;
    Eigen::Matrix<double, 12, 9> R = Eigen::Matrix<double, 12, 9>::Zero();
};

bool computeShellKinematics(const Vec3 p[3], double thickness, const MaterialParams& mat, ShellKinematics& out) {
    using Eigen::Matrix2d;
    using Eigen::Vector2d;

    const double xs[3] = {p[0].x, p[1].x, p[2].x};
    const double ys[3] = {p[0].z, p[1].z, p[2].z};
    const double twoA = (xs[1] - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (ys[1] - ys[0]);
    out.area = 0.5 * std::abs(twoA);
    if (out.area < 1e-14) return false;

    out.thickness = std::max(thickness, 1e-4);
    const double t = out.thickness;
    out.Db = platePlaneStress(mat) * (t * t * t / 12.0);
    out.Gs = (5.0 / 6.0) * plateConstants(mat).GLT * t;

    for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        out.gLx[i] = (ys[j] - ys[k]) / twoA;
        out.gLy[i] = (xs[k] - xs[j]) / twoA;
    }

    Vector2d nrm[3];
    for (int k = 0; k < 3; ++k) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        const Vector2d d(xs[b] - xs[a], ys[b] - ys[a]);
        out.len[k] = std::max(d.norm(), 1e-12);
        out.tang[k] = d / out.len[k];
        nrm[k] = Vector2d(-out.tang[k].y(), out.tang[k].x());
        const Eigen::Vector3d v(out.tang[k].x() * out.tang[k].x(),
                                out.tang[k].y() * out.tang[k].y(),
                                2.0 * out.tang[k].x() * out.tang[k].y());
        const double Ds = std::max(v.dot(out.Db * v), 1e-30);
        out.phi[k] = 12.0 * Ds / (out.Gs * out.len[k] * out.len[k]);
    }

    out.R.setZero();
    for (int i = 0; i < 3; ++i) {
        out.R(2 * i, 3 * i + 1) = 1.0;
        out.R(2 * i + 1, 3 * i + 2) = 1.0;
    }
    for (int k = 0; k < 3; ++k) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        const double c1 = 1.5 / (1.0 + out.phi[k]);
        const Matrix2d P = 0.5 * nrm[k] * nrm[k].transpose() +
                           (0.5 - 0.5 * c1) * out.tang[k] * out.tang[k].transpose();
        const int row = 6 + 2 * k;
        out.R.block<2, 2>(row, 3 * a + 1) += P;
        out.R.block<2, 2>(row, 3 * b + 1) += P;
        out.R.block<2, 1>(row, 3 * a) += (c1 / out.len[k]) * out.tang[k];
        out.R.block<2, 1>(row, 3 * b) -= (c1 / out.len[k]) * out.tang[k];
    }
    return true;
}

Eigen::Matrix<double, 3, 12> curvatureMatrixAt(const double L[3], const double gLx[3], const double gLy[3]) {
    double gx[6], gy[6];
    for (int i = 0; i < 3; ++i) {
        gx[i] = (4.0 * L[i] - 1.0) * gLx[i];
        gy[i] = (4.0 * L[i] - 1.0) * gLy[i];
    }
    for (int k = 0; k < 3; ++k) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        gx[3 + k] = 4.0 * (L[b] * gLx[a] + L[a] * gLx[b]);
        gy[3 + k] = 4.0 * (L[b] * gLy[a] + L[a] * gLy[b]);
    }
    Eigen::Matrix<double, 3, 12> Gm = Eigen::Matrix<double, 3, 12>::Zero();
    for (int m = 0; m < 6; ++m) {
        Gm(0, 2 * m) = gx[m];
        Gm(1, 2 * m + 1) = gy[m];
        Gm(2, 2 * m) = gy[m];
        Gm(2, 2 * m + 1) = gx[m];
    }
    return Gm;
}

} // namespace

// 3-node plate-bending triangle, DOFs per node [w, theta_x, theta_y] with the convention
//   transverse shear strain gamma = grad(w) + theta   (Kirchhoff limit: theta = -grad(w)).
//
// Bending follows the discrete-Kirchhoff family (Batoz, Bathe & Ho 1980; Katili 1993 for the shear-flexible
// version): the rotation field is quadratic, and the three mid-edge rotations are eliminated with the
// Timoshenko-beam solution along each edge. The edge shear-flexibility parameter
//   Phi = 12 D_s / (Gs L^2)
// (D_s: bending rigidity along the edge, Gs: transverse shear rigidity) makes the element reduce exactly to the
// Kirchhoff DKT triangle for thin plates and to Timoshenko beams for thick strips. The shear strain is a linear
// field whose tangential component is constant along each edge, with edge value Phi/(1+Phi) times the mean shear
// gap. Shear is therefore slaved to the beam solution instead of being penalised, so the element does not lock.
//
// Checked in packages/core-cpp/tests/test_fem_accuracy.cpp: constant-curvature patch tests, clamped plate,
// cantilever strip, Timoshenko strip, rotation invariance, and rib coupling.
void assembleMindlinShellElement(const Vec3 p[3],
                                 double thickness,
                                 const MaterialParams& mat,
                                 Eigen::Matrix<double, 9, 9>& outKe,
                                 Eigen::Matrix<double, 9, 9>& outMe) {
    using Eigen::Matrix;
    using Eigen::Matrix2d;

    outKe.setZero();
    outMe.setZero();

    ShellKinematics kin;
    if (!computeShellKinematics(p, thickness, mat, kin)) return;
    const double area = kin.area;
    const double t = kin.thickness;

    // Bending: kappa = [d theta_x/dx, d theta_y/dy, d theta_x/dy + d theta_y/dx].
    Matrix<double, 9, 9> Kb = Matrix<double, 9, 9>::Zero();
    for (int g = 0; g < 3; ++g) {
        const Matrix<double, 3, 12> Gm = curvatureMatrixAt(kShellGp[g], kin.gLx, kin.gLy);
        const Matrix<double, 3, 9> B = Gm * kin.R;
        Kb += (area / 3.0) * (B.transpose() * kin.Db * B);
    }

    // Shear: mean shear gap of edge k is a_k = (w_q - w_p)/L + 0.5 (theta_p + theta_q).t, and the edge shear is
    // Phi/(1+Phi) a_k. The linear shear field has gamma(node i).t_k equal to that value for both edges at node i.
    Matrix<double, 9, 9> Ks = Matrix<double, 9, 9>::Zero();
    {
        Matrix<double, 3, 9> Ak = Matrix<double, 3, 9>::Zero();
        double f[3];
        for (int k = 0; k < 3; ++k) {
            const int a = (k + 1) % 3, b = (k + 2) % 3;
            Ak(k, 3 * b) = 1.0 / kin.len[k];
            Ak(k, 3 * a) = -1.0 / kin.len[k];
            Ak(k, 3 * a + 1) = 0.5 * kin.tang[k].x();
            Ak(k, 3 * a + 2) = 0.5 * kin.tang[k].y();
            Ak(k, 3 * b + 1) = 0.5 * kin.tang[k].x();
            Ak(k, 3 * b + 2) = 0.5 * kin.tang[k].y();
            f[k] = kin.phi[k] / (1.0 + kin.phi[k]);
        }
        Matrix<double, 2, 9> Gam[3];
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            const int k1 = (i + 1) % 3, k2 = (i + 2) % 3;
            Matrix2d T;
            T.row(0) = kin.tang[k1].transpose();
            T.row(1) = kin.tang[k2].transpose();
            if (std::abs(T.determinant()) < 1e-6) {
                ok = false; // needle triangle: keep the bending part only
                break;
            }
            Matrix<double, 2, 9> rhs;
            rhs.row(0) = f[k1] * Ak.row(k1);
            rhs.row(1) = f[k2] * Ak.row(k2);
            Gam[i] = T.inverse() * rhs;
        }
        if (ok) {
            for (int g = 0; g < 3; ++g) {
                const Matrix<double, 2, 9> Bs = kShellGp[g][0] * Gam[0] + kShellGp[g][1] * Gam[1] + kShellGp[g][2] * Gam[2];
                Ks += (area / 3.0) * kin.Gs * (Bs.transpose() * Bs);
            }
        }
    }

    outKe = Kb + Ks;

    // Mass: consistent + lumped blend for w, lumped rotary inertia.
    const double rho = std::max(mat.densityKgM3, 50.0);
    const double mTri = rho * t * area;
    const double rotInertia = rho * (t * t * t / 12.0) * area / 3.0;
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) {
            const double cWeight = (a == b) ? (1.0 / 6.0) : (1.0 / 12.0);
            const double lWeight = (a == b) ? (1.0 / 3.0) : 0.0;
            outMe(a * 3, b * 3) = mTri * (0.55 * cWeight + 0.45 * lWeight);
        }
        outMe(a * 3 + 1, a * 3 + 1) = rotInertia;
        outMe(a * 3 + 2, a * 3 + 2) = rotInertia;
    }
}

void accumulateShellModeCurvature(const Vec3 p[3],
                                  double thickness,
                                  const MaterialParams& mat,
                                  const Eigen::Matrix<double, 9, 1>& ue,
                                  double& sumTraceSq,
                                  double& sumDet) {
    ShellKinematics kin;
    if (!computeShellKinematics(p, thickness, mat, kin)) return;
    const Eigen::Matrix<double, 12, 1> theta12 = kin.R * ue;
    const double w = kin.area / 3.0;
    for (int g = 0; g < 3; ++g) {
        const Eigen::Vector3d kappa = curvatureMatrixAt(kShellGp[g], kin.gLx, kin.gLy) * theta12;
        const double trace = kappa(0) + kappa(1);
        const double det = kappa(0) * kappa(1) - 0.25 * kappa(2) * kappa(2);
        sumTraceSq += w * trace * trace;
        sumDet += w * det;
    }
}

void assembleRibBeamElement(const Vec3& p0,
                            const Vec3& p1,
                            double width,
                            double height,
                            double stiffnessScale,
                            const MaterialParams& mat,
                            Eigen::Matrix<double, 6, 6>& outKe,
                            Eigen::Matrix<double, 6, 6>& outMe,
                            double plateThickness,
                            double flangeWidth) {
    outKe.setZero();
    outMe.setZero();

    double dx = p1.x - p0.x;
    double dz = p1.z - p0.z;
    double L = std::hypot(dx, dz);
    if (L < 1e-5) return;

    double cx = dx / L;
    double cz = dz / L;

    double b = std::max(width, 0.003);
    double h = std::max(height, 0.004);
    double E = std::max(mat.youngsModulusPa, 1e6) * std::max(stiffnessScale, 0.05);
    double G = plateConstants(mat).GLT * std::max(stiffnessScale, 0.05);
    double I = (b * h * h * h) / 12.0;
    const double aSide = std::max(b, h);
    const double bSide = std::min(b, h);
    const double rBA = bSide / aSide;
    double J = aSide * bSide * bSide * bSide * (1.0 / 3.0 - 0.21 * rBA * (1.0 - std::pow(rBA, 4) / 12.0));

    // Bending stiffness about the rib's own centroid, plus the T-beam parallel-axis term when the rib is glued to the
    // plate face (the flange is the plate, so its area counts in proportion to the plate's modulus along the rib).
    double EI = E * I;
    if (plateThickness > 0.0 && flangeWidth > b) {
        const double Af = std::max(plateUniaxialModulusAlong(mat, cx, cz) / E, 0.0) * flangeWidth * plateThickness;
        const double Ar = b * h;
        const double d = 0.5 * (plateThickness + h);
        EI += E * (Af * Ar / (Af + Ar)) * d * d;
    }

    // Local Euler-Bernoulli beam DOFs: [w0, theta_s0, theta_n0, w1, theta_s1, theta_n1]
    // where theta_s is the slope dw/ds along the beam axis (bending), theta_n is twist (torsion)
    Eigen::Matrix<double, 6, 6> Kl = Eigen::Matrix<double, 6, 6>::Zero();
    double c1 = EI / (L * L * L);
    // Bending DOFs indices: 0(w0), 1(ts0), 3(w1), 4(ts1)
    Kl(0, 0) =  12.0 * c1; Kl(0, 1) =  6.0 * L * c1; Kl(0, 3) = -12.0 * c1; Kl(0, 4) =  6.0 * L * c1;
    Kl(1, 0) =   6.0 * L * c1; Kl(1, 1) = 4.0 * L * L * c1; Kl(1, 3) = -6.0 * L * c1; Kl(1, 4) = 2.0 * L * L * c1;
    Kl(3, 0) = -12.0 * c1; Kl(3, 1) = -6.0 * L * c1; Kl(3, 3) =  12.0 * c1; Kl(3, 4) = -6.0 * L * c1;
    Kl(4, 0) =   6.0 * L * c1; Kl(4, 1) = 2.0 * L * L * c1; Kl(4, 3) = -6.0 * L * c1; Kl(4, 4) = 4.0 * L * L * c1;

    // Torsion DOFs indices: 2(tn0), 5(tn1)
    double kt = G * J / L;
    Kl(2, 2) = kt; Kl(2, 5) = -kt;
    Kl(5, 2) = -kt; Kl(5, 5) = kt;

    // Rotation from the shell DOFs [w, theta_x, theta_y] to the local [w, theta_s, theta_n].
    // The shell's rotation is theta = -grad(w), the beam's slope DOF is +dw/ds, hence the minus signs on theta_s.
    Eigen::Matrix3d R3;
    R3 << 1.0, 0.0, 0.0,
          0.0, -cx, -cz,
          0.0, -cz, cx;
    Eigen::Matrix<double, 6, 6> R = Eigen::Matrix<double, 6, 6>::Zero();
    R.block<3, 3>(0, 0) = R3;
    R.block<3, 3>(3, 3) = R3;

    outKe = R.transpose() * Kl * R;

    double rho = std::max(mat.densityKgM3, 50.0);
    double mass = rho * b * h * L;
    Eigen::Matrix<double, 6, 6> Ml = Eigen::Matrix<double, 6, 6>::Zero();
    Ml(0, 0) = 0.5 * mass;
    Ml(3, 3) = 0.5 * mass;
    Ml(1, 1) = 0.5 * mass * (L * L / 24.0);
    Ml(4, 4) = 0.5 * mass * (L * L / 24.0);
    const double polarI = 0.5 * mass * ((b * b + h * h) / 12.0);
    Ml(2, 2) = polarI;
    Ml(5, 5) = polarI;
    outMe = R.transpose() * Ml * R;
}

} // namespace ff
