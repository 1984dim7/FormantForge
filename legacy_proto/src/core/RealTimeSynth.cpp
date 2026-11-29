#include "RealTimeSynth.hpp"

#include <algorithm>
#include <cmath>

#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#define FF_USE_NEON 1
#else
#define FF_USE_NEON 0
#endif

namespace ff {

namespace {

inline float midiToFreq(float midiNote) {
    return 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
}

inline float fastTanh(float x) {
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

} // namespace

// ============================================================================
// WaveguideString (1D DWG with Inharmonicity Allpass + Loss LP)
// ============================================================================

void RealTimeSynth::WaveguideString::configure(double freqHz, double sampleRate,
                                               float inharmonicity, float damping) {
    freqHz = std::clamp(freqHz, 27.5, sampleRate * 0.22);
    double period = sampleRate / freqHz;
    // Compensate ~0.5 sample phase delay of the 1-pole loss filter
    delaySamples = static_cast<float>(std::clamp(period - 0.5, 4.0, static_cast<double>(kMaxDelay - 4)));

    // Dispersion allpass coefficient for piano-like inharmonicity
    apCoeff = std::clamp(inharmonicity * 0.48f, 0.0f, 0.48f);

    // Frequency-dependent loss filter
    dampingCoeff = std::clamp(0.06f + 0.35f * damping, 0.03f, 0.65f);
    // Base per-cycle decay scaled so low notes sustain longer like real strings
    double decaySec = std::clamp(6.0 / std::pow(freqHz / 110.0, 0.42), 0.8, 12.0) / std::max(0.25f, damping);
    lossGain = static_cast<float>(std::exp(-3.0 / (decaySec * freqHz)));
    lossGain = std::clamp(lossGain, 0.94f, 0.9994f);
}

float RealTimeSynth::WaveguideString::processSample(float excitation, float bodyFeedback, bool damped) {
    // Read with cubic Lagrange interpolation for accurate tuning
    float readPosF = static_cast<float>(writePos) - delaySamples;
    while (readPosF < 0.0f) readPosF += static_cast<float>(kMaxDelay);

    int i0 = static_cast<int>(readPosF) % kMaxDelay;
    int im1 = (i0 - 1 + kMaxDelay) % kMaxDelay;
    int i1 = (i0 + 1) % kMaxDelay;
    int i2 = (i0 + 2) % kMaxDelay;
    float frac = readPosF - std::floor(readPosF);

    float ym1 = buf[im1];
    float y0  = buf[i0];
    float y1  = buf[i1];
    float y2  = buf[i2];

    float c0 = y0;
    float c1 = y1 - (1.0f / 3.0f) * ym1 - 0.5f * y0 - (1.0f / 6.0f) * y2;
    float c2 = 0.5f * (ym1 + y1) - y0;
    float c3 = (1.0f / 6.0f) * (y2 - ym1) + 0.5f * (y0 - y1);
    float delayed = ((c3 * frac + c2) * frac + c1) * frac + c0;

    // 1-pole lowpass loop filter (damping)
    float lpAlpha = damped ? 0.55f : dampingCoeff;
    lpState = lpState + (1.0f - lpAlpha) * (delayed - lpState);

    // 1-pole allpass dispersion filter (string stiffness inharmonicity)
    float apOut = -apCoeff * lpState + apState;
    apState = lpState + apCoeff * apOut;

    float effLoss = damped ? std::min(lossGain, 0.92f) : lossGain;
    // Passivity-safe coupling: tiny bounded body feedback prevents instability
    float fb = std::clamp(bodyFeedback, -0.02f, 0.02f);
    float next = apOut * effLoss + excitation + fb;

    // Soft safety limiter inside loop to guarantee zero blow-up
    next = std::clamp(next, -4.0f, 4.0f);

    buf[writePos] = next;
    writePos = (writePos + 1) % kMaxDelay;
    lastOut = next;
    return next;
}

// ============================================================================
// HammerExciter (Hertz Nonlinear Contact F = k * max(0, delta)^1.5)
// ============================================================================

void RealTimeSynth::HammerExciter::trigger(float velocity, float hardness) {
    active = true;
    pos = 0.0;
    bodyPos = 0.0;
    bodyVel = 0.0;
    float v = std::clamp(velocity, 0.05f, 1.0f);
    float h = std::clamp(hardness, 0.0f, 1.0f);

    // Hardness controls contact stiffness over 4 orders of magnitude
    // Soft felt mallet -> ~3.5ms contact pulse; hard steel striker -> ~0.15ms impulse
    mass = 0.008 * (1.4 - 0.8 * h);
    stiffness = 2.0e6 * std::pow(10.0, 3.8 * h);
    vel = 0.6 + 4.2 * v;
    bodyStiffness = stiffness * 0.25;
    bodyDamp = 2.0 * std::sqrt(bodyStiffness * mass) * 0.85;

    // Normalize force scale so output amplitude tracks velocity smoothly regardless of hardness
    peakForce = std::pow(stiffness, 0.4) * std::pow(mass, 0.6) * std::pow(vel, 1.2);
    if (peakForce < 1e-6) peakForce = 1.0;
}

float RealTimeSynth::HammerExciter::step(double dt) {
    if (!active) return 0.0f;

    // 4x oversampled symplectic Euler integration for crisp Hertz contact curve
    constexpr int kSub = 4;
    double subDt = dt / kSub;
    double forceAccum = 0.0;

    for (int s = 0; s < kSub; ++s) {
        double delta = pos - bodyPos;
        double force = 0.0;
        if (delta > 0.0) {
            force = stiffness * std::pow(delta, 1.5);
        }
        // Hammer equation of motion: m * a = -F
        double accH = -force / mass;
        vel += accH * subDt;
        pos += vel * subDt;

        // Local compliance of struck surface
        double accB = (force - bodyDamp * bodyVel - bodyStiffness * bodyPos) / (mass * 2.5);
        bodyVel += accB * subDt;
        bodyPos += bodyVel * subDt;

        forceAccum += force;

        // Hammer rebounds and separates
        if (pos < bodyPos && vel < 0.0) {
            active = false;
            break;
        }
    }

    double avgForce = forceAccum / kSub;
    return static_cast<float>(std::clamp(avgForce / peakForce, 0.0, 4.0));
}

// ============================================================================
// RealTimeSynth
// ============================================================================

void RealTimeSynth::Voice::clearModalState() {
    re.fill(0.0f);
    im.fill(0.0f);
    energy = 0.0f;
}

RealTimeSynth::RealTimeSynth() {
    prepare(48000.0);
}

void RealTimeSynth::prepare(double sampleRate) {
    sampleRate_ = std::max(sampleRate, 8000.0);
    allNotesOff();
}

void RealTimeSynth::setModalModel(std::shared_ptr<ModalModel> model) {
    std::lock_guard<std::mutex> lock(modelMutex_);
    activeModel_ = std::move(model);
}

std::shared_ptr<ModalModel> RealTimeSynth::getModalModel() const {
    std::lock_guard<std::mutex> lock(modelMutex_);
    return activeModel_;
}

void RealTimeSynth::setParams(const SynthParams& params) {
    std::lock_guard<std::mutex> lock(paramMutex_);
    params_ = params;
}

SynthParams RealTimeSynth::getParams() const {
    std::lock_guard<std::mutex> lock(paramMutex_);
    return params_;
}

void RealTimeSynth::pushEvent(const Event& e) {
    uint32_t w = queueWrite_.load(std::memory_order_relaxed);
    uint32_t nextW = (w + 1) % kQueueCapacity;
    if (nextW == queueRead_.load(std::memory_order_acquire)) {
        return; // Queue full, drop safely without blocking
    }
    eventQueue_[w] = e;
    queueWrite_.store(nextW, std::memory_order_release);
}

void RealTimeSynth::noteOn(int midiNote, float velocity, int explicitVertexId) {
    if (velocity <= 0.0f) {
        noteOff(midiNote);
        return;
    }
    pushEvent({EventType::NoteOn, midiNote, explicitVertexId, velocity});
}

void RealTimeSynth::noteOff(int midiNote) {
    pushEvent({EventType::NoteOff, midiNote, -1, 0.0f});
}

void RealTimeSynth::strikeVertex(int vertexId, float velocity, int midiNote) {
    pushEvent({EventType::StrikeVertex, vertexId, midiNote, velocity});
}

void RealTimeSynth::setSustainPedal(bool down) {
    pushEvent({EventType::Sustain, down ? 1 : 0, -1, 0.0f});
}

void RealTimeSynth::setPitchBend(float semitones) {
    pushEvent({EventType::PitchBend, 0, -1, semitones});
}

void RealTimeSynth::allNotesOff() {
    pushEvent({EventType::AllNotesOff, 0, -1, 0.0f});
}

void RealTimeSynth::drainEvents() {
    uint32_t r = queueRead_.load(std::memory_order_relaxed);
    uint32_t w = queueWrite_.load(std::memory_order_acquire);
    while (r != w) {
        const Event& e = eventQueue_[r];
        switch (e.type) {
            case EventType::NoteOn:
                handleNoteOn(e.a, e.value, e.b, false);
                break;
            case EventType::NoteOff:
                handleNoteOff(e.a);
                break;
            case EventType::StrikeVertex:
                handleNoteOn(e.b >= 0 ? e.b : 60, e.value, e.a, e.b < 0);
                break;
            case EventType::Sustain: {
                bool wasDown = sustainDown_;
                sustainDown_ = (e.a != 0);
                if (wasDown && !sustainDown_) {
                    for (auto& v : voices_) {
                        if (v.active && !v.held) {
                            v.sustained = false;
                        }
                    }
                }
                break;
            }
            case EventType::PitchBend:
                pitchBendSemitones_ = std::clamp(e.value, -12.0f, 12.0f);
                break;
            case EventType::AllNotesOff:
                for (auto& v : voices_) {
                    v.active = false;
                    v.held = false;
                    v.sustained = false;
                    v.clearModalState();
                    v.stringA.reset();
                    v.stringB.reset();
                }
                break;
        }
        r = (r + 1) % kQueueCapacity;
    }
    queueRead_.store(r, std::memory_order_release);
}

void RealTimeSynth::handleNoteOn(int midiNote, float velocity, int explicitVertex, bool forceFixedPitch) {
    std::shared_ptr<ModalModel> model;
    {
        std::lock_guard<std::mutex> lock(modelMutex_);
        model = activeModel_;
    }
    if (!model || model->modes.empty()) return;

    SynthParams p;
    {
        std::lock_guard<std::mutex> lock(paramMutex_);
        p = params_;
    }

    // Allocate voice: prefer inactive, else steal quietest / oldest
    Voice* chosen = nullptr;
    for (auto& v : voices_) {
        if (!v.active) {
            chosen = &v;
            break;
        }
    }
    if (!chosen) {
        chosen = &voices_[0];
        for (auto& v : voices_) {
            if (v.energy < chosen->energy) chosen = &v;
        }
    }

    chosen->active = true;
    chosen->held = true;
    chosen->sustained = sustainDown_;
    chosen->midiNote = midiNote;
    chosen->velocity = std::clamp(velocity, 0.02f, 1.0f);
    chosen->age = ++voiceCounter_;
    chosen->modelRef = model;
    chosen->clearModalState();
    chosen->bowEnv = 0.0f;

    int strikeVid = explicitVertex;
    if (strikeVid < 0 || strikeVid >= static_cast<int>(model->mesh.vertices.size())) {
        strikeVid = model->mesh.findSurfaceVertexByUV(p.strikeU, p.strikeV);
    }
    chosen->strikeVertex = strikeVid;
    lastStrikeVertex_.store(strikeVid, std::memory_order_relaxed);
    strikeFlash_.store(1.0f, std::memory_order_relaxed);

    // Pitch scaling: map fundamental of 3D body to target MIDI note if pitchTracked
    double targetFreq = midiToFreq(static_cast<float>(midiNote) + pitchBendSemitones_);
    double baseFund = std::max(model->fundamentalHz, 30.0);
    double pitchScale = (!forceFixedPitch && p.pitchTracked)
                        ? std::clamp(targetFreq / baseFund, 0.12, 8.0)
                        : 1.0;
    chosen->pitchScale = static_cast<float>(pitchScale);

    // Compute spatial strike coupling gains phi_i(x_strike) * radiation_L/R
    std::vector<float> gL, gR;
    model->computeStrikeGains(strikeVid, Vec3{0.0, 0.0, -1.0}, gL, gR);

    double dt = 1.0 / sampleRate_;
    double nyquist = sampleRate_ * 0.45;
    float dampMult = std::clamp(p.dampingScale, 0.08f, 6.0f);
    float brightTilt = (p.brightness - 0.5f) * 2.0f; // -1..+1

    int count = 0;
    double maxAbsG = 1e-6;
    for (size_t i = 0; i < model->modes.size() && count < kMaxModesPerVoice; ++i) {
        double f = model->modes[i].frequencyHz * pitchScale;
        if (f < 22.0 || f > nyquist) continue;
        double mAbs = std::max(std::abs(gL[i]), std::abs(gR[i]));
        maxAbsG = std::max(maxAbsG, mAbs);
        count++;
    }
    double normGain = 0.14 / maxAbsG;

    int outIdx = 0;
    for (size_t i = 0; i < model->modes.size() && outIdx < kMaxModesPerVoice; ++i) {
        const auto& m = model->modes[i];
        double f = m.frequencyHz * pitchScale;
        if (f < 22.0 || f > nyquist) continue;

        double omega = kTwoPi * f;
        double dRate = m.dampingRate * dampMult * std::pow(pitchScale, 0.45);
        dRate = std::clamp(dRate, 0.12, omega * 0.25);

        double decay = std::exp(-dRate * dt);
        double c = decay * std::cos(omega * dt);
        double s = decay * std::sin(omega * dt);

        // Brightness spectral tilt (dB/octave style gentle curve)
        double freqRatio = std::max(f / std::max(targetFreq, 40.0), 0.25);
        double tilt = std::pow(freqRatio, 0.35 * brightTilt);
        tilt = std::clamp(tilt, 0.15, 3.5);

        // Normalize excitation per mode inversely with sqrt(omega) for realistic velocity balance
        double velScale = normGain * tilt / std::sqrt(std::max(f / 440.0, 0.35));

        chosen->baseCos[outIdx] = static_cast<float>(c);
        chosen->baseSin[outIdx] = static_cast<float>(s);
        chosen->cosRot[outIdx] = static_cast<float>(c);
        chosen->sinRot[outIdx] = static_cast<float>(s);

        float gl = static_cast<float>(gL[i] * velScale);
        float gr = static_cast<float>(gR[i] * velScale);
        float avgMag = 0.5f * (std::abs(gl) + std::abs(gr));
        float sign = (gl + gr) >= 0.0f ? 1.0f : -1.0f;

        // Stereo width control around mid/side
        float mid = 0.5f * (gl + gr);
        float side = 0.5f * (gl - gr) * p.stereoWidth;

        chosen->excGain[outIdx] = sign * std::max(avgMag, 1e-6f);
        // Output weights carry stereo PAT ratio
        float invExc = 1.0f / std::max(avgMag, 1e-6f);
        chosen->outL[outIdx] = (mid + side) * invExc * sign;
        chosen->outR[outIdx] = (mid - side) * invExc * sign;

        outIdx++;
    }
    chosen->numModes = outIdx;

    // Zero pad tail up to multiple of 4 for clean SIMD loop
    int padded = (outIdx + 3) & ~3;
    for (int k = outIdx; k < padded && k < kMaxModesPerVoice; ++k) {
        chosen->baseCos[k] = 0.0f;
        chosen->baseSin[k] = 0.0f;
        chosen->cosRot[k] = 0.0f;
        chosen->sinRot[k] = 0.0f;
        chosen->excGain[k] = 0.0f;
        chosen->outL[k] = 0.0f;
        chosen->outR[k] = 0.0f;
        chosen->re[k] = 0.0f;
        chosen->im[k] = 0.0f;
    }

    // Configure exciter
    if (p.excitation == ExcitationType::Hammer) {
        chosen->hammer.trigger(chosen->velocity, p.hammerHardness);
        chosen->pluckRemaining = 0.0f;
    } else if (p.excitation == ExcitationType::Pluck) {
        chosen->hammer.active = false;
        chosen->pluckRemaining = chosen->velocity * 1.6f;
        chosen->pluckDecay = 0.80f + 0.14f * (1.0f - p.hammerHardness);
    } else {
        chosen->hammer.active = false;
        chosen->pluckRemaining = 0.0f;
        chosen->bowEnv = 0.0f;
    }

    // Configure 1D Waveguide string pair (for Piano / Plucked-Body Coupling)
    chosen->stringA.reset();
    chosen->stringB.reset();
    if (p.stringMix > 0.001f) {
        double detuneRatio = std::pow(2.0, (p.unisonDetune * 6.5) / 1200.0); // up to 6.5 cents
        chosen->stringA.configure(targetFreq, sampleRate_, p.stringInharmonicity, dampMult);
        chosen->stringB.configure(targetFreq * detuneRatio, sampleRate_, p.stringInharmonicity, dampMult);
    }
}

void RealTimeSynth::handleNoteOff(int midiNote) {
    for (auto& v : voices_) {
        if (v.active && v.midiNote == midiNote) {
            v.held = false;
            if (!sustainDown_) {
                v.sustained = false;
            }
        }
    }
}

void RealTimeSynth::process(float* outL, float* outR, int numFrames) {
    if (!outL || !outR || numFrames <= 0) return;

    drainEvents();

    SynthParams p;
    {
        std::lock_guard<std::mutex> lock(paramMutex_);
        p = params_;
    }

    std::fill(outL, outL + numFrames, 0.0f);
    std::fill(outR, outR + numFrames, 0.0f);

    double dt = 1.0 / sampleRate_;
    float masterGain = std::clamp(p.masterGain, 0.0f, 2.0f);
    float stringMix = std::clamp(p.stringMix, 0.0f, 1.0f);
    float bodyDirectMix = 1.0f - 0.65f * stringMix;
    float nonlin = std::clamp(p.nonlinearity, 0.0f, 1.0f);

    Voice* loudestVoice = nullptr;
    float maxVoiceEnergy = 0.0f;

    for (auto& v : voices_) {
        if (!v.active || v.numModes <= 0) continue;

        int numModes = v.numModes;
        int simdEnd = (numModes + 3) & ~3;
        bool damped = (!v.held && !v.sustained);

        float voiceEnergyAccum = 0.0f;

        for (int n = 0; n < numFrames; ++n) {
            // 1. Exciter force F(t)
            float force = 0.0f;
            if (p.excitation == ExcitationType::Hammer) {
                force = v.hammer.step(dt);
            } else if (p.excitation == ExcitationType::Pluck) {
                if (v.pluckRemaining > 1e-5f) {
                    force = v.pluckRemaining;
                    v.pluckRemaining *= v.pluckDecay;
                }
            } else if (p.excitation == ExcitationType::Bow) {
                // Continuous stick-slip friction excitation while note is held
                float targetEnv = v.held ? v.velocity : 0.0f;
                v.bowEnv += (targetEnv - v.bowEnv) * 0.0015f;
                if (v.bowEnv > 1e-4f) {
                    float vBody = (v.numModes > 0) ? (v.im[0] * 12.0f) : 0.0f;
                    float vRel = (0.35f + 0.65f * p.hammerHardness) - vBody;
                    // Friedlander-like nonlinear friction curve
                    float friction = vRel / (0.18f + 1.8f * vRel * vRel);
                    force = v.bowEnv * friction * 0.18f;
                }
            }

            // 2. 1D Waveguide String + Bridge Coupling to 3D Body
            float bodyInputForce = force * bodyDirectMix;
            float directStringL = 0.0f;
            float directStringR = 0.0f;

            if (stringMix > 0.001f) {
                float bodyFb = (v.numModes > 0) ? (v.im[0] * 0.015f) : 0.0f;
                float sA = v.stringA.processSample(force * 0.45f, bodyFb, damped);
                float sB = v.stringB.processSample(force * 0.45f, -bodyFb, damped);
                float bridgeForce = 0.5f * (sA + sB);

                // Inject string bridge vibration into 3D soundboard / body modes!
                bodyInputForce += bridgeForce * stringMix * 0.24f;
                // Subtle direct string radiation (near-field)
                directStringL = (0.65f * sA + 0.35f * sB) * stringMix * 0.22f;
                directStringR = (0.35f * sA + 0.65f * sB) * stringMix * 0.22f;
            }

            // 3. Nonlinear tension pitch-glide modulation (metal plate / bell shimmer)
            float nlShift = 0.0f;
            if (nonlin > 0.001f) {
                float instAmp = std::min(v.energy * 3.0f, 1.0f);
                nlShift = nonlin * 0.0018f * instAmp;
            }

            // 4. Parallel Complex Modal Resonator Bank (ARM NEON 4-wide SIMD)
            float sumL = 0.0f;
            float sumR = 0.0f;
            float frameEnergy = 0.0f;

#if FF_USE_NEON
            float32x4_t vForce = vdupq_n_f32(bodyInputForce);
            float32x4_t vNl = vdupq_n_f32(nlShift);
            float32x4_t vSumL = vdupq_n_f32(0.0f);
            float32x4_t vSumR = vdupq_n_f32(0.0f);
            float32x4_t vEnergy = vdupq_n_f32(0.0f);

            for (int k = 0; k < simdEnd; k += 4) {
                float32x4_t re = vld1q_f32(&v.re[k]);
                float32x4_t im = vld1q_f32(&v.im[k]);
                float32x4_t c  = vld1q_f32(&v.baseCos[k]);
                float32x4_t s  = vld1q_f32(&v.baseSin[k]);
                float32x4_t eg = vld1q_f32(&v.excGain[k]);
                float32x4_t oL = vld1q_f32(&v.outL[k]);
                float32x4_t oR = vld1q_f32(&v.outR[k]);

                // Small-angle nonlinear phase advance: c' = c - nl*s, s' = s + nl*c
                if (nlShift > 1e-6f) {
                    float32x4_t cNew = vfmsq_f32(c, vNl, s);
                    float32x4_t sNew = vfmaq_f32(s, vNl, c);
                    c = cNew;
                    s = sNew;
                }

                // Complex resonator update:
                // newRe = c * re - s * im
                // newIm = s * re + c * im + eg * force
                float32x4_t newRe = vfmsq_f32(vmulq_f32(c, re), s, im);
                float32x4_t newIm = vfmaq_f32(vfmaq_f32(vmulq_f32(s, re), c, im), eg, vForce);

                vst1q_f32(&v.re[k], newRe);
                vst1q_f32(&v.im[k], newIm);

                vSumL = vfmaq_f32(vSumL, newIm, oL);
                vSumR = vfmaq_f32(vSumR, newIm, oR);
                vEnergy = vfmaq_f32(vEnergy, newIm, newIm);
            }

            sumL = vaddvq_f32(vSumL);
            sumR = vaddvq_f32(vSumR);
            frameEnergy = vaddvq_f32(vEnergy);
#else
            for (int k = 0; k < numModes; ++k) {
                float re = v.re[k];
                float im = v.im[k];
                float c = v.baseCos[k];
                float s = v.baseSin[k];
                if (nlShift > 1e-6f) {
                    float cNew = c - nlShift * s;
                    float sNew = s + nlShift * c;
                    c = cNew;
                    s = sNew;
                }
                float newRe = c * re - s * im;
                float newIm = s * re + c * im + v.excGain[k] * bodyInputForce;
                v.re[k] = newRe;
                v.im[k] = newIm;
                sumL += newIm * v.outL[k];
                sumR += newIm * v.outR[k];
                frameEnergy += newIm * newIm;
            }
#endif
            v.energy = 0.995f * v.energy + 0.005f * std::sqrt(frameEnergy);
            voiceEnergyAccum += frameEnergy;

            outL[n] += (sumL + directStringL);
            outR[n] += (sumR + directStringR);
        }

        // Voice auto-release when decayed below -100 dB and exciter finished
        bool exciterIdle = (!v.hammer.active && v.pluckRemaining < 1e-5f && v.bowEnv < 1e-4f);
        if (exciterIdle && voiceEnergyAccum < 1e-10f && v.energy < 1e-5f) {
            v.active = false;
            v.clearModalState();
        } else if (v.energy > maxVoiceEnergy) {
            maxVoiceEnergy = v.energy;
            loudestVoice = &v;
        }
    }

    // Master gain & gentle soft-clipping headroom protection
    for (int n = 0; n < numFrames; ++n) {
        outL[n] = fastTanh(outL[n] * masterGain);
        outR[n] = fastTanh(outR[n] * masterGain);
    }

    // Update strike flash decay & visual modal state
    float flash = strikeFlash_.load(std::memory_order_relaxed);
    if (flash > 0.001f) {
        flash *= std::exp(-static_cast<float>(numFrames) / (static_cast<float>(sampleRate_) * 0.14f));
        strikeFlash_.store(flash, std::memory_order_relaxed);
    }

    if (visMutex_.try_lock()) {
        if (loudestVoice) {
            visModeCount_ = std::min(loudestVoice->numModes, 24);
            for (int k = 0; k < visModeCount_; ++k) {
                visModes_[k] = loudestVoice->im[k];
            }
        } else {
            visModeCount_ = 0;
        }
        visMutex_.unlock();
    }
}

void RealTimeSynth::getVisualModalState(std::vector<float>& outModeDisplacements,
                                        int& outLastStrikeVertex,
                                        float& outStrikeFlash) const {
    outLastStrikeVertex = lastStrikeVertex_.load(std::memory_order_relaxed);
    outStrikeFlash = strikeFlash_.load(std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(visMutex_);
    outModeDisplacements.assign(visModes_.begin(), visModes_.begin() + visModeCount_);
}

} // namespace ff
