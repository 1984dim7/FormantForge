#include "formant/fem/PhysicalDamping.hpp"

#include <algorithm>
#include <cmath>

namespace ff {

namespace {
constexpr double kPi = 3.14159265358979323846;
} // namespace

double thermoelasticRelaxationStrength(const MaterialParams& mat) {
    if (mat.youngsModulusPa <= 0.0 || mat.densityKgM3 <= 0.0 || mat.specificHeatJKgK <= 0.0 ||
        mat.ambientTempK <= 0.0 || mat.thermalExpansionPerK == 0.0) {
        return 0.0;
    }
    return (mat.youngsModulusPa * mat.thermalExpansionPerK * mat.thermalExpansionPerK * mat.ambientTempK) /
           (mat.densityKgM3 * mat.specificHeatJKgK);
}

double thermoelasticLossBeam(double freqHz, double thicknessM, const MaterialParams& mat) {
    if (freqHz <= 0.0 || thicknessM <= 0.0 || mat.thermalConductivityWmK <= 0.0 ||
        mat.densityKgM3 <= 0.0 || mat.specificHeatJKgK <= 0.0) {
        return 0.0;
    }
    const double deltaE = thermoelasticRelaxationStrength(mat);
    if (deltaE <= 0.0) return 0.0;

    const double chi = mat.thermalConductivityWmK / (mat.densityKgM3 * mat.specificHeatJKgK);
    if (chi <= 0.0) return 0.0;

    const double xi = thicknessM * std::sqrt(kPi * freqHz / chi);
    if (xi < 1.0e-4) {
        return deltaE * (xi * xi / 5.0);
    }
    if (xi < 40.0) {
        const double e1 = std::exp(-xi);
        const double e2 = e1 * e1;
        const double denom = 1.0 + e2 + 2.0 * e1 * std::cos(xi);
        const double ratio = (denom > 1.0e-12) ? ((1.0 - e2 + 2.0 * e1 * std::sin(xi)) / denom) : 1.0;
        const double invXi2 = 1.0 / (xi * xi);
        const double invXi3 = invXi2 / xi;
        return std::max(0.0, deltaE * (6.0 * invXi2 - 6.0 * invXi3 * ratio));
    }
    const double invXi2 = 1.0 / (xi * xi);
    const double invXi3 = invXi2 / xi;
    return std::max(0.0, deltaE * (6.0 * invXi2 - 6.0 * invXi3));
}

double plateThermoelasticParticipation(double poissonRatio, double sumTraceSq, double sumDet) {
    const double nu = std::clamp(poissonRatio, -0.99, 0.499);
    if (sumTraceSq <= 0.0) return 0.0;
    const double denom = sumTraceSq - 2.0 * (1.0 - nu) * sumDet;
    if (denom <= 1.0e-30) return 0.0;
    const double p = ((1.0 + nu) / (1.0 - nu)) * (sumTraceSq / denom);
    const double pMax = 2.0 / (1.0 - nu);
    return std::clamp(p, 0.0, pMax);
}

double coincidenceFrequencyHz(double youngsModulusPa,
                                double densityKgM3,
                                double poissonRatio,
                                double thicknessM,
                                bool isPlate,
                                double cAir) {
    if (youngsModulusPa <= 0.0 || densityKgM3 <= 0.0 || thicknessM <= 0.0 || cAir <= 0.0) {
        return 0.0;
    }
    const double nu = std::clamp(poissonRatio, 0.0, 0.499);
    const double poissonFactor = isPlate ? (1.0 - nu * nu) : 1.0;
    return (cAir * cAir / (2.0 * kPi)) *
           std::sqrt((12.0 * densityKgM3 * poissonFactor) / (youngsModulusPa * thicknessM * thicknessM));
}

double unbaffledRadiationEfficiency(double freqHz,
                                    double lengthM,
                                    double widthM,
                                    double thicknessM,
                                    const MaterialParams& mat,
                                    bool isPlate,
                                    double cAir) {
    if (freqHz <= 0.0 || lengthM <= 0.0 || widthM <= 0.0 || thicknessM <= 0.0 || cAir <= 0.0) {
        return 0.0;
    }
    const double fc = coincidenceFrequencyHz(
        mat.youngsModulusPa, mat.densityKgM3, mat.poissonRatio, thicknessM, isPlate, cAir);
    if (fc <= 0.0) return 0.0;

    const double k = (2.0 * kPi * freqHz) / cAir;
    const double bEff = std::min(lengthM, widthM);
    const double lEff = std::max(lengthM, widthM);
    const double kb = k * bEff;
    const double dipArg = (kPi / 8.0) * kb;
    const double dipFilter = (dipArg * dipArg) / (1.0 + dipArg * dipArg);

    if (freqHz >= fc) {
        const double knee = std::sqrt(std::max(1.0 - fc / freqHz, 0.04));
        return (2.0 / knee) * dipFilter;
    }

    const double kc = (2.0 * kPi * fc) / cAir;
    double sub = 0.0;
    if (isPlate) {
        const double ratio = freqHz / fc;
        const double perimOverArea = 2.0 * (lengthM + widthM) / std::max(lengthM * widthM, 1.0e-12);
        sub = (2.0 * perimOverArea / (kPi * kPi * std::max(kc, 1.0e-6))) *
              std::pow(ratio, 1.5) *
              std::pow(std::max(1.0 - ratio, 0.05), -0.5) *
              dipFilter;
    } else {
        const double kB = k * std::sqrt(fc / freqHz);
        sub = (kPi / 8.0) * ((kb * kb * kb) / std::max(kB * lEff, 1.0e-6)) *
              std::pow(std::max(1.0 - freqHz / fc, 0.05), -1.5);
    }
    const double dipArgFc = (kPi / 8.0) * (kc * bEff);
    const double superAtFc = (2.0 / std::sqrt(0.04)) * ((dipArgFc * dipArgFc) / (1.0 + dipArgFc * dipArgFc));
    return std::clamp(sub, 0.0, superAtFc);
}

double radiationLossFactor(double freqHz,
                           double sigmaRadOneSided,
                           double densityKgM3,
                           double thicknessM,
                           double rhoAir,
                           double cAir) {
    if (freqHz <= 0.0 || densityKgM3 <= 0.0 || thicknessM <= 0.0 || rhoAir <= 0.0 || cAir <= 0.0) {
        return 0.0;
    }
    return (rhoAir * cAir * std::max(0.0, sigmaRadOneSided)) /
           (2.0 * kPi * freqHz * densityKgM3 * thicknessM);
}

double computePhysicalDampingRate(double freqHz,
                                  double lengthM,
                                  double widthM,
                                  double thicknessM,
                                  const MaterialParams& mat,
                                  bool isPlate,
                                  double plateParticipation,
                                  double rhoAir,
                                  double cAir) {
    if (freqHz <= 0.0) return 0.0;
    const double pSigma = std::max(0.0, plateParticipation);
    const double etaTed = pSigma * thermoelasticLossBeam(freqHz, thicknessM, mat);
    const double etaInt = std::max(0.0, mat.intrinsicLossFactor);
    const double sigmaRad = unbaffledRadiationEfficiency(freqHz, lengthM, widthM, thicknessM, mat, isPlate, cAir);
    const double etaRad = radiationLossFactor(freqHz, sigmaRad, mat.densityKgM3, thicknessM, rhoAir, cAir);
    return kPi * freqHz * (etaTed + etaInt + etaRad);
}

} // namespace ff
