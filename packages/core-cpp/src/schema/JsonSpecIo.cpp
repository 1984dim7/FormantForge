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

std::string findArrayBody(const std::string& json, const std::string& key, bool& found) {
    found = false;
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return "";
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    pos++;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) pos++;
    if (pos >= json.size() || json[pos] != '[') return "";
    int depth = 0;
    bool inStr = false;
    for (size_t i = pos; i < json.size(); ++i) {
        char ch = json[i];
        if (ch == '"' && (i == 0 || json[i - 1] != '\\')) inStr = !inStr;
        if (inStr) continue;
        if (ch == '[') depth++;
        else if (ch == ']') {
            depth--;
            if (depth == 0) {
                found = true;
                return json.substr(pos + 1, i - pos - 1);
            }
        }
    }
    return "";
}

std::vector<double> extractDoubleArray(const std::string& json, const std::string& key, bool& found) {
    std::vector<double> out;
    std::string body = findArrayBody(json, key, found);
    if (!found) return out;
    size_t i = 0;
    while (i < body.size()) {
        while (i < body.size() && (std::isspace(static_cast<unsigned char>(body[i])) || body[i] == ',')) i++;
        if (i >= body.size()) break;
        char* endPtr = nullptr;
        double v = std::strtod(body.c_str() + i, &endPtr);
        if (endPtr == body.c_str() + i) break;
        out.push_back(v);
        i = static_cast<size_t>(endPtr - body.c_str());
    }
    return out;
}

