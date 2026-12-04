#pragma once

#include <algorithm>
#include <cmath>

namespace ff::dsp {

// SI specification for elastic Hertzian sphere-on-plate impact (all units strict SI).
struct PhysicalHammerSpec {
    double massKg = 0.005;
    double tipRadiusM = 0.005;
    double youngsModulusPa = 2.0e11;
    double poissonRatio = 0.30;
    double impactSpeedMs = 1.0;
    double bodyYoungsModulusPa = 6.9e10;
    double bodyPoissonRatio = 0.33;
};

inline double computeHertzEffectiveModulus(double youngsA, double poissonA,
                                           double youngsB, double poissonB) noexcept {
    const double eA = std::max(youngsA, 1.0e4);
    const double eB = std::max(youngsB, 1.0e4);
    const double nuA = std::clamp(poissonA, 0.0, 0.49);
    const double nuB = std::clamp(poissonB, 0.0, 0.49);
    const double invEStar = (1.0 - nuA * nuA) / eA + (1.0 - nuB * nuB) / eB;
    return 1.0 / std::max(invEStar, 1.0e-18);
}

inline double computeHertzStiffness(double effectiveModulusPa, double tipRadiusM) noexcept {
    const double eStar = std::max(effectiveModulusPa, 1.0e4);
    const double r = std::max(tipRadiusM, 1.0e-6);
    return (4.0 / 3.0) * eStar * std::sqrt(r);
}

// 4x-oversampled Stulov hysteretic nonlinear felt contact hammer exciter:
// F(delta) = K * max(0, delta^p - eps/tau * int delta^p e^(-(t-tau_0)/tau) dtau_0)
struct HammerExciter {
    bool active = false;
    bool physicalMode = false;
    double pos = 0.0;
    double vel = 0.0;
    double bodyPos = 0.0;
    double bodyVel = 0.0;
    double mass = 0.012;
    double stiffness = 1.0e8;
    double hertzStiffness = 0.0;
    double bodyStiffness = 1.2e6;
    double bodyDamp = 180.0;
    double peakForce = 1.0;
    double contactElapsed = 0.0;

    static constexpr int kPhysicalSubSteps = 16;

    // Stulov wool-felt nonlinearity & relaxation hysteresis POD state (100% RT-safe)
    double feltExp = 2.6;
    double hystEps = 0.42;
    double hystTau = 0.00055;
    double hystState = 0.0;
    double strikeVel = 0.8;

    // --- Multi-bounce state (rollRate in (0, 3] Hz). All fields are plain PODs: RT-safe. ---
    bool flightPending = false;   // mallet is airborne between rebounds
    double flightRemaining = 0.0; // seconds until the next impact
    int hitsRemaining = 0;        // extra impacts still to come
    int bounceIndex = 0;          // k: number of rebounds completed
    double restitution = 0.6;     // coefficient of restitution e
    double firstGap = 0.1;        // ballistic flight time of the first rebound [s]
    double launchSpeed = 0.0;     // initial approach speed [m/s]

    static constexpr double kRollThresholdHz = 3.0;
    static constexpr int kMaxBounceHits = 5;

    // True while the exciter can still produce force (in contact or airborne awaiting a rebound).
    bool busy() const noexcept { return active || flightPending; }

    void cancel() noexcept {
        active = false;
        flightPending = false;
        hitsRemaining = 0;
        hystState = 0.0;
    }

