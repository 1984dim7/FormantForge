#pragma once

#include "formant/common/Types.hpp"
#include "formant/schema/InstrumentSpec.hpp"

namespace ff {

/// Thermoelastic relaxation strength Delta_E = (E * alpha_T^2 * T_0) / (rho * c_p) [-].
double thermoelasticRelaxationStrength(const MaterialParams& mat);

/// Exact Lifshitz-Roukes (2000) thermoelastic loss factor eta_TED(f) for a beam of thickness h [m].
double thermoelasticLossBeam(double freqHz, double thicknessM, const MaterialParams& mat);

/// Norris-Photiadis (2005) 2D Kirchhoff plate curvature participation factor p_sigma [-].
/// sumTraceSq = integral((kappa_1 + kappa_2)^2 dA), sumDet = integral(kappa_1 * kappa_2 dA).
double plateThermoelasticParticipation(double poissonRatio, double sumTraceSq, double sumDet);

/// Critical coincidence frequency f_c [Hz] where structural bending wave speed equals cAir.
double coincidenceFrequencyHz(double youngsModulusPa,
                                double densityKgM3,
                                double poissonRatio,
                                double thicknessM,
                                bool isPlate,
                                double cAir = kSpeedOfSoundMps);

/// One-sided-planform radiation efficiency sigma_rad^(1S)(f) for unbaffled finite bars/plates.
double unbaffledRadiationEfficiency(double freqHz,
                                    double lengthM,
                                    double widthM,
                                    double thicknessM,
                                    const MaterialParams& mat,
                                    bool isPlate,
                                    double cAir = kSpeedOfSoundMps);

/// Structural radiation damping loss factor eta_rad = (rho_0 * c_0 * sigma_rad^(1S)) / (omega * rho_s * h).
double radiationLossFactor(double freqHz,
                           double sigmaRadOneSided,
                           double densityKgM3,
                           double thicknessM,
                           double rhoAir = kAirDensityKgM3,
                           double cAir = kSpeedOfSoundMps);

/// Total physical exponential amplitude decay rate sigma [1/s] = pi * f * (p_sigma * eta_TED + eta_int + eta_rad).
double computePhysicalDampingRate(double freqHz,
                                  double lengthM,
                                  double widthM,
                                  double thicknessM,
                                  const MaterialParams& mat,
                                  bool isPlate,
                                  double plateParticipation = 1.0,
                                  double rhoAir = kAirDensityKgM3,
                                  double cAir = kSpeedOfSoundMps);

} // namespace ff
