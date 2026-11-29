#include "formant/schema/JsonSpecIo.hpp"
#include "formant/schema/ParamRegistry.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace ff {

namespace {

std::string findSection(const std::string& json, const std::string& sectionKey) {
    std::string needle = "\"" + sectionKey + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return json;
    size_t brace = json.find('{', pos + needle.size());
    if (brace == std::string::npos) return json;

    int depth = 0;
    bool inStr = false;
    for (size_t i = brace; i < json.size(); ++i) {
        char ch = json[i];
        if (ch == '"' && (i == 0 || json[i - 1] != '\\')) inStr = !inStr;
        if (inStr) continue;
        if (ch == '{') depth++;
        else if (ch == '}') {
            depth--;
            if (depth == 0) return json.substr(brace, i - brace + 1);
        }
    }
    return json;
}

double extractNum(const std::string& json, const std::string& key, double fallback) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    pos++;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) pos++;
    if (pos >= json.size()) return fallback;
    if (json.compare(pos, 4, "true") == 0) return 1.0;
    if (json.compare(pos, 5, "false") == 0) return 0.0;
    char* endPtr = nullptr;
    double val = std::strtod(json.c_str() + pos, &endPtr);
    return (endPtr != json.c_str() + pos) ? val : fallback;
}

std::string extractStr(const std::string& json, const std::string& key, const std::string& fallback) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    size_t q1 = json.find('"', pos + 1);
    if (q1 == std::string::npos) return fallback;
    size_t q2 = q1 + 1;
    while (q2 < json.size()) {
        if (json[q2] == '"' && json[q2 - 1] != '\\') break;
        q2++;
    }
    if (q2 >= json.size()) return fallback;
    return json.substr(q1 + 1, q2 - q1 - 1);
}

std::string escapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

} // namespace

InstrumentSpec parseFlatSpecJson(const std::string& jsonText, const InstrumentSpec& fallback) {
    int presetIdx = static_cast<int>(extractNum(jsonText, "presetId", -1));
    InstrumentSpec spec = (presetIdx >= 0) ? getFactoryPresetByIndex(presetIdx).spec : fallback;

    spec.bodyType = static_cast<BodyGeneratorType>(
        std::clamp(static_cast<int>(extractNum(jsonText, "bodyType", static_cast<double>(spec.bodyType))), 0, 8));
    spec.boundary = static_cast<BoundaryCondition>(
        std::clamp(static_cast<int>(extractNum(jsonText, "boundary", static_cast<double>(spec.boundary))), 0, 4));

    spec.lengthM = std::clamp(extractNum(jsonText, "lengthM", spec.lengthM), 0.06, 2.5);
    spec.widthM = std::clamp(extractNum(jsonText, "widthM", spec.widthM), 0.014, 1.8);
    spec.thicknessM = std::clamp(extractNum(jsonText, "thicknessM", spec.thicknessM), 0.0015, 0.09);
    spec.archHeightM = std::clamp(extractNum(jsonText, "archHeightM", spec.archHeightM), 0.0, 0.12);
    spec.undercutDepth = std::clamp(extractNum(jsonText, "undercutDepth", spec.undercutDepth), 0.0, 0.72);
    spec.waistCurve = std::clamp(extractNum(jsonText, "waistCurve", spec.waistCurve), 0.0, 1.0);
    spec.edgeTaperRatio = std::clamp(extractNum(jsonText, "edgeTaperRatio", spec.edgeTaperRatio), 0.35, 1.2);
    spec.micDistanceRatio = std::clamp(extractNum(jsonText, "micDistanceRatio", spec.micDistanceRatio), 0.25, 3.0);
    spec.micAngleDeg = std::clamp(extractNum(jsonText, "micAngleDeg", spec.micAngleDeg), 0.0, 90.0);
    spec.micHeightRatio = std::clamp(extractNum(jsonText, "micHeightRatio", spec.micHeightRatio), -0.5, 1.5);
    spec.ribCount = std::clamp(static_cast<int>(extractNum(jsonText, "ribCount", spec.ribCount)), 0, 12);
    spec.ribStiffnessScale = std::clamp(extractNum(jsonText, "ribStiffnessScale", spec.ribStiffnessScale), 0.1, 4.0);
    spec.ribHeightM = std::clamp(extractNum(jsonText, "ribHeightM", spec.ribHeightM), 0.004, 0.06);

    int matId = static_cast<int>(extractNum(jsonText, "materialId", static_cast<double>(spec.material.id)));
    if (matId >= 0 && matId <= 12) {
        spec.material = getMaterialPreset(static_cast<MaterialId>(matId));
    }
    std::string matName = extractStr(jsonText, "materialName", "");
    if (!matName.empty()) spec.material.name = matName;

    double eGpa = extractNum(jsonText, "youngsModulusGPa", spec.material.youngsModulusPa / 1e9);
    spec.material.youngsModulusPa = std::clamp(eGpa * 1e9, 1.0e8, 1.5e12);
    spec.material.transverseRatio = std::clamp(
        extractNum(jsonText, "anisotropyRatio", spec.material.transverseRatio), 0.03, 1.0);
    spec.material.poissonRatio = std::clamp(
        extractNum(jsonText, "poissonRatio", spec.material.poissonRatio), 0.05, 0.47);
    spec.material.densityKgM3 = std::clamp(
        extractNum(jsonText, "densityKgM3", spec.material.densityKgM3), 50.0, 25000.0);
    spec.material.rayleighAlpha = std::clamp(
        extractNum(jsonText, "rayleighAlpha", spec.material.rayleighAlpha), 0.05, 12.0);
    spec.material.rayleighBeta = std::clamp(
        extractNum(jsonText, "rayleighBeta", spec.material.rayleighBeta), 1e-9, 1e-5);
    spec.material.grainAngleDeg = extractNum(jsonText, "grainAngleDeg", spec.material.grainAngleDeg);

    spec.cavity.enabled = extractNum(jsonText, "cavityEnabled", spec.cavity.enabled ? 1.0 : 0.0) >= 0.5;
    spec.cavity.cavityVolumeM3 = std::clamp(
        extractNum(jsonText, "cavityVolumeM3", spec.cavity.cavityVolumeM3), 0.0005, 0.5);
    spec.cavity.soundholeRadiusM = std::clamp(
        extractNum(jsonText, "soundholeRadiusM", spec.cavity.soundholeRadiusM), 0.008, 0.25);

    spec.stringNetwork.enabled = extractNum(jsonText, "stringsEnabled", spec.stringNetwork.enabled ? 1.0 : 0.0) >= 0.5;
    spec.stringNetwork.bridgeU = std::clamp(extractNum(jsonText, "bridgeU", spec.stringNetwork.bridgeU), 0.1, 0.9);
    spec.stringNetwork.bridgeV = std::clamp(extractNum(jsonText, "bridgeV", spec.stringNetwork.bridgeV), 0.1, 0.9);
    return spec;
}

