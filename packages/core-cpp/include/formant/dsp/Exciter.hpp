#pragma once

#include <algorithm>
#include <cmath>

namespace ff::dsp {

// 4x-oversampled Stulov hysteretic nonlinear felt contact hammer exciter:
// F(delta) = K * max(0, delta^p - eps/tau * int delta^p e^(-(t-tau_0)/tau) dtau_0)
struct HammerExciter {
    bool active = false;
    double pos = 0.0;
    double vel = 0.0;
    double bodyPos = 0.0;
    double bodyVel = 0.0;
    double mass = 0.012;
    double stiffness = 1.0e8;
    double bodyStiffness = 1.2e6;
    double bodyDamp = 180.0;
    double peakForce = 1.0;
    double contactElapsed = 0.0;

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

    float step(double dt) noexcept {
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

            double bodyAcc = (f - bodyStiffness * bodyPos - bodyDamp * bodyVel) / 0.045;
            bodyVel += bodyAcc * subDt;
            bodyPos += bodyVel * subDt;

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
};

// Friedlander nonlinear stick-slip bow friction curve
inline float computeBowForce(float velocity, float hardness, float bodyVelApprox, float& bowEnv, bool held) noexcept {
    const float target = held ? velocity : 0.0f;
    bowEnv += (target - bowEnv) * 0.0018f;
    if (bowEnv < 1e-4f) return 0.0f;
    const float vBow = 0.35f + 0.65f * hardness;
    const float vRel = vBow - bodyVelApprox;
    const float friction = vRel / (0.18f + 1.85f * vRel * vRel);
    return bowEnv * friction * 0.16f;
}

} // namespace ff::dsp