    // rollRate == 0: single strike. 0 < rollRate <= 3 Hz: ballistic multi-bounce (2..5 impacts).
    // Rates above 3 Hz are handled by the engine as a held tremolo roll (re-triggers).
    void trigger(float velocity, float hardness, float rollRate = 0.0f) noexcept {
        physicalMode = false;
        double v = std::clamp(static_cast<double>(velocity), 0.05, 1.0);
        double h = std::clamp(static_cast<double>(hardness), 0.0, 1.0);

        strikeVel = v;
        feltExp = 2.2 + 0.75 * h;
        hystEps = 0.55 - 0.24 * h;
        hystTau = 0.00055;
        mass = 0.015 - 0.009 * h;
        stiffness = std::pow(10.0, 7.6 + 2.2 * h);
        // Quadratic hammer speed curve (pp -> slow/wide contact, ff -> fast/crisp contact)
        launchSpeed = 0.65 + 5.6 * v * v;

        // Analytical Hertz-Stulov reference peak force at unit velocity for clean dynamic scaling
        const double vRefSpeed = 0.65 + 5.6;
        const double maxEnergy = 0.5 * (feltExp + 1.0) * mass * vRefSpeed * vRefSpeed;
        const double refDeltaMax = std::pow(std::max(maxEnergy / stiffness, 1e-18), 1.0 / (feltExp + 1.0));
        peakForce = std::max(0.5, 0.75 * stiffness * std::pow(refDeltaMax, feltExp));

        flightPending = false;
        flightRemaining = 0.0;
        bounceIndex = 0;
        hitsRemaining = 0;
        const double r = static_cast<double>(rollRate);
        if (std::isfinite(r) && r > 0.0 && r <= kRollThresholdHz) {
            // Harder mallets rebound more; louder strokes bounce more often.
            restitution = 0.5 + 0.2 * h;
            const int totalHits = std::clamp(2 + static_cast<int>(v * 3.0), 2, kMaxBounceHits);
            hitsRemaining = totalHits - 1;
            // Ballistic gap g_eff-scaled so that the rate knob sets the first flight time.
            firstGap = std::clamp(0.35 / r, 0.04, 0.35);
        }
        launch(1.0);
    }

    // Starts an approach toward the body at launchSpeed * speedScale.
    void launch(double speedScale) noexcept {
        active = true;
        flightPending = false;
        contactElapsed = 0.0;
        hystState = 0.0;
        pos = -1e-4;
        vel = launchSpeed * speedScale;
        bodyPos = 0.0;
        bodyVel = 0.0;
        bodyStiffness = 1.2e6;
        bodyDamp = 220.0;
    }

    float step(double dt, double externalBodyVel = 0.0) noexcept {
        if (!active) {
            if (flightPending) {
                flightRemaining -= dt;
                if (flightRemaining <= 0.0) {
                    // Each rebound loses energy: speed and flight time both scale with e^k.
                    launch(std::pow(restitution, static_cast<double>(bounceIndex)));
                }
            }
            return 0.0f;
        }
        contactElapsed += dt;
        const int subSteps = 4;
        const double subDt = dt / static_cast<double>(subSteps);
        const double alphaH = 1.0 - std::exp(-subDt / hystTau);
        const double extVel = std::clamp(externalBodyVel, -4.0, 4.0);
        double accumForce = 0.0;

        for (int s = 0; s < subSteps; ++s) {
            double delta = pos - bodyPos;
            double f = 0.0;
            if (delta > 0.0) {
                double dp = std::pow(delta, feltExp);
                hystState += alphaH * (dp - hystState);
                f = stiffness * std::max(0.0, dp - hystEps * hystState);
            } else {
                hystState += alphaH * (0.0 - hystState);
            }
            vel += (-f / mass) * subDt;
            pos += vel * subDt;

            // Two-way modal contact coupling: vibrating body velocity damps/rebounds the mallet.
            double bodyAcc = (f - bodyStiffness * bodyPos - bodyDamp * (bodyVel - 0.35 * extVel)) / 0.045;
            bodyVel += bodyAcc * subDt;
            bodyPos += (bodyVel + 0.15 * extVel) * subDt;

            accumForce += f;
        }

        if ((pos < -3e-4 && vel < 0.0) || contactElapsed > 0.035) {
            active = false;
            if (hitsRemaining > 0) {
                ++bounceIndex;
                --hitsRemaining;
                flightPending = true;
                flightRemaining = firstGap * std::pow(restitution, static_cast<double>(bounceIndex - 1));
            }
        }
        double normForce = (accumForce / static_cast<double>(subSteps)) / peakForce;
        return static_cast<float>(std::clamp(normForce, 0.0, 2.5));
    }

