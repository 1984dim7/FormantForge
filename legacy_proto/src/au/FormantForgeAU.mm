#include "../core/FemSolver.hpp"
#include "../core/Material.hpp"
#include "../core/Mesh3D.hpp"
#include "../core/RealTimeSynth.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AudioUnit.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

using namespace ff;

namespace {

enum ParamID : AudioUnitParameterID {
    kParamShape = 0,
    kParamMaterial = 1,
    kParamBoundary = 2,
    kParamExcitation = 3,
    kParamStrikeU = 4,
    kParamStrikeV = 5,
    kParamHardness = 6,
    kParamDamping = 7,
    kParamBrightness = 8,
    kParamStringMix = 9,
    kParamInharmonicity = 10,
    kParamNonlinearity = 11,
    kParamMasterGain = 12,
    kNumParams = 13
};

struct ParamSpec {
    const char* name;
    float minVal;
    float maxVal;
    float defVal;
    AudioUnitParameterUnit unit;
};

static const ParamSpec kParamSpecs[kNumParams] = {
    {"3D Shape",          0.0f, 4.0f, 2.0f, kAudioUnitParameterUnit_Indexed},
    {"Material",          0.0f, 6.0f, 0.0f, kAudioUnitParameterUnit_Indexed},
    {"Boundary",          0.0f, 3.0f, 0.0f, kAudioUnitParameterUnit_Indexed},
    {"Excitation",        0.0f, 2.0f, 0.0f, kAudioUnitParameterUnit_Indexed},
    {"Strike X",          0.0f, 1.0f, 0.25f, kAudioUnitParameterUnit_Generic},
    {"Strike Y",          0.0f, 1.0f, 0.50f, kAudioUnitParameterUnit_Generic},
    {"Hammer Hardness",   0.0f, 1.0f, 0.65f, kAudioUnitParameterUnit_Generic},
    {"Damping",           0.15f, 3.0f, 0.85f, kAudioUnitParameterUnit_Generic},
    {"Brightness",        0.0f, 1.0f, 0.55f, kAudioUnitParameterUnit_Generic},
    {"String Coupling",   0.0f, 1.0f, 0.0f, kAudioUnitParameterUnit_Generic},
    {"Inharmonicity",     0.0f, 1.0f, 0.28f, kAudioUnitParameterUnit_Generic},
    {"Nonlinearity",      0.0f, 1.0f, 0.18f, kAudioUnitParameterUnit_Generic},
    {"Master Gain",       0.0f, 1.5f, 0.80f, kAudioUnitParameterUnit_LinearGain},
};

struct FactoryPresetDef {
    SInt32 number;
    const char* name;
    float values[kNumParams];
};

static const FactoryPresetDef kFactoryPresets[] = {
    {0, "Bronze Cathedral Bell",      {2, 0, 1, 0, 0.15f, 0.50f, 0.72f, 0.70f, 0.58f, 0.00f, 0.25f, 0.22f, 0.82f}},
    {1, "Rosewood Marimba",           {0, 4, 0, 0, 0.50f, 0.50f, 0.28f, 0.95f, 0.44f, 0.00f, 0.15f, 0.05f, 0.90f}},
    {2, "Spruce Soundboard Piano",    {1, 3, 2, 0, 0.42f, 0.50f, 0.58f, 0.85f, 0.55f, 0.82f, 0.32f, 0.12f, 0.85f}},
    {3, "Crystal Singing Bowl (Bow)", {2, 5, 1, 2, 0.18f, 0.50f, 0.45f, 0.55f, 0.50f, 0.00f, 0.15f, 0.10f, 0.85f}},
    {4, "Steel Resonant Plate",       {1, 2, 0, 0, 0.22f, 0.30f, 0.80f, 0.78f, 0.65f, 0.00f, 0.20f, 0.30f, 0.78f}},
};
static constexpr int kNumPresets = sizeof(kFactoryPresets) / sizeof(kFactoryPresets[0]);

struct FormantForgeAUInstance {
    AudioComponentPlugInInterface plugInInterface;
    AudioComponentInstance componentInstance = nullptr;

    RealTimeSynth synth;
    AudioStreamBasicDescription streamFormat{};
    UInt32 maxFramesPerSlice = 4096;
    bool initialized = false;
    SInt32 currentPreset = 0;

    float params[kNumParams]{};

