#pragma once

#include "InstrumentSpec.hpp"
#include <array>
#include <string>
#include <vector>

namespace ff {

enum class ParamId : int {
    Excitation = 0,
    StrikeU = 1,
    StrikeV = 2,
    HammerHardness = 3,
    Damping = 4,
    Brightness = 5,
    StringMix = 6,
    Inharmonicity = 7,
    UnisonDetune = 8,
    Nonlinearity = 9,
    StereoWidth = 10,
    MasterGain = 11,
    PitchTracked = 12,
    RollRate = 13,
    RoomType = 14,
    RoomMix = 15,
    RoomSize = 16,
    PlayMode = 17,
    SamplerRoot = 18,
    SamplerAttack = 19,
    SamplerRelease = 20,
    SamplerLoop = 21,
    StrikeAngle = 22,
    SurfaceTexture = 23,
    FxMix = 24,
    FxInputGain = 25,
    FxInputHpf = 26,
    PhysicsMode = 27,
    StrikeAzimuth = 28,
    HandDamping = 29,
    RoomDecay = 30,
    Count = 31
};

struct ParamDescriptor {
    ParamId id;
    const char* key;
    const char* label;
    float minValue;
    float maxValue;
    float defaultValue;
    bool isBoolean = false;
    bool isStepped = false;
};

inline const std::array<ParamDescriptor, static_cast<size_t>(ParamId::Count)>& getParamDescriptors() {
    static const std::array<ParamDescriptor, static_cast<size_t>(ParamId::Count)> kParams = {{
        {ParamId::Excitation,      "excitation",      "Excitation",       0.0f, 4.0f, 0.0f, false, true},
        {ParamId::StrikeU,         "strikeU",         "Strike X",         0.0f, 1.0f, 0.46f},
        {ParamId::StrikeV,         "strikeV",         "Strike Y",         0.0f, 1.0f, 0.48f},
        {ParamId::HammerHardness,  "hammerHardness",  "Hammer Hardness",  0.0f, 1.0f, 0.62f},
        {ParamId::Damping,         "dampingScale",    "Damping",          0.15f, 3.0f, 0.85f},
        {ParamId::Brightness,      "brightness",      "Brightness",       0.0f, 1.0f, 0.58f},
        {ParamId::StringMix,       "stringMix",       "String Coupling",  0.0f, 1.0f, 0.0f},
        {ParamId::Inharmonicity,   "inharmonicity",   "Inharmonicity",    0.0f, 1.0f, 0.32f},
        {ParamId::UnisonDetune,    "unisonDetune",    "Unison Detune",    0.0f, 1.0f, 0.22f},
        {ParamId::Nonlinearity,    "nonlinearity",    "Nonlinear Shimmer",0.0f, 1.0f, 0.16f},
        {ParamId::StereoWidth,     "stereoWidth",     "Stereo Width",     0.0f, 1.5f, 1.05f},
        {ParamId::MasterGain,      "masterGain",      "Master Gain",      0.0f, 1.5f, 0.82f},
        {ParamId::PitchTracked,    "pitchTracked",    "Pitch Tracked",    0.0f, 1.0f, 1.0f, true, true},
        {ParamId::RollRate,        "rollRate",        "Mallet Roll / Bounce", 0.0f, 18.0f, 0.0f},
        {ParamId::RoomType,        "roomType",        "Acoustic Room",    0.0f, 7.0f, 2.0f, false, true},
        {ParamId::RoomMix,         "roomMix",         "Room Mix",         0.0f, 1.0f, 0.28f},
        {ParamId::RoomSize,        "roomSize",        "Room Size",        0.5f, 2.0f, 1.0f},
        {ParamId::PlayMode,        "playMode",        "Play Mode",        0.0f, 2.0f, 0.0f, false, true},
        {ParamId::SamplerRoot,     "samplerRoot",     "Sampler Root",     36.0f, 84.0f, 60.0f, false, true},
        {ParamId::SamplerAttack,   "samplerAttack",   "Sampler Attack",   0.001f, 0.5f, 0.004f},
        {ParamId::SamplerRelease,  "samplerRelease",  "Sampler Release",  0.02f, 3.0f, 0.45f},
        {ParamId::SamplerLoop,     "samplerLoop",     "Sampler Loop",     0.0f, 1.0f, 0.0f, true, true},
        {ParamId::StrikeAngle,     "strikeAngle",     "Strike Angle",     0.0f, 85.0f, 12.0f},
        {ParamId::SurfaceTexture,  "surfaceTexture",  "Surface Texture",  0.0f, 1.0f, 0.45f},
        {ParamId::FxMix,           "fxMix",           "Resonator Mix",    0.0f, 1.0f, 0.65f},
        {ParamId::FxInputGain,     "fxInputGain",     "Input Drive",      0.0f, 2.0f, 1.0f},
        {ParamId::FxInputHpf,      "fxInputHpf",      "Input HPF",        20.0f, 2000.0f, 60.0f},
        {ParamId::PhysicsMode,     "physicsMode",     "Physics Mode",     0.0f, 1.0f, 0.0f, true, true},
        {ParamId::StrikeAzimuth,   "strikeAzimuth",   "Strike Direction", 0.0f, 360.0f, 0.0f},
        {ParamId::HandDamping,     "handDamping",     "Hand Damping",     0.0f, 1.0f, 0.0f},
        {ParamId::RoomDecay,       "roomDecay",       "Room Decay",       0.0f, 1.0f, 0.45f}
    }};
    return kParams;
}

inline void applyParamToSynth(SynthParams& s, ParamId id, float v) {
    switch (id) {
        case ParamId::Excitation: {
            int iv = static_cast<int>(v + 0.5f);
            iv = iv < 0 ? 0 : (iv > 4 ? 4 : iv);
            s.excitation = static_cast<ExcitationType>(iv);
            break;
        }
        case ParamId::StrikeU: s.strikeU = v; break;
        case ParamId::StrikeV: s.strikeV = v; break;
        case ParamId::HammerHardness: s.hammerHardness = v; break;
        case ParamId::Damping: s.dampingScale = v; break;
        case ParamId::Brightness: s.brightness = v; break;
        case ParamId::StringMix: s.stringMix = v; break;
        case ParamId::Inharmonicity: s.stringInharmonicity = v; break;
        case ParamId::UnisonDetune: s.unisonDetune = v; break;
        case ParamId::Nonlinearity: s.nonlinearity = v; break;
        case ParamId::StereoWidth: s.stereoWidth = v; break;
        case ParamId::MasterGain: s.masterGain = v; break;
        case ParamId::PitchTracked: s.pitchTracked = (v >= 0.5f); break;
        case ParamId::RollRate: s.rollRate = v < 0.0f ? 0.0f : (v > 18.0f ? 18.0f : v); break;
        case ParamId::RoomType: {
            int iv = static_cast<int>(v + 0.5f);
            s.roomType = iv < 0 ? 0 : (iv > 7 ? 7 : iv);
            break;
        }
        case ParamId::RoomMix: s.roomMix = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case ParamId::RoomSize: s.roomSize = v < 0.5f ? 0.5f : (v > 2.0f ? 2.0f : v); break;
        case ParamId::PlayMode: {
            int iv = static_cast<int>(v + 0.5f);
            s.playMode = iv < 0 ? 0 : (iv > 2 ? 2 : iv);
            break;
        }
        case ParamId::SamplerRoot: {
            int iv = static_cast<int>(v + 0.5f);
            s.samplerRoot = iv < 36 ? 36 : (iv > 84 ? 84 : iv);
            break;
        }
        case ParamId::SamplerAttack: s.samplerAttack = v < 0.001f ? 0.001f : (v > 0.5f ? 0.5f : v); break;
        case ParamId::SamplerRelease: s.samplerRelease = v < 0.02f ? 0.02f : (v > 3.0f ? 3.0f : v); break;
        case ParamId::SamplerLoop: s.samplerLoop = (v >= 0.5f); break;
        case ParamId::StrikeAngle: s.strikeAngle = v < 0.0f ? 0.0f : (v > 85.0f ? 85.0f : v); break;
        case ParamId::SurfaceTexture: s.surfaceTexture = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case ParamId::FxMix: s.fxMix = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case ParamId::FxInputGain: s.fxInputGain = v < 0.0f ? 0.0f : (v > 2.0f ? 2.0f : v); break;
        case ParamId::FxInputHpf: s.fxInputHpf = v < 20.0f ? 20.0f : (v > 2000.0f ? 2000.0f : v); break;
        case ParamId::PhysicsMode: s.physicsMode = (v >= 0.5f); break;
        case ParamId::StrikeAzimuth: s.strikeAzimuth = v < 0.0f ? 0.0f : (v > 360.0f ? 360.0f : v); break;
        case ParamId::HandDamping: s.handDamping = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case ParamId::RoomDecay: s.roomDecay = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case ParamId::Count: break;
    }
}

// Material library + Factory preset helpers implemented in SchemaPresets.cpp
MaterialParams getMaterialPreset(MaterialId id);
std::vector<FactoryPreset> getFactoryPresets();
FactoryPreset getFactoryPresetByIndex(int index);

} // namespace ff
