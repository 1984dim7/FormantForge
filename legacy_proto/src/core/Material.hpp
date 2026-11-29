#pragma once

#include <string>
#include <array>
#include <vector>
#include <cmath>

namespace ff {

enum class MaterialPreset : int {
    Bronze = 0,
    Aluminum = 1,
    Steel = 2,
    SitkaSpruce = 3,
    Rosewood = 4,
    Glass = 5,
    Ceramic = 6,
    Custom = 7
};

struct Material {
    std::string name = "Bronze";
    double youngsModulus = 110e9;   // E [Pa]
    double poissonRatio = 0.34;     // nu [dimensionless, < 0.49]
    double density = 8800.0;        // rho [kg/m^3]

    // Rayleigh damping: C = alpha * M + beta * K
    // Damping ratio zeta_i = 0.5 * (alpha / omega_i + beta * omega_i)
    double rayleighAlpha = 0.6;     // Low-frequency mass-proportional damping [1/s]
    double rayleighBeta = 1.2e-7;   // High-frequency stiffness-proportional damping [s]

    // Orthotropic anisotropy scaling along X, Y, Z (1.0 = isotropic)
    // E_x ~ E * aniso[0], E_y ~ E * aniso[1], E_z ~ E * aniso[2]
    std::array<double, 3> anisotropy = {1.0, 1.0, 1.0};

    // Builds symmetric positive-definite 6x6 Voigt elasticity tensor D
    // Order: [xx, yy, zz, xy, yz, zx]
    std::array<std::array<double, 6>, 6> computeElasticityMatrix() const {
        double nu = std::min(std::max(poissonRatio, 0.01), 0.48);
        double E = std::max(youngsModulus, 1e6);
        double factor = E / ((1.0 + nu) * (1.0 - 2.0 * nu));
        double c11 = factor * (1.0 - nu);
        double c12 = factor * nu;
        double c44 = E / (2.0 * (1.0 + nu));

        std::array<std::array<double, 6>, 6> Diso{};
        Diso[0][0] = c11; Diso[0][1] = c12; Diso[0][2] = c12;
        Diso[1][0] = c12; Diso[1][1] = c11; Diso[1][2] = c12;
        Diso[2][0] = c12; Diso[2][1] = c12; Diso[2][2] = c11;
        Diso[3][3] = c44;
        Diso[4][4] = c44;
        Diso[5][5] = c44;

        // SPD-preserving orthotropic scaling: D = S * Diso * S
        double ax = std::max(anisotropy[0], 0.02);
        double ay = std::max(anisotropy[1], 0.02);
        double az = std::max(anisotropy[2], 0.02);
        std::array<double, 6> s = {
            std::sqrt(ax),
            std::sqrt(ay),
            std::sqrt(az),
            std::pow(ax * ay, 0.25),
            std::pow(ay * az, 0.25),
            std::pow(az * ax, 0.25)
        };

        std::array<std::array<double, 6>, 6> D{};
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 6; ++j) {
                D[i][j] = s[i] * Diso[i][j] * s[j];
            }
        }
        return D;
    }

    static Material fromPreset(MaterialPreset preset) {
        switch (preset) {
            case MaterialPreset::Bronze:
                return {"Bell Bronze", 110e9, 0.34, 8800.0, 0.45, 8.0e-8, {1.0, 1.0, 1.0}};
            case MaterialPreset::Aluminum:
                return {"Aluminum 6061", 69e9, 0.33, 2700.0, 0.30, 5.0e-8, {1.0, 1.0, 1.0}};
            case MaterialPreset::Steel:
                return {"Cast Steel", 205e9, 0.29, 7850.0, 0.35, 6.0e-8, {1.0, 1.0, 1.0}};
            case MaterialPreset::SitkaSpruce:
                // Strong grain along X axis (soundboard longitudinal vs cross-grain)
                return {"Sitka Spruce", 11.5e9, 0.37, 430.0, 2.2, 6.5e-7, {1.0, 0.14, 0.12}};
            case MaterialPreset::Rosewood:
                // Marimba bar tonewood, grain along X axis
                return {"Honduras Rosewood", 15.5e9, 0.35, 920.0, 1.6, 4.2e-7, {1.0, 0.22, 0.18}};
            case MaterialPreset::Glass:
                return {"Crystal Glass", 68e9, 0.22, 2500.0, 0.22, 4.0e-8, {1.0, 1.0, 1.0}};
            case MaterialPreset::Ceramic:
                return {"Porcelain Ceramic", 75e9, 0.24, 2400.0, 0.70, 1.5e-7, {1.0, 1.0, 1.0}};
            case MaterialPreset::Custom:
            default:
                return {"Custom", 100e9, 0.30, 5000.0, 0.6, 1.2e-7, {1.0, 1.0, 1.0}};
        }
    }

    static std::vector<Material> allPresets() {
        return {
            fromPreset(MaterialPreset::Bronze),
            fromPreset(MaterialPreset::Aluminum),
            fromPreset(MaterialPreset::Steel),
            fromPreset(MaterialPreset::SitkaSpruce),
            fromPreset(MaterialPreset::Rosewood),
            fromPreset(MaterialPreset::Glass),
            fromPreset(MaterialPreset::Ceramic),
        };
    }
};

} // namespace ff