    // Async FEM recomputation worker thread (keeps audio thread 100% real-time safe)
    std::thread femThread;
    std::mutex femMutex;
    std::condition_variable femCv;
    bool femDirty = false;
    bool femQuit = false;
    int reqShape = 2;
    int reqMaterial = 0;
    int reqBoundary = 1;

    FormantForgeAUInstance() {
        for (AudioUnitParameterID i = 0; i < kNumParams; ++i) {
            params[i] = kParamSpecs[i].defVal;
        }
        // Default stereo non-interleaved float32 @ 48 kHz
        streamFormat.mSampleRate = 48000.0;
        streamFormat.mFormatID = kAudioFormatLinearPCM;
        streamFormat.mFormatFlags = static_cast<UInt32>(kAudioFormatFlagsNativeFloatPacked) |
                                    static_cast<UInt32>(kAudioFormatFlagIsNonInterleaved);
        streamFormat.mBytesPerPacket = sizeof(float);
        streamFormat.mFramesPerPacket = 1;
        streamFormat.mBytesPerFrame = sizeof(float);
        streamFormat.mChannelsPerFrame = 2;
        streamFormat.mBitsPerChannel = 32;

        applyPreset(0);
        // Perform fast initial synchronous FEM solve so first note sounds immediately
        solveModelNow(reqShape, reqMaterial, reqBoundary);

        femThread = std::thread([this]() { this->femWorkerLoop(); });
    }

    ~FormantForgeAUInstance() {
        {
            std::lock_guard<std::mutex> lock(femMutex);
            femQuit = true;
        }
        femCv.notify_all();
        if (femThread.joinable()) femThread.join();
    }

    void solveModelNow(int shapeIdx, int matIdx, int bcIdx) {
        ShapeParams sp;
        sp.type = static_cast<ShapeType>(std::clamp(shapeIdx, 0, 4));
        sp.boundary = static_cast<BoundaryCondition>(std::clamp(bcIdx, 0, 3));
        sp.resolution = 1;

        switch (sp.type) {
            case ShapeType::Bar:
                sp.length = 0.34; sp.width = 0.055; sp.thickness = 0.020; sp.archDepth = 0.40;
                break;
            case ShapeType::Plate:
                sp.length = 0.55; sp.width = 0.42; sp.thickness = 0.010; sp.archDepth = 0.0;
                break;
            case ShapeType::Bell:
                sp.length = 0.24; sp.width = 0.22; sp.thickness = 0.014; sp.archDepth = 0.40;
                break;
            case ShapeType::Tube:
                sp.length = 0.45; sp.width = 0.042; sp.thickness = 0.004; sp.archDepth = 0.0;
                break;
            case ShapeType::HollowBox:
                sp.length = 0.36; sp.width = 0.26; sp.thickness = 0.010; sp.archDepth = 0.0;
                break;
            default: break;
        }

        Material mat = Material::fromPreset(static_cast<MaterialPreset>(std::clamp(matIdx, 0, 6)));
        TetMesh mesh = MeshGenerator::generate(sp);
        FemSolveOptions opt;
        opt.maxModes = 128;
        auto model = FemSolver::solve(mesh, mat, sp, opt);
        if (model && !model->modes.empty()) {
            synth.setModalModel(std::move(model));
        }
    }

    void femWorkerLoop() {
        while (true) {
            int s = 0, m = 0, b = 0;
            {
                std::unique_lock<std::mutex> lock(femMutex);
                femCv.wait(lock, [this]() { return femQuit || femDirty; });
                if (femQuit) break;
                s = reqShape;
                m = reqMaterial;
                b = reqBoundary;
                femDirty = false;
            }
            solveModelNow(s, m, b);
        }
    }

    void syncSynthParams() {
        SynthParams p;
        p.excitation = static_cast<ExcitationType>(std::clamp(static_cast<int>(std::lround(params[kParamExcitation])), 0, 2));
        p.pitchTracked = true;
        p.strikeU = params[kParamStrikeU];
        p.strikeV = params[kParamStrikeV];
        p.hammerHardness = params[kParamHardness];
        p.dampingScale = params[kParamDamping];
        p.brightness = params[kParamBrightness];
        p.stringMix = params[kParamStringMix];
        p.stringInharmonicity = params[kParamInharmonicity];
        p.unisonDetune = 0.22f;
        p.nonlinearity = params[kParamNonlinearity];
        p.masterGain = params[kParamMasterGain];
        synth.setParams(p);
    }