bool parseInstrumentJson(const std::string& jsonText,
                         FactoryPreset& outPreset,
                         std::string& outError) {
    if (jsonText.find('{') == std::string::npos) {
        outError = "Invalid JSON: missing '{'";
        return false;
    }

    FactoryPreset base = getFactoryPresetByIndex(0);
    std::string specBlock = findSection(jsonText, "spec");
    std::string synthBlock = findSection(jsonText, "synth");

    outPreset.id = static_cast<int>(extractNum(jsonText, "id", 0));
    outPreset.name = extractStr(jsonText, "name", "Custom Formant Instrument");
    outPreset.slug = extractStr(jsonText, "slug", "custom-instrument");

    outPreset.spec = parseFlatSpecJson(specBlock, base.spec);
    outPreset.spec.presetName = outPreset.name;

    SynthParams sp = base.synth;
    sp.excitation = static_cast<ExcitationType>(
        std::clamp(static_cast<int>(extractNum(synthBlock, "excitation", static_cast<double>(sp.excitation))), 0, 4));
    sp.pitchTracked = extractNum(synthBlock, "pitchTracked", sp.pitchTracked ? 1.0 : 0.0) >= 0.5;
    sp.strikeU = static_cast<float>(std::clamp(extractNum(synthBlock, "strikeU", sp.strikeU), 0.0, 1.0));
    sp.strikeV = static_cast<float>(std::clamp(extractNum(synthBlock, "strikeV", sp.strikeV), 0.0, 1.0));
    sp.hammerHardness = static_cast<float>(std::clamp(extractNum(synthBlock, "hammerHardness", sp.hammerHardness), 0.0, 1.0));
    sp.dampingScale = static_cast<float>(std::clamp(extractNum(synthBlock, "dampingScale", sp.dampingScale), 0.12, 3.5));
    sp.brightness = static_cast<float>(std::clamp(extractNum(synthBlock, "brightness", sp.brightness), 0.0, 1.0));
    sp.stringMix = static_cast<float>(std::clamp(extractNum(synthBlock, "stringMix", sp.stringMix), 0.0, 1.0));
    sp.stringInharmonicity = static_cast<float>(std::clamp(extractNum(synthBlock, "inharmonicity", sp.stringInharmonicity), 0.0, 1.0));
    sp.unisonDetune = static_cast<float>(std::clamp(extractNum(synthBlock, "unisonDetune", sp.unisonDetune), 0.0, 1.0));
    sp.nonlinearity = static_cast<float>(std::clamp(extractNum(synthBlock, "nonlinearity", sp.nonlinearity), 0.0, 1.0));
    sp.stereoWidth = static_cast<float>(std::clamp(extractNum(synthBlock, "stereoWidth", sp.stereoWidth), 0.0, 1.5));
    sp.masterGain = static_cast<float>(std::clamp(extractNum(synthBlock, "masterGain", sp.masterGain), 0.0, 1.5));
    sp.rollRate = static_cast<float>(std::clamp(extractNum(synthBlock, "rollRate", sp.rollRate), 0.0, 18.0));
    outPreset.synth = sp;

    return true;
}

