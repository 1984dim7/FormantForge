#pragma once

#include "AcousticSpace.hpp"
#include "Exciter.hpp"
#include "ModalBank.hpp"
#include "WaveguideBore.hpp"
#include "WaveguideString.hpp"
#include "formant/common/SpscQueue.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>

namespace ff::dsp {

constexpr int kMaxVoices = 12;
constexpr int kNumBankSlots = 3;
constexpr int kNumSamplerSlots = 3;
constexpr int kVisualModeCount = 64;
constexpr int kVisualWaveSamples = 128;
constexpr int kSamplerMaxFrames = 120000; // 2.5 s @ 48 kHz
// MIDI channel slots for MPE expression: 0 = global (all channels), 1..16 = per-note channels.
constexpr int kNumExprChannels = 17;

// Wait-free seqlock box for trivially-copyable POD snapshots shared between threads.
// Uses relaxed uint32_t word transfers bracketed by odd/even sequence counters (zero UB, zero locks).
template <typename T>
class AtomicSeqBox {
    static_assert(std::is_trivially_copyable_v<T>);
    static constexpr size_t kNumWords = (sizeof(T) + sizeof(uint32_t) - 1) / sizeof(uint32_t);

public:
    AtomicSeqBox() noexcept {
        T def{};
        store(def);
    }

    void store(const T& src) noexcept {
        uint32_t buf[kNumWords]{};
        std::memcpy(buf, &src, sizeof(T));
        const uint32_t s = seq_.load(std::memory_order_relaxed);
        seq_.store(s + 1u, std::memory_order_seq_cst);
        for (size_t i = 0; i < kNumWords; ++i) {
            words_[i].store(buf[i], std::memory_order_relaxed);
        }
        seq_.store(s + 2u, std::memory_order_release);
    }

    bool tryLoad(T& dst) const noexcept {
        for (int attempt = 0; attempt < 4; ++attempt) {
            const uint32_t s1 = seq_.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0u) continue;
            uint32_t buf[kNumWords]{};
            for (size_t i = 0; i < kNumWords; ++i) {
                buf[i] = words_[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint32_t s2 = seq_.load(std::memory_order_relaxed);
            if (s1 == s2) {
                std::memcpy(&dst, buf, sizeof(T));
                return true;
            }
        }
        return false;
    }

private:
    std::atomic<uint32_t> seq_{0};
    std::array<std::atomic<uint32_t>, kNumWords> words_{};
};

struct SamplerBuffer {
    std::array<float, kSamplerMaxFrames> left{};
    std::array<float, kSamplerMaxFrames> right{};
    int numFrames = 0;
    double sampleRate = 48000.0;
    int rootNote = 60;
    int loopStart = 0;
    int loopEnd = 0;
    bool valid = false;
};

struct VisualTelemetry {
    std::array<float, kVisualModeCount> modeEnergy{};
    std::array<float, kVisualWaveSamples> waveform{};
    int activeModeCount = 0;
    int lastStrikeVertex = 0;
    float strikeFlash = 0.0f;
    float peakLevel = 0.0f;
    int activeVoices = 0;
};

// Converts an immutable FEM ModalSnapshot + MeshData into a fixed-size ModalBankData.
// Called on non-RT worker thread only.
void packModalBankData(const MeshData& mesh,
                       const ModalSnapshot& snapshot,
                       const InstrumentSpec& spec,
                       ModalBankData& outBank);

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine() = default;

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void prepare(double sampleRate) noexcept;

    // Non-RT thread: packs snapshot into an idle slot and publishes index atomically.
    void loadModalSnapshot(const MeshData& mesh,
                           const ModalSnapshot& snapshot,
                           const InstrumentSpec& spec) noexcept;

    // Non-RT thread: directly writes into idle slot (useful for WASM binary transfer).
    ModalBankData& acquireStagingSlot() noexcept;
    void commitStagingSlot() noexcept;

    // Thread-safe parameter updates (lock-free via atomic shadow + queue or atomic array).
    void setSynthParams(const SynthParams& params) noexcept;
    SynthParams getSynthParams() const noexcept;

    // Lock-free SI physical hammer configuration (double-buffered POD).
    void setPhysicalHammerSpec(const PhysicalHammerSpec& spec) noexcept;
    void clearPhysicalHammerSpec() noexcept;

