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
    Count = 14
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
        {ParamId::StringMix,       "stringMix",       "String Coupling",  0.0f, 1.0f, 0.78f},
        {ParamId::Inharmonicity,   "inharmonicity",   "Inharmonicity",    0.0f, 1.0f, 0.32f},
        {ParamId::UnisonDetune,    "unisonDetune",    "Unison Detune",    0.0f, 1.0f, 0.22f},
        {ParamId::Nonlinearity,    "nonlinearity",    "Nonlinear Shimmer",0.0f, 1.0f, 0.16f},
        {ParamId::StereoWidth,     "stereoWidth",     "Stereo Width",     0.0f, 1.5f, 1.05f},
        {ParamId::MasterGain,      "masterGain",      "Master Gain",      0.0f, 1.5f, 0.82f},
        {ParamId::PitchTracked,    "pitchTracked",    "Pitch Tracked",    0.0f, 1.0f, 1.0f, true, true},
        {ParamId::RollRate,        "rollRate",        "Mallet Roll / Bounce", 0.0f, 18.0f, 0.0f}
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
        case ParamId::Count: break;
    }
}

// Material library + Factory preset helpers implemented in SchemaPresets.cpp
MaterialParams getMaterialPreset(MaterialId id);
std::vector<FactoryPreset> getFactoryPresets();
FactoryPreset getFactoryPresetByIndex(int index);

} // namespace ff
