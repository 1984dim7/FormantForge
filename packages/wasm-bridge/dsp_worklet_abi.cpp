#include "formant/dsp/AudioEngine.hpp"
#include "formant/schema/ParamRegistry.hpp"
#include <algorithm>
#include <cstring>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define FF_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define FF_EXPORT
#endif

using namespace ff;
using namespace ff::dsp;

namespace {

AudioEngine& engine() {
    static AudioEngine inst;
    return inst;
}

constexpr int kMaxBlockFrames = 1024;
alignas(16) float g_inL[kMaxBlockFrames];
alignas(16) float g_inR[kMaxBlockFrames];
alignas(16) float g_outL[kMaxBlockFrames];
alignas(16) float g_outR[kMaxBlockFrames];
alignas(16) float g_visFlat[kVisualModeCount + 4 + kVisualWaveSamples];

// Flat staging transfer buffers (eliminates any C++/JS struct layout coupling)
constexpr int kMaxUploadF32 = 5 + kMaxModes * 7 + kMaxSpatialSlots * kMaxModes * 3;
constexpr int kMaxUploadU16 = kMaxMeshVertices + kUvGridSize * kUvGridSize;
alignas(16) float g_uploadF32[kMaxUploadF32];
alignas(16) uint16_t g_uploadU16[kMaxUploadU16];

SynthParams g_shadowParams{};

} // namespace

extern "C" {

FF_EXPORT void wasm_dsp_init(double sampleRate) {
    engine().prepare(sampleRate);
    g_shadowParams = SynthParams{};
    engine().setSynthParams(g_shadowParams);
}

FF_EXPORT float* wasm_dsp_get_upload_f32_ptr() {
    return g_uploadF32;
}

FF_EXPORT uint16_t* wasm_dsp_get_upload_u16_ptr() {
    return g_uploadU16;
}

FF_EXPORT void wasm_dsp_commit_bank(int numModes,
                                    int numVertices,
                                    int numSpatialSlots,
                                    int bridgeSlot,
                                    double meanFreqHz) {
    ModalBankData& slot = engine().acquireStagingSlot();
    int nm = std::clamp(numModes, 0, kMaxModes);
    int nv = std::clamp(numVertices, 0, kMaxMeshVertices);
    int ns = std::clamp(numSpatialSlots, 0, kMaxSpatialSlots);

    slot.numModes = nm;
    slot.numVertices = nv;
    slot.numSpatialSlots = ns;
    slot.bridgeSlot = std::clamp(bridgeSlot, 0, std::max(ns - 1, 0));
    slot.meanFreqHz = meanFreqHz > 20.0 ? meanFreqHz : 220.0;

    int off = 0;
    slot.globalMaxGain = std::max(g_uploadF32[off++], 1e-4f);
    slot.physGlobalMaxGain = std::max(g_uploadF32[off++], 1e-6f);
    slot.surfaceRoughness = std::clamp(g_uploadF32[off++], 0.02f, 1.0f);
    slot.surfaceHardness = std::clamp(g_uploadF32[off++], 0.05f, 1.0f);
    slot.isAxisymmetric = (g_uploadF32[off++] >= 0.5f) ? 1 : 0;

    for (int i = 0; i < nm; ++i) slot.freqHz[static_cast<size_t>(i)] = g_uploadF32[off++];
    for (int i = 0; i < nm; ++i) slot.dampingRate[static_cast<size_t>(i)] = g_uploadF32[off++];
    for (int i = 0; i < nm; ++i) slot.leftGain[static_cast<size_t>(i)] = g_uploadF32[off++];
    for (int i = 0; i < nm; ++i) slot.rightGain[static_cast<size_t>(i)] = g_uploadF32[off++];
    for (int i = 0; i < nm; ++i) slot.bridgeGain[static_cast<size_t>(i)] = g_uploadF32[off++];
    for (int i = 0; i < nm; ++i) slot.eigenvectorScale[static_cast<size_t>(i)] = std::max(g_uploadF32[off++], 1e-6f);
    for (int i = 0; i < nm; ++i) slot.modeFlags[static_cast<size_t>(i)] = static_cast<uint8_t>(std::max(0.0f, g_uploadF32[off++] + 0.5f));

    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            slot.spatialGains[static_cast<size_t>(s) * kMaxModes + static_cast<size_t>(m)] = g_uploadF32[off++];
        }
    }
    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            slot.spatialGainsT1[static_cast<size_t>(s) * kMaxModes + static_cast<size_t>(m)] = g_uploadF32[off++];
        }
    }
    for (int s = 0; s < ns; ++s) {
        for (int m = 0; m < nm; ++m) {
            slot.spatialGainsT2[static_cast<size_t>(s) * kMaxModes + static_cast<size_t>(m)] = g_uploadF32[off++];
        }
    }

    int uOff = 0;
    for (int v = 0; v < nv; ++v) slot.vertexToSlot[static_cast<size_t>(v)] = g_uploadU16[uOff++];
    for (int g = 0; g < kUvGridSize * kUvGridSize; ++g) {
        slot.uvGridToSlot[static_cast<size_t>(g)] = g_uploadU16[uOff++];
    }

    engine().commitStagingSlot();
}

