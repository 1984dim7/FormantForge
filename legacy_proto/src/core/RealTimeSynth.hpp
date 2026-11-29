#pragma once

#include "FemSolver.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace ff {

enum class ExcitationType : int {
    Hammer = 0, // Hertz nonlinear contact hammer / mallet
    Pluck = 1,  // Sharp displacement release
    Bow = 2     // Continuous stick-slip friction
};

struct SynthParams {
    ExcitationType excitation = ExcitationType::Hammer;
    bool pitchTracked = true;      // Scale modal frequencies to MIDI note pitch

    float strikeU = 0.5f;          // Normalized strike position X (0..1)
    float strikeV = 0.5f;          // Normalized strike position Y (0..1)
    float hammerHardness = 0.55f;  // 0 = soft felt mallet, 1 = hard metal striker
    float dampingScale = 1.0f;     // Multiplier on physical Rayleigh damping (0.1..5.0)
    float brightness = 0.5f;       // High-frequency mode emphasis / tilt (-1..1 mapped 0..1)

    // 1D String + 3D Body Coupling (Piano / Plucked string + Soundboard mode)
    float stringMix = 0.0f;        // 0 = pure 3D body percussion, 1 = full string->body coupling
    float stringInharmonicity = 0.25f; // Piano string stiffness dispersion (0..1)
    float unisonDetune = 0.18f;    // Detune between unison string pair (0..1)

    // Nonlinearity & output
    float nonlinearity = 0.15f;    // Amplitude-dependent pitch glide / shimmer (0..1)
    float stereoWidth = 1.0f;      // PAT stereo spread (0..1.5)
    float masterGain = 0.75f;      // Output gain
};

class RealTimeSynth {
public:
    static constexpr int kMaxVoices = 12;
    static constexpr int kMaxModesPerVoice = 192;

    RealTimeSynth();
    ~RealTimeSynth() = default;

    void prepare(double sampleRate);

    // Thread-safe model hot-swap (called from background FEM worker thread)
    void setModalModel(std::shared_ptr<ModalModel> model);
    std::shared_ptr<ModalModel> getModalModel() const;

    // Parameter updates (safe from UI / AU parameter thread)
    void setParams(const SynthParams& params);
    SynthParams getParams() const;

    // MIDI & Direct 3D Strike Triggers (safe from audio or UI thread via lock-free queue)
    void noteOn(int midiNote, float velocity, int explicitVertexId = -1);
    void noteOff(int midiNote);
    void setSustainPedal(bool down);
    void setPitchBend(float semitones); // -2..+2 typical
    void strikeVertex(int vertexId, float velocity, int midiNote = -1);
    void allNotesOff();

    // Audio callback: renders stereo block (lock-free, real-time safe)
    void process(float* outL, float* outR, int numFrames);

    // Visualization: reads instantaneous modal amplitudes of the most active voice
    void getVisualModalState(std::vector<float>& outModeDisplacements,
                             int& outLastStrikeVertex,
                             float& outStrikeFlash) const;

    double getSampleRate() const { return sampleRate_; }

private:
    struct WaveguideString {
        static constexpr int kMaxDelay = 4096;
        std::array<float, kMaxDelay> buf{};
        int writePos = 0;
        float delaySamples = 100.0f;
        float lpState = 0.0f;
        float apState = 0.0f;
        float apCoeff = 0.0f;
        float lossGain = 0.996f;
        float dampingCoeff = 0.2f;
        float lastOut = 0.0f;

        void reset() {
            buf.fill(0.0f);
            writePos = 0;
            lpState = 0.0f;
            apState = 0.0f;
            lastOut = 0.0f;
        }
        void configure(double freqHz, double sampleRate, float inharmonicity, float damping);
        float processSample(float excitation, float bodyFeedback, bool damped);
    };

    struct HammerExciter {
        bool active = false;
        double pos = 0.0;
        double vel = 0.0;
        double bodyPos = 0.0;
        double bodyVel = 0.0;
        double mass = 0.01;
        double stiffness = 1e7;
        double bodyStiffness = 1e6;
        double bodyDamp = 200.0;
        double peakForce = 1.0;

        void trigger(float velocity, float hardness);
        float step(double dt);
    };

    struct Voice {
        bool active = false;
        bool held = false;
        bool sustained = false;
        int midiNote = 60;
        int strikeVertex = 0;
        float velocity = 0.0f;
        uint64_t age = 0;
        float pitchScale = 1.0f;
        float energy = 0.0f;
        float bowPhase = 0.0f;
        float bowEnv = 0.0f;

        HammerExciter hammer;
        WaveguideString stringA;
        WaveguideString stringB;
        float pluckRemaining = 0.0f;
        float pluckDecay = 0.9f;

        // Structure-of-Arrays (16-byte aligned for ARM NEON SIMD)
        int numModes = 0;
        alignas(16) std::array<float, kMaxModesPerVoice> re{};
        alignas(16) std::array<float, kMaxModesPerVoice> im{};
        alignas(16) std::array<float, kMaxModesPerVoice> cosRot{};
        alignas(16) std::array<float, kMaxModesPerVoice> sinRot{};
        alignas(16) std::array<float, kMaxModesPerVoice> baseCos{};
        alignas(16) std::array<float, kMaxModesPerVoice> baseSin{};
        alignas(16) std::array<float, kMaxModesPerVoice> excGain{};
        alignas(16) std::array<float, kMaxModesPerVoice> outL{};
        alignas(16) std::array<float, kMaxModesPerVoice> outR{};

        std::shared_ptr<const ModalModel> modelRef;

        void clearModalState();
    };

    enum class EventType : uint8_t {
        NoteOn,
        NoteOff,
        StrikeVertex,
        Sustain,
        PitchBend,
        AllNotesOff
    };

    struct Event {
        EventType type = EventType::NoteOn;
        int a = 0;
        int b = -1;
        float value = 0.0f;
    };

    static constexpr int kQueueCapacity = 256;
    std::array<Event, kQueueCapacity> eventQueue_{};
    std::atomic<uint32_t> queueWrite_{0};
    std::atomic<uint32_t> queueRead_{0};

    void pushEvent(const Event& e);
    void drainEvents();
    void handleNoteOn(int midiNote, float velocity, int explicitVertex, bool forceFixedPitch);
    void handleNoteOff(int midiNote);

    double sampleRate_ = 48000.0;
    uint64_t voiceCounter_ = 0;
    bool sustainDown_ = false;
    float pitchBendSemitones_ = 0.0f;

    std::array<Voice, kMaxVoices> voices_{};

    // Thread-safe model & parameter holders
    mutable std::mutex modelMutex_;
    std::shared_ptr<ModalModel> activeModel_;

    mutable std::mutex paramMutex_;
    SynthParams params_{};

    // Lock-free visual telemetry
    mutable std::mutex visMutex_;
    std::array<float, kMaxModesPerVoice> visModes_{};
    int visModeCount_ = 0;
    std::atomic<int> lastStrikeVertex_{0};
    std::atomic<float> strikeFlash_{0.0f};
};

} // namespace ff