    void setParam(AudioUnitParameterID pid, float value) {
        if (pid >= kNumParams) return;
        value = std::clamp(value, kParamSpecs[pid].minVal, kParamSpecs[pid].maxVal);
        bool geomChanged = false;
        if (pid == kParamShape || pid == kParamMaterial || pid == kParamBoundary) {
            if (std::lround(params[pid]) != std::lround(value)) {
                geomChanged = true;
            }
        }
        params[pid] = value;
        syncSynthParams();

        if (geomChanged) {
            {
                std::lock_guard<std::mutex> lock(femMutex);
                reqShape = static_cast<int>(std::lround(params[kParamShape]));
                reqMaterial = static_cast<int>(std::lround(params[kParamMaterial]));
                reqBoundary = static_cast<int>(std::lround(params[kParamBoundary]));
                femDirty = true;
            }
            femCv.notify_one();
        }
    }

    void applyPreset(int idx) {
        if (idx < 0 || idx >= kNumPresets) return;
        currentPreset = idx;
        for (AudioUnitParameterID i = 0; i < kNumParams; ++i) {
            params[i] = kFactoryPresets[idx].values[i];
        }
        syncSynthParams();
        {
            std::lock_guard<std::mutex> lock(femMutex);
            reqShape = static_cast<int>(std::lround(params[kParamShape]));
            reqMaterial = static_cast<int>(std::lround(params[kParamMaterial]));
            reqBoundary = static_cast<int>(std::lround(params[kParamBoundary]));
            femDirty = true;
        }
        femCv.notify_one();
    }
};

// ============================================================================
// AudioUnit v2 C-API Dispatch Implementation
// ============================================================================

static OSStatus AU_Open(void* self, AudioComponentInstance inInstance) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    au->componentInstance = inInstance;
    return noErr;
}

static OSStatus AU_Close(void* self) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    delete au;
    return noErr;
}

static OSStatus AU_Initialize(void* self) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    au->synth.prepare(au->streamFormat.mSampleRate);
    au->initialized = true;
    return noErr;
}

static OSStatus AU_Uninitialize(void* self) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    au->synth.allNotesOff();
    au->initialized = false;
    return noErr;
}

static OSStatus AU_Reset(void* self, AudioUnitScope, AudioUnitElement) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    au->synth.allNotesOff();
    return noErr;
}

static OSStatus AU_GetPropertyInfo(void*,
                                   AudioUnitPropertyID inID,
                                   AudioUnitScope inScope,
                                   AudioUnitElement inElement,
                                   UInt32* outDataSize,
                                   Boolean* outWritable) {
    auto setOut = [&](UInt32 size, Boolean writable) {
        if (outDataSize) *outDataSize = size;
        if (outWritable) *outWritable = writable;
    };

    switch (inID) {
        case kAudioUnitProperty_ElementCount:
            setOut(sizeof(UInt32), false);
            return noErr;
        case kAudioUnitProperty_StreamFormat:
            if (inScope == kAudioUnitScope_Output && inElement == 0) {
                setOut(sizeof(AudioStreamBasicDescription), true);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_SampleRate:
            setOut(sizeof(Float64), true);
            return noErr;
        case kAudioUnitProperty_MaximumFramesPerSlice:
            setOut(sizeof(UInt32), true);
            return noErr;
        case kAudioUnitProperty_ParameterList:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(AudioUnitParameterID) * kNumParams, false);
                return noErr;
            }
            setOut(0, false);
            return noErr;
        case kAudioUnitProperty_ParameterInfo:
            if (inScope == kAudioUnitScope_Global && inElement < kNumParams) {
                setOut(sizeof(AudioUnitParameterInfo), false);
                return noErr;
            }
            return kAudioUnitErr_InvalidParameter;
        case kAudioUnitProperty_FactoryPresets:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(CFArrayRef), false);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_PresentPreset:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(AUPreset), true);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_SupportedNumChannels:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(AUChannelInfo), false);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_Latency:
        case kAudioUnitProperty_TailTime:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(Float64), false);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_ClassInfo:
            if (inScope == kAudioUnitScope_Global) {
                setOut(sizeof(CFPropertyListRef), true);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        default:
            return kAudioUnitErr_InvalidProperty;
    }
}