    // Lock-free MIDI & 3D strike triggers (safe from UI, JUCE message thread, or audio thread).
    // midiChannel: 0 = channel-agnostic (legacy), 1..16 = MPE per-note channel. noteOff with
    // midiChannel 0 releases every voice playing midiNote.
    void noteOn(int midiNote, float velocity, int explicitVertexId = -1, int midiChannel = 0) noexcept;
    void noteOff(int midiNote, int midiChannel = 0) noexcept;
    void strikeVertex(int vertexId, float velocity, int midiNote = -1) noexcept;
    void setSustainPedal(bool down) noexcept;
    void setPitchBend(float semitones) noexcept;
    void allNotesOff() noexcept;

    // MPE per-note expression (SPSC event queue, zero allocation). midiChannel 0 applies to every
    // voice; 1..16 targets only voices started on that channel (channel value overrides channel 0).
    // Pressure drives Bow / AirJet / SingleReed amplitude, slide (CC74) moves the excitation
    // position along the body (U coordinate), pitch bend (semitones, +-48) retunes the voice live.
    void setChannelPressure(int midiChannel, float pressure01) noexcept;
    void setChannelSlide(int midiChannel, float slide01) noexcept;
    void setChannelPitchBend(int midiChannel, float semitones) noexcept;

    // Audio-thread-only MIDI helpers: uses a dedicated SPSC queue written only from the audio
    // callback so host MIDI events never share a producer index with UI/JS event triggers.
    void audioNoteOn(int midiNote, float velocity, int explicitVertexId = -1, int midiChannel = 0) noexcept;
    void audioNoteOff(int midiNote, int midiChannel = 0) noexcept;
    void audioSetSustainPedal(bool down) noexcept;
    void audioAllNotesOff() noexcept;
    void audioSetChannelPressure(int midiChannel, float pressure01) noexcept;
    void audioSetChannelSlide(int midiChannel, float slide01) noexcept;
    void audioSetChannelPitchBend(int midiChannel, float semitones) noexcept;

    // Real-time audio callback: 100% lock-free and zero heap allocation.
    void processBlock(float* outL, float* outR, int numFrames) noexcept;

    // Real-time Corpus-style external audio Resonator FX callback: 100% lock-free and zero heap alloc.
    void processEffectBlock(const float* inL, const float* inR, float* outL, float* outR, int numFrames) noexcept;

    // Lock-free 60fps UI visual telemetry reader.
    void readVisualTelemetry(VisualTelemetry& out) const noexcept;

    double getSampleRate() const noexcept { return sampleRate_; }

    // Offline sweet-spot capture into pre-allocated SamplerBuffer slot (zero dynamic allocs).
    int captureSweetSpot(int rootNote, float velocity = 0.90f) noexcept;
    const SamplerBuffer& getPublishedSamplerBuffer() const noexcept;

    // Diagnostics / test hooks (call from the audio thread or while audio is stopped).
    // Loop energy of stringA+stringB for the first active voice playing midiNote (0 if none).
    float voiceStringEnergy(int midiNote) const noexcept;
    // Zeroes string/modal/exciter state of a voice but keeps it held (silent, undamped).
    void silenceVoice(int midiNote) noexcept;
    float getSharedBridgeVelocity() const noexcept { return sharedBridgeVel_; }

private:
    struct Voice {
        bool active = false;
        bool held = false;
        bool sustained = false;
        int midiNote = 60;
        int strikeVertex = -1;
        float velocity = 0.0f;
        uint64_t age = 0;
        float pitchScale = 1.0f;
        float energy = 0.0f;
        float bowEnv = 0.0f;
        float bowDcIn = 0.0f;
        float bowDcOut = 0.0f;
        float breathEnv = 0.0f;
        // MPE per-note expression state.
        int midiChannel = 0;
        bool latched = false; // released: per-channel expression frozen at note-off values
        float latchPressure = -1.0f, latchSlide = -1.0f, latchBend = 0.0f;
        float pressureTarget = 1.0f, pressureSm = 1.0f;
        float bendTarget = 0.0f, bendSm = 0.0f;
        float modalBend = 0.0f;   // bend currently baked into modal cosRot/sinRot
        float appliedBend = 0.0f; // bend currently baked into waveguide delays
        float slideU = -1.0f;     // quantised strike U override (<0 = use SynthParams::strikeU)
        float pluckRemaining = 0.0f;
        float pluckDecay = 0.9f;
        uint32_t noiseRng = 0x13572468u;
        // Material surface micro-texture & stringless pluck scrape POD state (RT-safe)
        float scrapeRemaining = 0.0f;
        float scrapeDecay = 0.92f;
        float scrapeHpIn = 0.0f;
        float scrapeHpOut = 0.0f;
        float scrapeLpState = 0.0f;
        float scrapeTickDelay = 0.0f;
        float scrapeTickGain = 0.0f;
        // Held tremolo roll (rollRate > 3 Hz): time to next re-trigger and alternating hand.
        float rollTimer = 0.0f;
        uint8_t rollHand = 0;