std::string serializeInstrumentJson(const FactoryPreset& p) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schemaVersion\": 2,\n"
        << "  \"id\": " << p.id << ",\n"
        << "  \"slug\": \"" << escapeJson(p.slug) << "\",\n"
        << "  \"name\": \"" << escapeJson(p.name) << "\",\n"
        << "  \"spec\": {\n"
        << "    \"presetId\": " << p.id << ",\n"
        << "    \"bodyType\": " << static_cast<int>(p.spec.bodyType) << ",\n"
        << "    \"boundary\": " << static_cast<int>(p.spec.boundary) << ",\n"
        << "    \"lengthM\": " << p.spec.lengthM << ",\n"
        << "    \"widthM\": " << p.spec.widthM << ",\n"
        << "    \"thicknessM\": " << p.spec.thicknessM << ",\n"
        << "    \"archHeightM\": " << p.spec.archHeightM << ",\n"
        << "    \"undercutDepth\": " << p.spec.undercutDepth << ",\n"
        << "    \"waistCurve\": " << p.spec.waistCurve << ",\n"
        << "    \"edgeTaperRatio\": " << p.spec.edgeTaperRatio << ",\n"
        << "    \"micDistanceRatio\": " << p.spec.micDistanceRatio << ",\n"
        << "    \"micAngleDeg\": " << p.spec.micAngleDeg << ",\n"
        << "    \"micHeightRatio\": " << p.spec.micHeightRatio << ",\n"
        << "    \"ribCount\": " << p.spec.ribCount << ",\n"
        << "    \"ribStiffnessScale\": " << p.spec.ribStiffnessScale << ",\n"
        << "    \"ribHeightM\": " << p.spec.ribHeightM << ",\n"
        << "    \"materialId\": " << static_cast<int>(p.spec.material.id) << ",\n"
        << "    \"materialName\": \"" << escapeJson(p.spec.material.name) << "\",\n"
        << "    \"youngsModulusGPa\": " << (p.spec.material.youngsModulusPa / 1e9) << ",\n"
        << "    \"anisotropyRatio\": " << p.spec.material.transverseRatio << ",\n"
        << "    \"poissonRatio\": " << p.spec.material.poissonRatio << ",\n"
        << "    \"densityKgM3\": " << p.spec.material.densityKgM3 << ",\n"
        << "    \"rayleighAlpha\": " << p.spec.material.rayleighAlpha << ",\n"
        << "    \"rayleighBeta\": " << p.spec.material.rayleighBeta << ",\n"
        << "    \"grainAngleDeg\": " << p.spec.material.grainAngleDeg << ",\n"
        << "    \"cavityEnabled\": " << (p.spec.cavity.enabled ? "true" : "false") << ",\n"
        << "    \"cavityVolumeM3\": " << p.spec.cavity.cavityVolumeM3 << ",\n"
        << "    \"soundholeRadiusM\": " << p.spec.cavity.soundholeRadiusM << ",\n"
        << "    \"stringsEnabled\": " << (p.spec.stringNetwork.enabled ? "true" : "false") << ",\n"
        << "    \"bridgeU\": " << p.spec.stringNetwork.bridgeU << ",\n"
        << "    \"bridgeV\": " << p.spec.stringNetwork.bridgeV << "\n"
        << "  },\n"
        << "  \"synth\": {\n"
        << "    \"excitation\": " << static_cast<int>(p.synth.excitation) << ",\n"
        << "    \"pitchTracked\": " << (p.synth.pitchTracked ? "true" : "false") << ",\n"
        << "    \"strikeU\": " << p.synth.strikeU << ",\n"
        << "    \"strikeV\": " << p.synth.strikeV << ",\n"
        << "    \"hammerHardness\": " << p.synth.hammerHardness << ",\n"
        << "    \"dampingScale\": " << p.synth.dampingScale << ",\n"
        << "    \"brightness\": " << p.synth.brightness << ",\n"
        << "    \"stringMix\": " << p.synth.stringMix << ",\n"
        << "    \"inharmonicity\": " << p.synth.stringInharmonicity << ",\n"
        << "    \"unisonDetune\": " << p.synth.unisonDetune << ",\n"
        << "    \"nonlinearity\": " << p.synth.nonlinearity << ",\n"
        << "    \"stereoWidth\": " << p.synth.stereoWidth << ",\n"
        << "    \"masterGain\": " << p.synth.masterGain << ",\n"
        << "    \"rollRate\": " << p.synth.rollRate << "\n"
        << "  }\n"
        << "}\n";
    return oss.str();
}

} // namespace ff