static OSStatus AU_GetProperty(void* self,
                               AudioUnitPropertyID inID,
                               AudioUnitScope inScope,
                               AudioUnitElement inElement,
                               void* outData,
                               UInt32* ioDataSize) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    if (!outData || !ioDataSize) return kAudioUnitErr_InvalidParameter;

    switch (inID) {
        case kAudioUnitProperty_ElementCount: {
            UInt32 count = 0;
            if (inScope == kAudioUnitScope_Output) count = 1;
            else if (inScope == kAudioUnitScope_Global) count = 1;
            else if (inScope == kAudioUnitScope_Input) count = 0;
            *static_cast<UInt32*>(outData) = count;
            *ioDataSize = sizeof(UInt32);
            return noErr;
        }
        case kAudioUnitProperty_StreamFormat:
            if (inScope == kAudioUnitScope_Output && inElement == 0) {
                *static_cast<AudioStreamBasicDescription*>(outData) = au->streamFormat;
                *ioDataSize = sizeof(AudioStreamBasicDescription);
                return noErr;
            }
            return kAudioUnitErr_InvalidScope;
        case kAudioUnitProperty_SampleRate:
            *static_cast<Float64*>(outData) = au->streamFormat.mSampleRate;
            *ioDataSize = sizeof(Float64);
            return noErr;
        case kAudioUnitProperty_MaximumFramesPerSlice:
            *static_cast<UInt32*>(outData) = au->maxFramesPerSlice;
            *ioDataSize = sizeof(UInt32);
            return noErr;
        case kAudioUnitProperty_ParameterList: {
            if (inScope != kAudioUnitScope_Global) {
                *ioDataSize = 0;
                return noErr;
            }
            auto* list = static_cast<AudioUnitParameterID*>(outData);
            for (AudioUnitParameterID i = 0; i < kNumParams; ++i) list[i] = i;
            *ioDataSize = sizeof(AudioUnitParameterID) * kNumParams;
            return noErr;
        }
        case kAudioUnitProperty_ParameterInfo: {
            if (inScope != kAudioUnitScope_Global || inElement >= kNumParams) {
                return kAudioUnitErr_InvalidParameter;
            }
            const auto& spec = kParamSpecs[inElement];
            auto* info = static_cast<AudioUnitParameterInfo*>(outData);
            std::memset(info, 0, sizeof(AudioUnitParameterInfo));
            std::strncpy(info->name, spec.name, sizeof(info->name) - 1);
            info->cfNameString = CFStringCreateWithCString(kCFAllocatorDefault, spec.name, kCFStringEncodingUTF8);
            info->unit = spec.unit;
            info->minValue = spec.minVal;
            info->maxValue = spec.maxVal;
            info->defaultValue = spec.defVal;
            info->flags = kAudioUnitParameterFlag_IsWritable | kAudioUnitParameterFlag_IsReadable |
                          kAudioUnitParameterFlag_HasCFNameString | kAudioUnitParameterFlag_CFNameRelease;
            *ioDataSize = sizeof(AudioUnitParameterInfo);
            return noErr;
        }
        case kAudioUnitProperty_FactoryPresets: {
            CFMutableArrayRef arr = CFArrayCreateMutable(kCFAllocatorDefault, kNumPresets, nullptr);
            for (int i = 0; i < kNumPresets; ++i) {
                auto* p = new AUPreset();
                p->presetNumber = kFactoryPresets[i].number;
                p->presetName = CFStringCreateWithCString(kCFAllocatorDefault, kFactoryPresets[i].name, kCFStringEncodingUTF8);
                CFArrayAppendValue(arr, p);
            }
            *static_cast<CFArrayRef*>(outData) = arr;
            *ioDataSize = sizeof(CFArrayRef);
            return noErr;
        }
        case kAudioUnitProperty_PresentPreset: {
            auto* p = static_cast<AUPreset*>(outData);
            int idx = std::clamp(static_cast<int>(au->currentPreset), 0, kNumPresets - 1);
            p->presetNumber = kFactoryPresets[idx].number;
            p->presetName = CFStringCreateWithCString(kCFAllocatorDefault, kFactoryPresets[idx].name, kCFStringEncodingUTF8);
            *ioDataSize = sizeof(AUPreset);
            return noErr;
        }
        case kAudioUnitProperty_SupportedNumChannels: {
            auto* ch = static_cast<AUChannelInfo*>(outData);
            ch->inChannels = 0;
            ch->outChannels = 2;
            *ioDataSize = sizeof(AUChannelInfo);
            return noErr;
        }
        case kAudioUnitProperty_Latency:
            *static_cast<Float64*>(outData) = 0.0;
            *ioDataSize = sizeof(Float64);
            return noErr;
        case kAudioUnitProperty_TailTime:
            *static_cast<Float64*>(outData) = 3.0;
            *ioDataSize = sizeof(Float64);
            return noErr;
        case kAudioUnitProperty_ClassInfo: {
            CFMutableDictionaryRef dict = CFDictionaryCreateMutable(
                kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            SInt32 type = 'aumu', sub = 'FmFg', mfr = 'FmFg', ver = 65536;
            auto setInt = [&](CFStringRef key, SInt32 val) {
                CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &val);
                CFDictionarySetValue(dict, key, num);
                CFRelease(num);
            };
            setInt(CFSTR(kAUPresetTypeKey), type);
            setInt(CFSTR(kAUPresetSubtypeKey), sub);
            setInt(CFSTR(kAUPresetManufacturerKey), mfr);
            setInt(CFSTR(kAUPresetVersionKey), ver);
            CFDictionarySetValue(dict, CFSTR(kAUPresetNameKey), CFSTR("FormantForge State"));

            CFDataRef raw = CFDataCreate(kCFAllocatorDefault,
                                         reinterpret_cast<const UInt8*>(au->params),
                                         sizeof(au->params));
            CFDictionarySetValue(dict, CFSTR("params"), raw);
            CFRelease(raw);

            *static_cast<CFPropertyListRef*>(outData) = dict;
            *ioDataSize = sizeof(CFPropertyListRef);
            return noErr;
        }
        default:
            return kAudioUnitErr_InvalidProperty;
    }
}

