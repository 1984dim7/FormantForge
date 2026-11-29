#pragma once

#include "InstrumentSpec.hpp"
#include <string>

namespace ff {

// Parses either a full .ffinst.json envelope ({name, slug, spec, synth})
// or a flat spec object into FactoryPreset. Pure C++20, zero external JSON deps.
bool parseInstrumentJson(const std::string& jsonText,
                         FactoryPreset& outPreset,
                         std::string& outError);

// Serializes a FactoryPreset to formatted .ffinst.json text.
std::string serializeInstrumentJson(const FactoryPreset& preset);

// Serializes a flat spec object (matching the Web Worker JSON format).
InstrumentSpec parseFlatSpecJson(const std::string& jsonText, const InstrumentSpec& fallback);

} // namespace ff