    // Strict SI Hertz contact initialization (zero virtual body mass).
    void triggerPhysical(const PhysicalHammerSpec& spec) noexcept {
        physicalMode = true;
        active = true;
        flightPending = false;
        flightRemaining = 0.0;
        hitsRemaining = 0;
        bounceIndex = 0;
        contactElapsed = 0.0;
        hystState = 0.0;

        mass = std::max(spec.massKg, 1e-6);
        const double eStar = computeHertzEffectiveModulus(
            spec.youngsModulusPa, spec.poissonRatio,
            spec.bodyYoungsModulusPa, spec.bodyPoissonRatio);
        hertzStiffness = computeHertzStiffness(eStar, spec.tipRadiusM);

        pos = 0.0;
        vel = std::clamp(spec.impactSpeedMs, 1e-4, 50.0);
        bodyPos = 0.0;
        bodyVel = 0.0;
    }

    // Symplectic velocity-Verlet Hertz contact integration over dt; returns mean force in Newtons [N].
    double stepPhysical(double dt, double bodyDispM, double bodyVelMs = 0.0) noexcept {
        if (!active) return 0.0;
        if (!std::isfinite(dt) || dt <= 0.0 || !std::isfinite(bodyDispM) || !std::isfinite(bodyVelMs)) {
            return 0.0;
        }
        const double subDt = dt / static_cast<double>(kPhysicalSubSteps);
        double accumForce = 0.0;

        auto hertzForce = [this](double x, double w) noexcept -> double {
            const double d = std::clamp(x - w, 0.0, 0.05);
            return (d > 0.0) ? (hertzStiffness * d * std::sqrt(d)) : 0.0;
        };

        for (int s = 0; s < kPhysicalSubSteps; ++s) {
            const double w0 = bodyDispM + bodyVelMs * (static_cast<double>(s) * subDt);
            const double w1 = bodyDispM + bodyVelMs * (static_cast<double>(s + 1) * subDt);

            const double f0 = hertzForce(pos, w0);
            const double a0 = -f0 / mass;
            pos = pos + vel * subDt + 0.5 * a0 * subDt * subDt;

            const double f1 = hertzForce(pos, w1);
            const double a1 = -f1 / mass;
            vel = vel + 0.5 * (a0 + a1) * subDt;

            accumForce += 0.5 * (f0 + f1);
        }

        if (!std::isfinite(pos) || !std::isfinite(vel)) {
            active = false;
            return 0.0;
        }

        contactElapsed += dt;
        const double endBodyDispM = bodyDispM + bodyVelMs * dt;
        if (((pos < endBodyDispM - 1e-7) && (vel < bodyVelMs)) || contactElapsed > 0.05) {
            active = false;
        }
        return accumForce / static_cast<double>(kPhysicalSubSteps);
    }
};

// Friedlander nonlinear stick-slip bow friction curve (normalized + optional DC blocker)
inline float computeBowForce(float velocity,
                             float hardness,
                             float bodyVelApprox,
                             float& bowEnv,
                             bool held,
                             float dt = 1.0f / 48000.0f,
                             float* dcIn = nullptr,
                             float* dcOut = nullptr) noexcept {
    const float safeDt = std::max(dt, 1.0e-6f);
    const float target = held ? velocity : 0.0f;
    const float envK = 1.0f - std::exp(-safeDt / 0.0115f);
    bowEnv += (target - bowEnv) * envK;
    if (bowEnv < 1e-4f) {
        if (dcIn && dcOut) {
            const float r = std::exp(-2.0f * 3.14159265f * 3.5f * safeDt);
            const float y = -(*dcIn) + r * (*dcOut);
            *dcIn = 0.0f;
            *dcOut = std::isfinite(y) ? y : 0.0f;
            return *dcOut;
        }
        return 0.0f;
    }
    const float vBow = 0.35f + 0.65f * hardness;
    // Unit small-signal slope (0.45 * 2.2222 == 1.0) so self-oscillation threshold matches calibration while clamping spikes
    const float normVel = std::tanh(bodyVelApprox * 0.45f) * 2.22222f;
    const float vRel = vBow - normVel;
    const float friction = vRel / (0.18f + 1.85f * vRel * vRel);
    const float raw = bowEnv * friction * 0.16f;
    if (dcIn && dcOut) {
        const float r = std::exp(-2.0f * 3.14159265f * 3.5f * safeDt);
        const float y = raw - (*dcIn) + r * (*dcOut);
        *dcIn = raw;
        *dcOut = std::isfinite(y) ? std::clamp(y, -1.5f, 1.5f) : 0.0f;
        return *dcOut;
    }
    return raw;
}

} // namespace ff::dsp