        HammerExciter hammer;
        WaveguideString stringA;
        WaveguideString stringB;
        WaveguideString stringC; // Trichord 3rd unison string (middle/treble piano)
        bool useStringC = false;
        float hammerHpIn = 0.0f;
        float hammerHpOut = 0.0f;
        float hammerLpState = 0.0f;
        WaveguideBore bore;
        VoiceModalBank modal;

        int bankSlotIndex = 0;

        // Bridge-velocity weights for the first kBridgeModes modal slots.
        std::array<float, 8> bridgeW{};
        float ownBridge = 0.0f; // persisted own bridge contribution (previous block end)
        float lastOutL = 0.0f;
        float lastOutR = 0.0f;

        // Forge -> Sampler playback state (plain PODs: RT-safe)
        bool isSamplerVoice = false;
        double samplePos = 0.0;
        double sampleRateRatio = 1.0;
        float envGain = 0.0f;
        float envAttackStep = 0.01f;
        float envReleaseMul = 0.999f;
    };

    enum class EventType : uint8_t {
        NoteOn = 0,
        NoteOff = 1,
        StrikeVertex = 2,
        Sustain = 3,
        PitchBend = 4,
        AllNotesOff = 5,
        ChannelPressure = 6,
        ChannelSlide = 7,
        ChannelPitchBend = 8
    };

    struct Event {
        EventType type = EventType::NoteOn;
        int a = 0;
        int b = -1;
        float value = 0.0f;
        int channel = 0;
    };

    void applyEvent(const Event& e, bool fxMode) noexcept;
    void drainEvents(bool fxMode = false) noexcept;
    bool consumePublishedBank() noexcept;
    bool consumePublishedSampler() noexcept;
    void handleNoteOn(int midiNote, float velocity, int explicitVertexId, bool forceFixedPitch,
                      int midiChannel = 0) noexcept;
    void handleNoteOff(int midiNote, int midiChannel) noexcept;
    void resetExpression() noexcept;
    void resolveExpression(const Voice& v, float& pressure, float& slide, float& bend) const noexcept;
    void applyModalBend(Voice& v, float semitones) noexcept;
    void retuneWaveguides(Voice& v) noexcept;
    static float quantiseSlide(float slide01) noexcept;
    void configureVoiceBank(Voice& v, const ModalBankData& bank, const SynthParams& p, double targetFreq) noexcept;
    void configureFxBanks(const ModalBankData& bank, const SynthParams& p) noexcept;
    static void triggerSurfaceScrape(Voice& v, const ModalBankData& bank, const SynthParams& p,
                                   float velocity, double sampleRate) noexcept;
    static void stepSurfaceScrape(Voice& v, const ModalBankData& bank, const SynthParams& p,
                                  float hammerForce, float dt, float& outDirectL,
                                  float& outDirectR, float& outBodyTap) noexcept;
    static void applyNonlinearCascade(VoiceModalBank& modal, float nonlin) noexcept;
    static constexpr int kWaveRingSize = 4096;
    static constexpr int kWaveRingMask = kWaveRingSize - 1;
    void fillAdaptiveWaveform(VisualTelemetry& vt, float hintFreqHz) const noexcept;
    PhysicalHammerSpec resolvePhysicalHammerSpec(const ModalBankData& bank,
                                                 float velocity,
                                                 float hardness) const noexcept;

