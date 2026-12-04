#pragma once

#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ObjStlLoader.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

class FormantForgeProcessor final : public juce::AudioProcessor,
                                    private juce::AudioProcessorValueTreeState::Listener {
public:
    FormantForgeProcessor();
    ~FormantForgeProcessor() override;

#ifdef FORMANT_IS_FX
    const juce::String getName() const override { return "FormantForge FX"; }
#else
    const juce::String getName() const override { return "FormantForge"; }
#endif
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    double getTailLengthSeconds() const override { return 3.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI & Host integration helpers (safe from message thread)
    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts_; }
    ff::dsp::AudioEngine& getAudioEngine() noexcept { return audioEngine_; }

    void requestSpecSolve(const ff::InstrumentSpec& spec, uint64_t reqId = 0);
    void requestCustomMeshSolve(std::vector<uint8_t> bytes,
                                const juce::String& filename,
                                const ff::InstrumentSpec& spec,
                                uint64_t reqId = 0);
    void setParamFromUi(int paramId, float value);
    void beginParamGesture(int paramId);
    void endParamGesture(int paramId);

    juce::var getAllParamsVar() const;
    juce::var consumeDirtyParamsVar();
    juce::var getLatestSpecVar() const;
    bool copyLatestHostSpecIfNewer(uint64_t& inOutRevision, juce::var& outSpecVar) const;
    void setCompareSlotsJson(const juce::String& json);
    juce::String getCompareSlotsJson() const;
    void refreshLicenseStatus(bool licensed) noexcept;

    juce::var getFactoryPresetsVar() const;
    bool copyLatestSolvedPayloadIfNewer(uint64_t& inOutRevision, juce::var& outPayload) const;
    void requestCaptureSweetSpot(int rootNote, float velocity);
    bool copyLatestCaptureResultIfNewer(uint64_t& inOutRevision, juce::var& outPayload) const;
    juce::MemoryBlock buildCapturedWavBlock() const;
    void getCapturedMeta(bool& outValid, int& outFrames, double& outSampleRate) const;

    static ff::InstrumentSpec parseSpecVar(const juce::var& v, const ff::InstrumentSpec& fallback);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void femWorkerLoop();
    static juce::var serializeSolutionVar(const ff::MeshData& mesh,
                                          const ff::ModalSnapshot& snap,
                                          const ff::InstrumentSpec& spec,
                                          uint64_t reqId = 0);

    // MPE / MIDI expression routing state (audio thread only, plain POD => allocation free).
    struct MidiExpressionState {
        std::array<float, 17> bendRangeSemis{}; // indexed by MIDI channel 1..16
        std::array<uint8_t, 17> rpnMsb{};
        std::array<uint8_t, 17> rpnLsb{};
        std::array<uint8_t, 17> dataMsb{};
        int lowerMembers = 0; // MPE lower zone: master ch1, members ch2..(1+n)
        int upperMembers = 0; // MPE upper zone: master ch16, members ch(16-n)..15
        void reset() noexcept;
        // Engine channel for a 1-based MIDI channel: member channels stay per-note, everything
        // else (non-MPE input, master channels) addresses all voices via channel 0.
        int engineChannel(int midiChannel) const noexcept;
        void setZone(bool lower, int members) noexcept;
    };
    void handleMidiController(const juce::MidiMessage& msg) noexcept;
    MidiExpressionState midiExpr_;

    ff::dsp::AudioEngine audioEngine_;
    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, static_cast<size_t>(ff::ParamId::Count)> rawParamPtrs_{};
    std::unordered_map<juce::String, int> paramKeyToId_;
    std::atomic<uint64_t> dirtyParamMask_{0};
    std::atomic<int> uiParamWriteDepth_{0};

    std::atomic<bool> isLicensed_{true};
    double hostSampleRate_ = 48000.0;
    uint64_t demoSampleCounter_ = 0;

    int currentProgram_ = 0;

    // Background FEM worker thread (never touched by audio callback)
    std::thread femThread_;
    mutable std::mutex femMutex_;
    std::condition_variable femCv_;
    bool femDirty_ = false;
    bool captureRequested_ = false;
    int captureRootNote_ = 60;
    float captureVelocity_ = 0.92f;
    bool femQuit_ = false;
    uint64_t pendingSolveReqId_ = 0;
    ff::InstrumentSpec pendingSpec_;
    bool hasCustomMesh_ = false;
    std::vector<uint8_t> pendingMeshBytes_;
    juce::String pendingMeshName_;

    mutable std::mutex uiStateMutex_;
    ff::InstrumentSpec activeSpec_;
    ff::InstrumentSpec latestRequestedSpec_;
    bool savedIsCustomMesh_ = false;
    std::vector<uint8_t> savedCustomMeshBytes_;
    juce::String savedCustomMeshName_;
    juce::var solvedMeshPayload_;
    juce::var capturePayload_;
    juce::String compareSlotsJson_;
    std::atomic<uint64_t> solvedRevision_{0};
    std::atomic<uint64_t> captureRevision_{0};
    std::atomic<uint64_t> hostSpecRevision_{0};

    // Protected cache for Sweet-Spot Sampler WAV export (worker writes, UI reads — never blocks audio).
    mutable std::mutex samplerExportMutex_;
    juce::MemoryBlock capturedWavCache_;
    int capturedFramesCache_ = 0;
    double capturedSampleRateCache_ = 48000.0;
    bool capturedValidCache_ = false;
    int lastCaptureRootNote_ = 60;
    float lastCaptureVelocity_ = 0.92f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormantForgeProcessor)
};
