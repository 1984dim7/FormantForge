#include "formant/fem/ShellElement.hpp"
#include "formant/common/Types.hpp"
#include <algorithm>
#include <cmath>

namespace ff {

void assembleMindlinShellElement(const Vec3 p[3],
                                 double thickness,
                                 const MaterialParams& mat,
                                 Eigen::Matrix<double, 9, 9>& outKe,
                                 Eigen::Matrix<double, 9, 9>& outMe) {
    outKe.setZero();
    outMe.setZero();

    // Project triangle onto its X-Z acoustic plane (soundboard coordinates)
    // Local 2D coordinates: x = p.x, z = p.z
    double x1 = p[0].x, z1 = p[0].z;
    double x2 = p[1].x, z2 = p[1].z;
    double x3 = p[2].x, z3 = p[2].z;

    double twoA = (x2 - x1) * (z3 - z1) - (x3 - x1) * (z2 - z1);
    double area = 0.5 * std::abs(twoA);
    if (area < 1e-14) return;
    double signA = (twoA >= 0.0) ? 1.0 : -1.0;

    // Shape function derivatives dN_i/dx, dN_i/dz (constant over P1 triangle)
    double b[3] = {
        (z2 - z3) / (twoA),
        (z3 - z1) / (twoA),
        (z1 - z2) / (twoA)
    };
    double c[3] = {
        (x3 - x2) / (twoA),
        (x1 - x3) / (twoA),
        (x2 - x1) / (twoA)
    };
    (void)signA;

    double t = std::max(thickness, 1e-4);
    double nu = std::clamp(mat.poissonRatio, 0.05, 0.48);
    double EL = std::max(mat.youngsModulusPa, 1e6);
    double ET = EL * std::clamp(mat.transverseRatio, 0.02, 1.0);
    double GLT = 0.5 * std::sqrt(EL * ET) / (1.0 + nu);

    // Orthotropic 2D plane-stress constitutive matrix rotated by grainAngleDeg
    double denom = 1.0 - nu * nu * (ET / EL);
    denom = std::max(denom, 0.25);
    double Q11 = EL / denom;
    double Q22 = ET / denom;
    double Q12 = nu * ET / denom;
    double Q66 = GLT;

    double ang = mat.grainAngleDeg * (kPi / 180.0);
    double ca = std::cos(ang), sa = std::sin(ang);
    double c2 = ca * ca, s2 = sa * sa, cs = ca * sa;

    // Transformation T_sigma for [s_xx, s_zz, s_xz]
    Eigen::Matrix3d T;
    T << c2, s2, 2.0 * cs,
         s2, c2, -2.0 * cs,
        -cs, cs, c2 - s2;
    Eigen::Matrix3d Qlocal;
    Qlocal << Q11, Q12, 0.0,
              Q12, Q22, 0.0,
              0.0, 0.0, Q66;
    Eigen::Matrix3d Qrot = T.transpose() * Qlocal * T;

    double flexScale = (t * t * t) / 12.0;
    Eigen::Matrix3d Db = Qrot * flexScale;

    // Bending strain-displacement Bb (3 x 9)
    // Curvatures kappa = [d(theta_x)/dx, d(theta_y)/dz, d(theta_x)/dz + d(theta_y)/dx]
    // DOF ordering per node a: [w_a, theta_x_a, theta_y_a]
    Eigen::Matrix<double, 3, 9> Bb = Eigen::Matrix<double, 3, 9>::Zero();
    for (int a = 0; a < 3; ++a) {
        int col = a * 3;
        Bb(0, col + 1) = b[a];
        Bb(1, col + 2) = c[a];
        Bb(2, col + 1) = c[a];
        Bb(2, col + 2) = b[a];
    }

    Eigen::Matrix<double, 9, 9> Kb = area * (Bb.transpose() * Db * Bb);

    // Shear-locking-free stabilized Mindlin shear stiffness (Hughes-Tesar residual flexibility)
    double hSq = 2.0 * area;
    double shearFactor = (t * t) / (t * t + 0.14 * hSq);
    double Gs = (5.0 / 6.0) * GLT * t * shearFactor;

    // Evaluate shear strain gamma = [dw/dx + theta_x, dw/dz + theta_y] at centroid (N_a = 1/3)
    Eigen::Matrix<double, 2, 9> Bs = Eigen::Matrix<double, 2, 9>::Zero();
    for (int a = 0; a < 3; ++a) {
        int col = a * 3;
        Bs(0, col + 0) = b[a];
        Bs(0, col + 1) = 1.0 / 3.0;
        Bs(1, col + 0) = c[a];
        Bs(1, col + 2) = 1.0 / 3.0;
    }
    Eigen::Matrix<double, 9, 9> Ks = area * Gs * (Bs.transpose() * Bs);

    // Subtle MITC-like hourglass stabilization on rotational DOFs to prevent zero-energy modes
    Eigen::Matrix<double, 9, 9> Kstab = Eigen::Matrix<double, 9, 9>::Zero();
    double stab = 1e-4 * Gs * hSq;
    for (int a = 0; a < 3; ++a) {
        int col = a * 3;
        Kstab(col + 1, col + 1) += stab;
        Kstab(col + 2, col + 2) += stab;
    }

    outKe = Kb + Ks + Kstab;

    // Mass matrix: blended consistent + lumped for w, rotary inertia for rotations
    double rho = std::max(mat.densityKgM3, 50.0);
    double mTri = rho * t * area;
    double mRot = rho * flexScale * area + mTri * hSq * 0.008;

    for (int a = 0; a < 3; ++a) {
        for (int bNode = 0; bNode < 3; ++bNode) {
            double cWeight = (a == bNode) ? (1.0 / 6.0) : (1.0 / 12.0);
            double lWeight = (a == bNode) ? (1.0 / 3.0) : 0.0;
            double blend = 0.55 * cWeight + 0.45 * lWeight;
            outMe(a * 3 + 0, bNode * 3 + 0) = mTri * blend;
        }
        outMe(a * 3 + 1, a * 3 + 1) = mRot / 3.0;
        outMe(a * 3 + 2, a * 3 + 2) = mRot / 3.0;
    }
}

void assembleRibBeamElement(const Vec3& p0,
                            const Vec3& p1,
                            double width,
                            double height,
                            double stiffnessScale,
                            const MaterialParams& mat,
                            Eigen::Matrix<double, 6, 6>& outKe,
                            Eigen::Matrix<double, 6, 6>& outMe) {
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
    double G = E / (2.0 * (1.0 + std::clamp(mat.poissonRatio, 0.1, 0.45)));
    double I = (b * h * h * h) / 12.0;
    double J = 0.22 * std::min(b, h) * std::min(b, h) * std::min(b, h) * std::max(b, h);

    // Local Euler-Bernoulli beam DOFs: [w0, theta_s0, theta_n0, w1, theta_s1, theta_n1]
    // where theta_s is slope along beam axis (bending), theta_n is twist (torsion)
    Eigen::Matrix<double, 6, 6> Kl = Eigen::Matrix<double, 6, 6>::Zero();
    double c1 = E * I / (L * L * L);
    // Bending DOFs indices: 0(w0), 1(ts0), 3(w1), 4(ts1)
    Kl(0, 0) =  12.0 * c1; Kl(0, 1) =  6.0 * L * c1; Kl(0, 3) = -12.0 * c1; Kl(0, 4) =  6.0 * L * c1;
    Kl(1, 0) =   6.0 * L * c1; Kl(1, 1) = 4.0 * L * L * c1; Kl(1, 3) = -6.0 * L * c1; Kl(1, 4) = 2.0 * L * L * c1;
    Kl(3, 0) = -12.0 * c1; Kl(3, 1) = -6.0 * L * c1; Kl(3, 3) =  12.0 * c1; Kl(3, 4) = -6.0 * L * c1;
    Kl(4, 0) =   6.0 * L * c1; Kl(4, 1) = 2.0 * L * L * c1; Kl(4, 3) = -6.0 * L * c1; Kl(4, 4) = 4.0 * L * L * c1;

    // Torsion DOFs indices: 2(tn0), 5(tn1)
    double kt = G * J / L;
    Kl(2, 2) = kt; Kl(2, 5) = -kt;
    Kl(5, 2) = -kt; Kl(5, 5) = kt;

    // Rotation from global [w, theta_x, theta_y] to local [w, theta_s, theta_n]
    Eigen::Matrix3d R3;
    R3 << 1.0, 0.0, 0.0,
          0.0, cx,  cz,
          0.0, -cz, cx;
    Eigen::Matrix<double, 6, 6> R = Eigen::Matrix<double, 6, 6>::Zero();
    R.block<3, 3>(0, 0) = R3;
    R.block<3, 3>(3, 3) = R3;

    outKe = R.transpose() * Kl * R;

    double rho = std::max(mat.densityKgM3, 50.0);
    double mass = rho * b * h * L;
    outMe(0, 0) = 0.5 * mass;
    outMe(3, 3) = 0.5 * mass;
    outMe(1, 1) = 0.5 * mass * (L * L / 24.0);
    outMe(2, 2) = 0.5 * mass * (L * L / 24.0);
    outMe(4, 4) = 0.5 * mass * (L * L / 24.0);
    outMe(5, 5) = 0.5 * mass * (L * L / 24.0);
}

} // namespace ff