    double sampleRate_ = 48000.0;
    uint64_t voiceCounter_ = 0;
    bool sustainDown_ = false;
    float pitchBendSemitones_ = 0.0f;
    std::array<float, kNumExprChannels> chanPressure_{}; // <0 = unset
    std::array<float, kNumExprChannels> chanSlide_{};    // <0 = unset
    std::array<float, kNumExprChannels> chanBend_{};     // semitones
    float dcInL_ = 0.0f, dcOutL_ = 0.0f;
    float dcInR_ = 0.0f, dcOutR_ = 0.0f;
    float limiterEnv_ = 0.0f;
    float clickTailL_ = 0.0f;
    float clickTailR_ = 0.0f;
    float clickDecay_ = 0.993f;
    float prevBlockVoiceL_ = 0.0f;
    float prevBlockVoiceR_ = 0.0f;

    // Previous-sample raw and tanh-bounded sum of top-8-mode bridge velocities over all active voices.
    float sharedBridgeVel_ = 0.0f;
    float bridgeRawSum_ = 0.0f;

    // Wait-free triple-buffered ModalBankData slots allocated once in constructor.
    // Bit 2 = dirty flag (new slot ready in middle slot), bits 0..1 = middle slot index.
    std::array<std::unique_ptr<ModalBankData>, kNumBankSlots> bankSlots_;
    std::atomic<uint8_t> bankTripleState_{1u};
    std::atomic<int> bankLastCommittedSlot_{0};
    int currentAudioSlot_ = 0;
    int bankWorkerSlot_ = 2;
    int crossfadeRemaining_ = 0;
    int crossfadeTotal_ = 480;
    float fxClickTailL_ = 0.0f;
    float fxClickTailR_ = 0.0f;
    float prevFxWetL_ = 0.0f;
    float prevFxWetR_ = 0.0f;

    // Wait-free seqlock parameter snapshots
    AtomicSeqBox<SynthParams> paramBox_{};
    SynthParams cachedAudioParams_{};

    // Wait-free seqlock SI physical hammer spec
    AtomicSeqBox<PhysicalHammerSpec> physHammerBox_{};
    std::atomic<bool> useExplicitPhysHammer_{false};

    SpscQueue<Event, 1024> eventQueue_;      // non-RT / UI / JS / external triggers -> Audio
    SpscQueue<Event, 1024> audioEventQueue_; // DAW audio-thread MIDI -> AudioEngine (isolated SPSC)
    std::array<Voice, kMaxVoices> voices_{};
    AcousticSpace space_;

    // Pre-allocated wait-free triple-buffered Sweet-Spot Sampler + offline capture voice
    std::array<std::unique_ptr<SamplerBuffer>, kNumSamplerSlots> samplerSlots_;
    std::atomic<uint8_t> samplerTripleState_{1u};
    std::atomic<int> publishedSamplerViewSlot_{0};
    int currentSamplerSlot_ = 0;
    int samplerWorkerSlot_ = 2;
    std::unique_ptr<Voice> captureVoice_;

    // Pre-allocated Corpus-style stereo 3D Resonator FX banks & input conditioning (POD, zero RT alloc)
    std::unique_ptr<VoiceModalBank> fxBankL_;
    std::unique_ptr<VoiceModalBank> fxBankR_;
    int fxConfigSlot_ = -1;
    int fxMidiNote_ = 60;
    int fxLastNote_ = -1;
    float fxLastStrikeU_ = -1.0f;
    float fxLastStrikeV_ = -1.0f;
    float fxLastAngle_ = -1.0f;
    float fxLastAzimuth_ = -1.0f;
    float fxLastDamp_ = -1.0f;
    float fxLastHandDamping_ = -1.0f;
    float fxLastBright_ = -1.0f;
    float fxLastWidth_ = -1.0f;
    float fxLastBend_ = 0.0f;
    bool fxLastPitchTracked_ = true;
    float fxHpfInL_ = 0.0f, fxHpfOutL_ = 0.0f;
    float fxHpfInR_ = 0.0f, fxHpfOutR_ = 0.0f;

    // Lock-free visual telemetry double-buffer
    std::array<VisualTelemetry, 2> visBuffers_{};
    std::atomic<int> visPublishedIdx_{0};
    std::array<float, kWaveRingSize> waveRing_{};
    int waveWritePos_ = 0;
    int lastStrikeVertex_ = 0;
    float strikeFlash_ = 0.0f;
};

} // namespace ff::dsp