static OSStatus AU_SetProperty(void* self,
                               AudioUnitPropertyID inID,
                               AudioUnitScope inScope,
                               AudioUnitElement inElement,
                               const void* inData,
                               UInt32 inDataSize) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    if (!inData) return kAudioUnitErr_InvalidParameter;

    switch (inID) {
        case kAudioUnitProperty_StreamFormat: {
            if (inScope != kAudioUnitScope_Output || inElement != 0 || inDataSize < sizeof(AudioStreamBasicDescription)) {
                return kAudioUnitErr_InvalidParameter;
            }
            const auto* fmt = static_cast<const AudioStreamBasicDescription*>(inData);
            if (fmt->mFormatID != kAudioFormatLinearPCM || fmt->mChannelsPerFrame != 2) {
                return kAudioUnitErr_FormatNotSupported;
            }
            au->streamFormat = *fmt;
            au->synth.prepare(au->streamFormat.mSampleRate);
            return noErr;
        }
        case kAudioUnitProperty_SampleRate:
            if (inDataSize >= sizeof(Float64)) {
                au->streamFormat.mSampleRate = *static_cast<const Float64*>(inData);
                au->synth.prepare(au->streamFormat.mSampleRate);
                return noErr;
            }
            return kAudioUnitErr_InvalidParameter;
        case kAudioUnitProperty_MaximumFramesPerSlice:
            if (inDataSize >= sizeof(UInt32)) {
                au->maxFramesPerSlice = *static_cast<const UInt32*>(inData);
                return noErr;
            }
            return kAudioUnitErr_InvalidParameter;
        case kAudioUnitProperty_PresentPreset:
            if (inDataSize >= sizeof(AUPreset)) {
                const auto* p = static_cast<const AUPreset*>(inData);
                au->applyPreset(p->presetNumber);
                return noErr;
            }
            return kAudioUnitErr_InvalidParameter;
        case kAudioUnitProperty_ClassInfo: {
            if (inDataSize < sizeof(CFPropertyListRef)) return kAudioUnitErr_InvalidParameter;
            CFPropertyListRef plist = *static_cast<const CFPropertyListRef*>(inData);
            if (plist && CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
                auto dict = static_cast<CFDictionaryRef>(plist);
                auto raw = static_cast<CFDataRef>(CFDictionaryGetValue(dict, CFSTR("params")));
                if (raw && CFGetTypeID(raw) == CFDataGetTypeID() &&
                    CFDataGetLength(raw) == static_cast<CFIndex>(sizeof(au->params))) {
                    float loaded[kNumParams];
                    std::memcpy(loaded, CFDataGetBytePtr(raw), sizeof(loaded));
                    for (AudioUnitParameterID i = 0; i < kNumParams; ++i) au->setParam(i, loaded[i]);
                }
            }
            return noErr;
        }
        default:
            return kAudioUnitErr_InvalidProperty;
    }
}

static OSStatus AU_GetParameter(void* self,
                                AudioUnitParameterID inID,
                                AudioUnitScope inScope,
                                AudioUnitElement,
                                AudioUnitParameterValue* outValue) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    if (inScope != kAudioUnitScope_Global || inID >= kNumParams || !outValue) {
        return kAudioUnitErr_InvalidParameter;
    }
    *outValue = au->params[inID];
    return noErr;
}

