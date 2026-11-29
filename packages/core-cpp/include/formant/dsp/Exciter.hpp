#pragma once

#include <algorithm>
#include <cmath>

namespace ff::dsp {

// 4x-oversampled Hertz nonlinear contact hammer exciter: F = k * max(0, delta)^1.5
struct HammerExciter {
    bool active = false;
    double pos = 0.0;
    double vel = 0.0;
    double bodyPos = 0.0;
    double bodyVel = 0.0;
    double mass = 0.012;
    double stiffness = 1.0e7;
    double bodyStiffness = 1.2e6;
    double bodyDamp = 180.0;
    double peakForce = 1.0;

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
    }

    // rollRate == 0: single strike. 0 < rollRate <= 3 Hz: ballistic multi-bounce (2..5 impacts).
    // Rates above 3 Hz are handled by the engine as a held tremolo roll (re-triggers).
    void trigger(float velocity, float hardness, float rollRate = 0.0f) noexcept {
        double v = std::clamp(static_cast<double>(velocity), 0.05, 1.0);
        double h = std::clamp(static_cast<double>(hardness), 0.0, 1.0);

        mass = 0.018 - 0.013 * h;
        stiffness = std::pow(10.0, 5.8 + 2.4 * h);
        launchSpeed = 1.4 + 4.8 * v;
        peakForce = std::max(0.25, 0.45 * launchSpeed * std::sqrt(mass * stiffness * 1e-4));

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
        const int subSteps = 4;
        const double subDt = dt / static_cast<double>(subSteps);
        double accumForce = 0.0;

        for (int s = 0; s < subSteps; ++s) {
            double delta = pos - bodyPos;
            double f = 0.0;
            if (delta > 0.0) {
                f = stiffness * delta * std::sqrt(delta); // delta^1.5
            }
            vel += (-f / mass) * subDt;
            pos += vel * subDt;

            double bodyAcc = (f - bodyStiffness * bodyPos - bodyDamp * bodyVel) / 0.045;
            bodyVel += bodyAcc * subDt;
            bodyPos += bodyVel * subDt;

            accumForce += f;
        }

        if (pos < -3e-4 && vel < 0.0) {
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