FF_EXPORT void wasm_dsp_set_param(int paramId, float value) {
    if (paramId < 0 || paramId >= static_cast<int>(ParamId::Count)) return;
    applyParamToSynth(g_shadowParams, static_cast<ParamId>(paramId), value);
    engine().setSynthParams(g_shadowParams);
}

FF_EXPORT void wasm_dsp_note_on(int midiNote, float velocity, int vertexId) {
    engine().noteOn(midiNote, velocity, vertexId);
}

FF_EXPORT void wasm_dsp_note_off(int midiNote) {
    engine().noteOff(midiNote);
}

FF_EXPORT void wasm_dsp_strike_vertex(int vertexId, float velocity, int midiNote) {
    engine().strikeVertex(vertexId, velocity, midiNote);
}

FF_EXPORT void wasm_dsp_sustain(int down) {
    engine().setSustainPedal(down != 0);
}

FF_EXPORT void wasm_dsp_pitch_bend(float semitones) {
    engine().setPitchBend(semitones);
}

FF_EXPORT void wasm_dsp_all_notes_off() {
    engine().allNotesOff();
}

FF_EXPORT float* wasm_dsp_get_in_l_ptr() {
    return g_inL;
}

FF_EXPORT float* wasm_dsp_get_in_r_ptr() {
    return g_inR;
}

FF_EXPORT float* wasm_dsp_get_out_l_ptr() {
    return g_outL;
}

FF_EXPORT float* wasm_dsp_get_out_r_ptr() {
    return g_outR;
}

FF_EXPORT void wasm_dsp_process(int numFrames) {
    int n = std::clamp(numFrames, 1, kMaxBlockFrames);
    engine().processBlock(g_outL, g_outR, n);
}

FF_EXPORT void wasm_dsp_process_fx(int numFrames) {
    int n = std::clamp(numFrames, 1, kMaxBlockFrames);
    engine().processEffectBlock(g_inL, g_inR, g_outL, g_outR, n);
}

FF_EXPORT float* wasm_dsp_get_visual_ptr() {
    VisualTelemetry vt;
    engine().readVisualTelemetry(vt);
    for (int i = 0; i < kVisualModeCount; ++i) {
        g_visFlat[i] = vt.modeEnergy[static_cast<size_t>(i)];
    }
    g_visFlat[kVisualModeCount + 0] = static_cast<float>(vt.activeModeCount);
    g_visFlat[kVisualModeCount + 1] = static_cast<float>(vt.lastStrikeVertex);
    g_visFlat[kVisualModeCount + 2] = vt.strikeFlash;
    g_visFlat[kVisualModeCount + 3] = vt.peakLevel;
    for (int i = 0; i < kVisualWaveSamples; ++i) {
        g_visFlat[kVisualModeCount + 4 + i] = vt.waveform[static_cast<size_t>(i)];
    }
    return g_visFlat;
}

FF_EXPORT int wasm_dsp_capture_sweet_spot(int rootNote, float velocity) {
    return engine().captureSweetSpot(rootNote, velocity) ? 1 : 0;
}

FF_EXPORT const float* wasm_dsp_get_sampler_l_ptr() {
    const auto& sb = engine().getPublishedSamplerBuffer();
    return sb.valid ? sb.left.data() : nullptr;
}

FF_EXPORT const float* wasm_dsp_get_sampler_r_ptr() {
    const auto& sb = engine().getPublishedSamplerBuffer();
    return sb.valid ? sb.right.data() : nullptr;
}

FF_EXPORT int wasm_dsp_get_sampler_frames() {
    const auto& sb = engine().getPublishedSamplerBuffer();
    return sb.valid ? sb.numFrames : 0;
}

FF_EXPORT int wasm_dsp_get_sampler_root() {
    const auto& sb = engine().getPublishedSamplerBuffer();
    return sb.valid ? sb.rootNote : 60;
}

FF_EXPORT float wasm_dsp_get_sampler_sr() {
    const auto& sb = engine().getPublishedSamplerBuffer();
    return sb.sampleRate;
}

} // extern "C"