static OSStatus AU_SetParameter(void* self,
                                AudioUnitParameterID inID,
                                AudioUnitScope inScope,
                                AudioUnitElement,
                                AudioUnitParameterValue inValue,
                                UInt32) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    if (inScope != kAudioUnitScope_Global || inID >= kNumParams) {
        return kAudioUnitErr_InvalidParameter;
    }
    au->setParam(inID, inValue);
    return noErr;
}

static OSStatus AU_Render(void* self,
                          AudioUnitRenderActionFlags*,
                          const AudioTimeStamp*,
                          UInt32 inOutputBusNumber,
                          UInt32 inNumberFrames,
                          AudioBufferList* ioData) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    if (inOutputBusNumber != 0 || !ioData || ioData->mNumberBuffers < 2) {
        return kAudioUnitErr_InvalidParameter;
    }
    auto* outL = static_cast<float*>(ioData->mBuffers[0].mData);
    auto* outR = static_cast<float*>(ioData->mBuffers[1].mData);
    au->synth.process(outL, outR, static_cast<int>(inNumberFrames));
    ioData->mBuffers[0].mDataByteSize = inNumberFrames * sizeof(float);
    ioData->mBuffers[1].mDataByteSize = inNumberFrames * sizeof(float);
    return noErr;
}

static OSStatus AU_MIDIEvent(void* self,
                             UInt32 inStatus,
                             UInt32 inData1,
                             UInt32 inData2,
                             UInt32) {
    auto* au = static_cast<FormantForgeAUInstance*>(self);
    UInt32 msg = inStatus & 0xF0;
    if (msg == 0x90) {
        if (inData2 > 0) {
            au->synth.noteOn(static_cast<int>(inData1), static_cast<float>(inData2) / 127.0f);
        } else {
            au->synth.noteOff(static_cast<int>(inData1));
        }
    } else if (msg == 0x80) {
        au->synth.noteOff(static_cast<int>(inData1));
    } else if (msg == 0xB0) {
        if (inData1 == 64) {
            au->synth.setSustainPedal(inData2 >= 64);
        } else if (inData1 == 120 || inData1 == 123) {
            au->synth.allNotesOff();
        }
    } else if (msg == 0xE0) {
        int bend14 = static_cast<int>((inData2 << 7) | inData1) - 8192;
        float semitones = (static_cast<float>(bend14) / 8192.0f) * 2.0f;
        au->synth.setPitchBend(semitones);
    }
    return noErr;
}

static AudioComponentMethod AU_Lookup(SInt16 selector) {
    switch (selector) {
        case kAudioUnitInitializeSelect:      return reinterpret_cast<AudioComponentMethod>(AU_Initialize);
        case kAudioUnitUninitializeSelect:    return reinterpret_cast<AudioComponentMethod>(AU_Uninitialize);
        case kAudioUnitResetSelect:           return reinterpret_cast<AudioComponentMethod>(AU_Reset);
        case kAudioUnitGetPropertyInfoSelect: return reinterpret_cast<AudioComponentMethod>(AU_GetPropertyInfo);
        case kAudioUnitGetPropertySelect:     return reinterpret_cast<AudioComponentMethod>(AU_GetProperty);
        case kAudioUnitSetPropertySelect:     return reinterpret_cast<AudioComponentMethod>(AU_SetProperty);
        case kAudioUnitGetParameterSelect:    return reinterpret_cast<AudioComponentMethod>(AU_GetParameter);
        case kAudioUnitSetParameterSelect:    return reinterpret_cast<AudioComponentMethod>(AU_SetParameter);
        case kAudioUnitRenderSelect:          return reinterpret_cast<AudioComponentMethod>(AU_Render);
        case kMusicDeviceMIDIEventSelect:     return reinterpret_cast<AudioComponentMethod>(AU_MIDIEvent);
        default: return nullptr;
    }
}

} // namespace

extern "C" __attribute__((visibility("default")))
void* FormantForgeAUFactory(const AudioComponentDescription*) {
    auto* au = new FormantForgeAUInstance();
    au->plugInInterface.Open = AU_Open;
    au->plugInInterface.Close = AU_Close;
    au->plugInInterface.Lookup = AU_Lookup;
    au->plugInInterface.reserved = nullptr;
    return &au->plugInInterface;
}