std::vector<std::string> extractObjectArray(const std::string& json, const std::string& key, bool& found) {
    std::vector<std::string> items;
    std::string body = findArrayBody(json, key, found);
    if (!found) return items;
    int depth = 0;
    bool inStr = false;
    size_t start = std::string::npos;
    for (size_t i = 0; i < body.size(); ++i) {
        char ch = body[i];
        if (ch == '"' && (i == 0 || body[i - 1] != '\\')) inStr = !inStr;
        if (inStr) continue;
        if (ch == '{') {
            if (depth == 0) start = i;
            depth++;
        } else if (ch == '}') {
            depth--;
            if (depth == 0 && start != std::string::npos) {
                items.push_back(body.substr(start, i - start + 1));
                start = std::string::npos;
            }
        }
    }
    return items;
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
        std::clamp(static_cast<int>(extractNum(jsonText, "bodyType", static_cast<double>(spec.bodyType))), 0, 12));
    spec.boundary = static_cast<BoundaryCondition>(
        std::clamp(static_cast<int>(extractNum(jsonText, "boundary", static_cast<double>(spec.boundary))), 0, 4));

    spec.lengthM = std::clamp(extractNum(jsonText, "lengthM", spec.lengthM), 0.06, 2.5);
    spec.widthM = std::clamp(extractNum(jsonText, "widthM", spec.widthM), 0.014, 1.8);
    spec.thicknessM = std::clamp(extractNum(jsonText, "thicknessM", spec.thicknessM), 0.0008, 0.09);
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
    if (matId >= 0 && matId <= 39) {
        spec.material = getMaterialPreset(static_cast<MaterialId>(matId));
    }
    std::string matName = extractStr(jsonText, "materialName", "");
    if (!matName.empty()) spec.material.name = matName;

    double eGpa = extractNum(jsonText, "youngsModulusGPa", spec.material.youngsModulusPa / 1e9);
    spec.material.youngsModulusPa = std::clamp(eGpa * 1e9, 1.0e7, 1.5e12);
    spec.material.transverseRatio = std::clamp(
        extractNum(jsonText, "anisotropyRatio", spec.material.transverseRatio), 0.03, 1.0);
    spec.material.poissonRatio = std::clamp(
        extractNum(jsonText, "poissonRatio", spec.material.poissonRatio), -0.45, 0.48);
    spec.material.densityKgM3 = std::clamp(
        extractNum(jsonText, "densityKgM3", spec.material.densityKgM3), 50.0, 25000.0);
    spec.material.rayleighAlpha = std::clamp(
        extractNum(jsonText, "rayleighAlpha", spec.material.rayleighAlpha), 0.05, 18.0);
    spec.material.rayleighBeta = std::clamp(
        extractNum(jsonText, "rayleighBeta", spec.material.rayleighBeta), 1e-9, 1e-5);
    spec.material.grainAngleDeg = extractNum(jsonText, "grainAngleDeg", spec.material.grainAngleDeg);

    spec.cavity.enabled = extractNum(jsonText, "cavityEnabled", spec.cavity.enabled ? 1.0 : 0.0) >= 0.5;
    spec.cavity.cavityVolumeM3 = std::clamp(
        extractNum(jsonText, "cavityVolumeM3", spec.cavity.cavityVolumeM3), 0.0005, 0.5);
    spec.cavity.soundholeRadiusM = std::clamp(
        extractNum(jsonText, "soundholeRadiusM", spec.cavity.soundholeRadiusM), 0.008, 0.25);

    spec.stringNetwork.enabled = extractNum(jsonText, "stringsEnabled", spec.stringNetwork.enabled ? 1.0 : 0.0) >= 0.5;
    spec.stringNetwork.numDisplayStrings = std::clamp(
        static_cast<int>(extractNum(jsonText, "stringCount", spec.stringNetwork.numDisplayStrings)), 1, 24);
    spec.stringNetwork.stringMaterial = std::clamp(
        static_cast<int>(extractNum(jsonText, "stringMaterial", spec.stringNetwork.stringMaterial)), 0, 4);
    spec.stringNetwork.stringGaugeMm = std::clamp(
        extractNum(jsonText, "stringGaugeMm", spec.stringNetwork.stringGaugeMm), 0.20, 2.50);
    spec.stringNetwork.stringTensionN = std::clamp(
        extractNum(jsonText, "stringTensionN", spec.stringNetwork.stringTensionN), 15.0, 220.0);
    spec.stringNetwork.bridgeU = std::clamp(extractNum(jsonText, "bridgeU", spec.stringNetwork.bridgeU), 0.1, 0.9);
    spec.stringNetwork.bridgeV = std::clamp(extractNum(jsonText, "bridgeV", spec.stringNetwork.bridgeV), 0.1, 0.9);

    bool foundOutline = false;
    auto outline = extractDoubleArray(jsonText, "outline", foundOutline);
    if (foundOutline) {
        spec.outlineRadii.clear();
        for (double v : outline) spec.outlineRadii.push_back(std::clamp(v, 0.25, 1.0));
    } else if (spec.bodyType != BodyGeneratorType::OutlineShell) {
        spec.outlineRadii.clear();
    }
    spec.outlineMirror = extractNum(jsonText, "outlineMirror", spec.outlineMirror ? 1.0 : 0.0) >= 0.5;

    bool foundLathe = false;
    auto lathe = extractDoubleArray(jsonText, "lathe", foundLathe);
    if (foundLathe) {
        spec.latheRadii.clear();
        for (double v : lathe) spec.latheRadii.push_back(std::clamp(v, 0.05, 1.0));
    } else if (spec.bodyType != BodyGeneratorType::LatheBody) {
        spec.latheRadii.clear();
    }
    spec.latheOpenAngleRad = std::clamp(extractNum(jsonText, "latheOpenAngleRad", spec.latheOpenAngleRad), 0.0, 3.14);
    spec.wallThicknessM = std::clamp(extractNum(jsonText, "wallThicknessM", spec.wallThicknessM), 0.0008, 0.09);

    const std::string parsedPresetName = extractStr(jsonText, "presetName", "");
    if (!parsedPresetName.empty()) {
        spec.presetName = parsedPresetName;
    }

    bool foundArr = false;

    auto holeObjs = extractObjectArray(jsonText, "holes", foundArr);
    if (foundArr) {
        spec.holes.clear();
        for (size_t i = 0; i < holeObjs.size() && i < 4; ++i) {
            HoleSpec h;
            h.u = std::clamp(extractNum(holeObjs[i], "u", 0.5), 0.05, 0.95);
            h.v = std::clamp(extractNum(holeObjs[i], "v", 0.5), 0.05, 0.95);
            h.radiusM = std::clamp(extractNum(holeObjs[i], "radiusM", 0.04), 0.004, 0.4);
            spec.holes.push_back(h);
        }
    }

    auto ribObjs = extractObjectArray(jsonText, "ribs", foundArr);
    if (foundArr) {
        spec.ribs.clear();
        for (size_t i = 0; i < ribObjs.size() && i < 12; ++i) {
            RibSpec r;
            r.uStart = std::clamp(extractNum(ribObjs[i], "uStart", 0.15), 0.02, 0.98);
            r.vStart = std::clamp(extractNum(ribObjs[i], "vStart", 0.15), 0.02, 0.98);
            r.uEnd = std::clamp(extractNum(ribObjs[i], "uEnd", 0.85), 0.02, 0.98);
            r.vEnd = std::clamp(extractNum(ribObjs[i], "vEnd", 0.85), 0.02, 0.98);
            r.width = std::clamp(extractNum(ribObjs[i], "width", 0.014), 0.002, 0.06);
            r.height = std::clamp(extractNum(ribObjs[i], "height", spec.ribHeightM), 0.002, 0.06);
            spec.ribs.push_back(r);
        }
    }

    if (jsonText.find("\"support\"") != std::string::npos) {
        std::string supBlock = findSection(jsonText, "support");
        spec.support.mode = static_cast<SupportMode>(
            std::clamp(static_cast<int>(extractNum(supBlock, "mode", static_cast<double>(spec.support.mode))), 0, 2));
        auto ptObjs = extractObjectArray(supBlock, "points", foundArr);
        if (foundArr) {
            spec.support.points.clear();
            for (size_t i = 0; i < ptObjs.size() && i < 6; ++i) {
                ClampPoint cp;
                cp.u = std::clamp(extractNum(ptObjs[i], "u", 0.5), 0.02, 0.98);
                cp.v = std::clamp(extractNum(ptObjs[i], "v", 0.5), 0.02, 0.98);
                cp.radiusM = std::clamp(extractNum(ptObjs[i], "radiusM", 0.025), 0.005, 0.15);
                spec.support.points.push_back(cp);
            }
        }
    }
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
    sp.roomType = std::clamp(static_cast<int>(extractNum(synthBlock, "roomType", sp.roomType)), 0, 7);
    sp.roomMix = static_cast<float>(std::clamp(extractNum(synthBlock, "roomMix", sp.roomMix), 0.0, 1.0));
    sp.roomSize = static_cast<float>(std::clamp(extractNum(synthBlock, "roomSize", sp.roomSize), 0.5, 2.0));
    sp.roomDecay = static_cast<float>(std::clamp(extractNum(synthBlock, "roomDecay", sp.roomDecay), 0.0, 1.0));
    sp.playMode = std::clamp(static_cast<int>(extractNum(synthBlock, "playMode", sp.playMode)), 0, 2);
    sp.samplerRoot = std::clamp(static_cast<int>(extractNum(synthBlock, "samplerRoot", sp.samplerRoot)), 36, 84);
    sp.samplerAttack = static_cast<float>(std::clamp(extractNum(synthBlock, "samplerAttack", sp.samplerAttack), 0.001, 0.5));
    sp.samplerRelease = static_cast<float>(std::clamp(extractNum(synthBlock, "samplerRelease", sp.samplerRelease), 0.02, 3.0));
    sp.samplerLoop = extractNum(synthBlock, "samplerLoop", sp.samplerLoop ? 1.0 : 0.0) >= 0.5;
    sp.strikeAngle = static_cast<float>(std::clamp(extractNum(synthBlock, "strikeAngle", sp.strikeAngle), 0.0, 85.0));
    sp.strikeAzimuth = static_cast<float>(std::clamp(extractNum(synthBlock, "strikeAzimuth", sp.strikeAzimuth), 0.0, 360.0));
    sp.surfaceTexture = static_cast<float>(std::clamp(extractNum(synthBlock, "surfaceTexture", sp.surfaceTexture), 0.0, 1.0));
    sp.handDamping = static_cast<float>(std::clamp(extractNum(synthBlock, "handDamping", sp.handDamping), 0.0, 1.0));
    sp.fxMix = static_cast<float>(std::clamp(extractNum(synthBlock, "fxMix", sp.fxMix), 0.0, 1.0));
    sp.fxInputGain = static_cast<float>(std::clamp(extractNum(synthBlock, "fxInputGain", sp.fxInputGain), 0.0, 2.0));
    sp.fxInputHpf = static_cast<float>(std::clamp(extractNum(synthBlock, "fxInputHpf", sp.fxInputHpf), 20.0, 2000.0));
    sp.physicsMode = extractNum(synthBlock, "physicsMode", sp.physicsMode ? 1.0 : 0.0) >= 0.5;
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
        << "    \"presetName\": \"" << escapeJson(p.spec.presetName) << "\",\n"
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
        << "    \"stringCount\": " << p.spec.stringNetwork.numDisplayStrings << ",\n"
        << "    \"stringMaterial\": " << p.spec.stringNetwork.stringMaterial << ",\n"
        << "    \"stringGaugeMm\": " << p.spec.stringNetwork.stringGaugeMm << ",\n"
        << "    \"stringTensionN\": " << p.spec.stringNetwork.stringTensionN << ",\n"
        << "    \"bridgeU\": " << p.spec.stringNetwork.bridgeU << ",\n"
        << "    \"bridgeV\": " << p.spec.stringNetwork.bridgeV;
    if (!p.spec.outlineRadii.empty()) {
        oss << ",\n    \"outline\": [";
        for (size_t i = 0; i < p.spec.outlineRadii.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << p.spec.outlineRadii[i];
        }
        oss << "],\n    \"outlineMirror\": " << (p.spec.outlineMirror ? "true" : "false");
    }
    if (!p.spec.latheRadii.empty()) {
        oss << ",\n    \"lathe\": [";
        for (size_t i = 0; i < p.spec.latheRadii.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << p.spec.latheRadii[i];
        }
        oss << "],\n    \"latheOpenAngleRad\": " << p.spec.latheOpenAngleRad
            << ",\n    \"wallThicknessM\": " << p.spec.wallThicknessM;
    }
    if (!p.spec.holes.empty()) {
        oss << ",\n    \"holes\": [";
        for (size_t i = 0; i < p.spec.holes.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << "{\"u\": " << p.spec.holes[i].u << ", \"v\": " << p.spec.holes[i].v
                << ", \"radiusM\": " << p.spec.holes[i].radiusM << "}";
        }
        oss << "]";
    }
    if (!p.spec.ribs.empty()) {
        oss << ",\n    \"ribs\": [";
        for (size_t i = 0; i < p.spec.ribs.size(); ++i) {
            if (i > 0) oss << ", ";
            const auto& r = p.spec.ribs[i];
            oss << "{\"uStart\": " << r.uStart << ", \"vStart\": " << r.vStart
                << ", \"uEnd\": " << r.uEnd << ", \"vEnd\": " << r.vEnd
                << ", \"width\": " << r.width << ", \"height\": " << r.height << "}";
        }
        oss << "]";
    }
    if (p.spec.bodyType == BodyGeneratorType::OutlineShell ||
        p.spec.bodyType == BodyGeneratorType::LatheBody ||
        !p.spec.support.points.empty()) {
        oss << ",\n    \"support\": {\"mode\": " << static_cast<int>(p.spec.support.mode) << ", \"points\": [";
        for (size_t i = 0; i < p.spec.support.points.size(); ++i) {
            if (i > 0) oss << ", ";
            const auto& pt = p.spec.support.points[i];
            oss << "{\"u\": " << pt.u << ", \"v\": " << pt.v << ", \"radiusM\": " << pt.radiusM << "}";
        }
        oss << "]}";
    }
    oss << "\n  },\n"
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
        << "    \"rollRate\": " << p.synth.rollRate << ",\n"
        << "    \"roomType\": " << p.synth.roomType << ",\n"
        << "    \"roomMix\": " << p.synth.roomMix << ",\n"
        << "    \"roomSize\": " << p.synth.roomSize << ",\n"
        << "    \"roomDecay\": " << p.synth.roomDecay << ",\n"
        << "    \"playMode\": " << p.synth.playMode << ",\n"
        << "    \"samplerRoot\": " << p.synth.samplerRoot << ",\n"
        << "    \"samplerAttack\": " << p.synth.samplerAttack << ",\n"
        << "    \"samplerRelease\": " << p.synth.samplerRelease << ",\n"
        << "    \"samplerLoop\": " << (p.synth.samplerLoop ? "true" : "false") << ",\n"
        << "    \"strikeAngle\": " << p.synth.strikeAngle << ",\n"
        << "    \"strikeAzimuth\": " << p.synth.strikeAzimuth << ",\n"
        << "    \"surfaceTexture\": " << p.synth.surfaceTexture << ",\n"
        << "    \"handDamping\": " << p.synth.handDamping << ",\n"
        << "    \"fxMix\": " << p.synth.fxMix << ",\n"
        << "    \"fxInputGain\": " << p.synth.fxInputGain << ",\n"
        << "    \"fxInputHpf\": " << p.synth.fxInputHpf << ",\n"
        << "    \"physicsMode\": " << (p.synth.physicsMode ? "true" : "false") << "\n"
        << "  }\n"
        << "}\n";
    return oss.str();
}

} // namespace ff
