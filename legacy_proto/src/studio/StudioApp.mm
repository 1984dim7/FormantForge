#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AudioUnit.h>

#include "../core/FemSolver.hpp"
#include "../core/Material.hpp"
#include "../core/Mesh3D.hpp"
#include "../core/RealTimeSynth.hpp"
#include "../core/WavWriter.hpp"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace ff;

namespace {

static OSStatus AudioRenderCallback(void* inRefCon,
                                    AudioUnitRenderActionFlags*,
                                    const AudioTimeStamp*,
                                    UInt32,
                                    UInt32 inNumberFrames,
                                    AudioBufferList* ioData) {
    auto* synth = static_cast<RealTimeSynth*>(inRefCon);
    if (!synth || !ioData || ioData->mNumberBuffers < 2) return noErr;
    auto* outL = static_cast<float*>(ioData->mBuffers[0].mData);
    auto* outR = static_cast<float*>(ioData->mBuffers[1].mData);
    synth->process(outL, outR, static_cast<int>(inNumberFrames));
    return noErr;
}

static std::string serializeModelToJson(const ModalModel& model) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4);
    oss << "{";
    oss << "\"solveMs\":" << model.solveTimeMs << ",";
    oss << "\"freeDof\":" << model.freeDof << ",";
    oss << "\"numTets\":" << model.mesh.tets.size() << ",";
    oss << "\"fundamentalHz\":" << model.fundamentalHz << ",";

    // Normalize coordinates for clean 3D viewport rendering
    Vec3 center = (model.mesh.bboxMin + model.mesh.bboxMax) * 0.5;
    Vec3 ext = model.mesh.bboxMax - model.mesh.bboxMin;
    double maxDim = std::max({ext.x, ext.y, ext.z, 1e-6});
    double invScale = 2.0 / maxDim;

    // Vertices: flat array [x0, y0, z0, ...]
    oss << "\"verts\":[";
    for (size_t i = 0; i < model.mesh.vertices.size(); ++i) {
        if (i) oss << ",";
        Vec3 v = (model.mesh.vertices[i] - center) * invScale;
        oss << v.x << "," << v.y << "," << v.z;
    }
    oss << "],";

    // Surface triangles: flat index array [a0, b0, c0, ...]
    oss << "\"tris\":[";
    for (size_t i = 0; i < model.mesh.surfaceTris.size(); ++i) {
        if (i) oss << ",";
        const auto& t = model.mesh.surfaceTris[i];
        oss << t.v[0] << "," << t.v[1] << "," << t.v[2];
    }
    oss << "],";

    // Modes summary (up to 64 for spectrum display)
    size_t nSpec = std::min<size_t>(model.modes.size(), 64);
    oss << "\"modes\":[";
    for (size_t i = 0; i < nSpec; ++i) {
        if (i) oss << ",";
        const auto& m = model.modes[i];
        oss << "{\"f\":" << m.frequencyHz
            << ",\"d\":" << m.dampingRate
            << ",\"r\":" << (0.5 * (m.radiationL + m.radiationR)) << "}";
    }
    oss << "],";

    // Low-order mode shapes (first 8 modes) for real-time 3D mesh vibration visualization
    size_t nVis = std::min<size_t>(model.modes.size(), 8);
    oss << "\"modeShapes\":[";
    for (size_t mIdx = 0; mIdx < nVis; ++mIdx) {
        if (mIdx) oss << ",";
        const auto& shape = model.modes[mIdx].shape;
        double maxMag = 1e-6;
        for (const auto& s : shape) {
            double mag = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
            if (mag > maxMag) maxMag = mag;
        }
        double sNorm = 1.0 / maxMag;
        oss << "[";
        for (size_t v = 0; v < shape.size(); ++v) {
            if (v) oss << ",";
            oss << (shape[v].x * sNorm) << ","
                << (shape[v].y * sNorm) << ","
                << (shape[v].z * sNorm);
        }
        oss << "]";
    }
    oss << "]}";
    return oss.str();
}

} // namespace

@interface StudioAppDelegate : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKNavigationDelegate> {
    NSWindow* _window;
    WKWebView* _webView;
    AudioUnit _outputUnit;
    NSTimer* _visTimer;

    RealTimeSynth _synth;
    ShapeParams _shapeParams;
    Material _material;
    SynthParams _synthParams;

    std::thread _femThread;
    std::mutex _femMutex;
    std::condition_variable _femCv;
    bool _femDirty;
    bool _femQuit;
    ShapeParams _reqShape;
    Material _reqMat;
}
@end

@implementation StudioAppDelegate

- (instancetype)init {
    self = [super init];
    if (self) {
        _outputUnit = nullptr;
        _femDirty = false;
        _femQuit = false;

        // Initial default: Bronze Cathedral Bell
        _shapeParams.type = ShapeType::Bell;
        _shapeParams.boundary = BoundaryCondition::Cantilever;
        _shapeParams.length = 0.24;
        _shapeParams.width = 0.22;
        _shapeParams.thickness = 0.014;
        _shapeParams.archDepth = 0.42;
        _shapeParams.resolution = 1;

        _material = Material::fromPreset(MaterialPreset::Bronze);

        _synthParams.excitation = ExcitationType::Hammer;
        _synthParams.pitchTracked = true;
        _synthParams.hammerHardness = 0.68f;
        _synthParams.dampingScale = 0.80f;
        _synthParams.brightness = 0.55f;
        _synthParams.stringMix = 0.0f;
        _synthParams.stringInharmonicity = 0.28f;
        _synthParams.unisonDetune = 0.22f;
        _synthParams.nonlinearity = 0.20f;
        _synthParams.masterGain = 0.82f;
        _synth.setParams(_synthParams);
    }
    return self;
}

- (void)startAudioEngine {
    AudioComponentDescription desc{};
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = kAudioUnitSubType_DefaultOutput;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;

    AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
    if (!comp) return;
    if (AudioComponentInstanceNew(comp, &_outputUnit) != noErr) return;

    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate = 48000.0;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = static_cast<UInt32>(kAudioFormatFlagsNativeFloatPacked) |
                       static_cast<UInt32>(kAudioFormatFlagIsNonInterleaved);
    fmt.mBytesPerPacket = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = sizeof(float);
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel = 32;

    AudioUnitSetProperty(_outputUnit, kAudioUnitProperty_StreamFormat,
                         kAudioUnitScope_Input, 0, &fmt, sizeof(fmt));

    AURenderCallbackStruct cb{};
    cb.inputProc = AudioRenderCallback;
    cb.inputProcRefCon = &_synth;
    AudioUnitSetProperty(_outputUnit, kAudioUnitProperty_SetRenderCallback,
                         kAudioUnitScope_Input, 0, &cb, sizeof(cb));

    _synth.prepare(48000.0);
    AudioUnitInitialize(_outputUnit);
    AudioOutputUnitStart(_outputUnit);
}

- (void)startFemWorker {
    _femThread = std::thread([self]() {
        while (true) {
            ShapeParams sp;
            Material mat;
            {
                std::unique_lock<std::mutex> lock(self->_femMutex);
                self->_femCv.wait(lock, [self]() { return self->_femQuit || self->_femDirty; });
                if (self->_femQuit) break;
                sp = self->_reqShape;
                mat = self->_reqMat;
                self->_femDirty = false;
            }

            TetMesh mesh = MeshGenerator::generate(sp);
            FemSolveOptions opt;
            opt.maxModes = 128;
            auto model = FemSolver::solve(mesh, mat, sp, opt);
            if (model && !model->modes.empty()) {
                self->_synth.setModalModel(model);
                std::string json = serializeModelToJson(*model);
                NSString* nsJson = [NSString stringWithUTF8String:json.c_str()];
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (self->_webView && nsJson) {
                        NSString* js = [NSString stringWithFormat:@"window.onModelReady(%@);", nsJson];
                        [self->_webView evaluateJavaScript:js completionHandler:nil];
                    }
                });
            }
        }
    });
}

- (void)triggerFemSolve {
    {
        std::lock_guard<std::mutex> lock(_femMutex);
        _reqShape = _shapeParams;
        _reqMat = _material;
        _femDirty = true;
    }
    _femCv.notify_one();
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    (void)notification;

    NSRect frame = NSMakeRect(0, 0, 1340, 860);
    _window = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                             NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                    backing:NSBackingStoreBuffered
                      defer:NO];
    [_window setTitle:@"FormantForge Studio — 3D Physics Acoustic Synthesizer"];
    [_window setBackgroundColor:[NSColor colorWithRed:0.05 green:0.06 blue:0.09 alpha:1.0]];
    [_window center];

    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    [cfg.userContentController addScriptMessageHandler:self name:@"ff"];

    _webView = [[WKWebView alloc] initWithFrame:[_window.contentView bounds] configuration:cfg];
    _webView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _webView.navigationDelegate = self;
    [_window.contentView addSubview:_webView];

    NSString* htmlPath = [[NSBundle mainBundle] pathForResource:@"ui" ofType:@"html"];
    if (htmlPath) {
        NSURL* fileUrl = [NSURL fileURLWithPath:htmlPath];
        [_webView loadFileURL:fileUrl allowingReadAccessToURL:[fileUrl URLByDeletingLastPathComponent]];
    }

    [self startAudioEngine];
    [self startFemWorker];

    // 30fps modal vibration telemetry to 3D viewport
    _visTimer = [NSTimer scheduledTimerWithTimeInterval:(1.0 / 30.0)
                                                 target:self
                                               selector:@selector(pushVisualState)
                                               userInfo:nil
                                                repeats:YES];

    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    (void)webView; (void)navigation;
    [self triggerFemSolve];
}

- (void)pushVisualState {
    if (!_webView) return;
    std::vector<float> amps;
    int strikeVid = 0;
    float flash = 0.0f;
    _synth.getVisualModalState(amps, strikeVid, flash);

    if (amps.empty() && flash < 0.01f) return;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4);
    oss << "window.onVisualFrame([";
    size_t n = std::min<size_t>(amps.size(), 8);
    for (size_t i = 0; i < n; ++i) {
        if (i) oss << ",";
        oss << amps[i];
    }
    oss << "]," << strikeVid << "," << flash << ");";
    NSString* js = [NSString stringWithUTF8String:oss.str().c_str()];
    [_webView evaluateJavaScript:js completionHandler:nil];
}

- (void)userContentController:(WKUserContentController*)userContentController
      didReceiveScriptMessage:(WKScriptMessage*)message {
    (void)userContentController;
    if (![message.body isKindOfClass:[NSDictionary class]]) return;
    NSDictionary* dict = (NSDictionary*)message.body;
    NSString* cmd = dict[@"cmd"];
    if (!cmd) return;

    if ([cmd isEqualToString:@"strikeVertex"]) {
        int vid = [dict[@"vertex"] intValue];
        float vel = [dict[@"velocity"] floatValue];
        int midi = dict[@"midi"] ? [dict[@"midi"] intValue] : -1;
        _synth.strikeVertex(vid, vel > 0.01f ? vel : 0.85f, midi);
    } else if ([cmd isEqualToString:@"noteOn"]) {
        int midi = [dict[@"midi"] intValue];
        float vel = dict[@"velocity"] ? [dict[@"velocity"] floatValue] : 0.82f;
        _synth.noteOn(midi, vel);
    } else if ([cmd isEqualToString:@"noteOff"]) {
        int midi = [dict[@"midi"] intValue];
        _synth.noteOff(midi);
    } else if ([cmd isEqualToString:@"setSynth"]) {
        if (dict[@"excitation"]) _synthParams.excitation = static_cast<ExcitationType>([dict[@"excitation"] intValue]);
        if (dict[@"pitchTracked"]) _synthParams.pitchTracked = [dict[@"pitchTracked"] boolValue];
        if (dict[@"hardness"]) _synthParams.hammerHardness = [dict[@"hardness"] floatValue];
        if (dict[@"damping"]) _synthParams.dampingScale = [dict[@"damping"] floatValue];
        if (dict[@"brightness"]) _synthParams.brightness = [dict[@"brightness"] floatValue];
        if (dict[@"stringMix"]) _synthParams.stringMix = [dict[@"stringMix"] floatValue];
        if (dict[@"inharmonicity"]) _synthParams.stringInharmonicity = [dict[@"inharmonicity"] floatValue];
        if (dict[@"unison"]) _synthParams.unisonDetune = [dict[@"unison"] floatValue];
        if (dict[@"nonlinearity"]) _synthParams.nonlinearity = [dict[@"nonlinearity"] floatValue];
        if (dict[@"gain"]) _synthParams.masterGain = [dict[@"gain"] floatValue];
        _synth.setParams(_synthParams);
    } else if ([cmd isEqualToString:@"setGeometry"]) {
        if (dict[@"shape"]) _shapeParams.type = static_cast<ShapeType>([dict[@"shape"] intValue]);
        if (dict[@"boundary"]) _shapeParams.boundary = static_cast<BoundaryCondition>([dict[@"boundary"] intValue]);
        if (dict[@"length"]) _shapeParams.length = [dict[@"length"] doubleValue];
        if (dict[@"width"]) _shapeParams.width = [dict[@"width"] doubleValue];
        if (dict[@"thickness"]) _shapeParams.thickness = [dict[@"thickness"] doubleValue];
        if (dict[@"arch"]) _shapeParams.archDepth = [dict[@"arch"] doubleValue];
        if (dict[@"resolution"]) _shapeParams.resolution = [dict[@"resolution"] intValue];
        if (dict[@"material"]) {
            int mIdx = [dict[@"material"] intValue];
            _material = Material::fromPreset(static_cast<MaterialPreset>(mIdx));
        }
        [self triggerFemSolve];
    } else if ([cmd isEqualToString:@"openObj"]) {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        panel.title = @"Select 3D Mesh (.obj or .stl)";
        [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse result) {
            if (result == NSModalResponseOK && panel.URL) {
                self->_shapeParams.type = ShapeType::CustomMesh;
                self->_shapeParams.customMeshPath = [panel.URL.path UTF8String];
                [self triggerFemSolve];
            }
        }];
    } else if ([cmd isEqualToString:@"exportWav"]) {
        NSSavePanel* panel = [NSSavePanel savePanel];
        panel.nameFieldStringValue = @"formantforge_render.wav";
        panel.title = @"Export 3D Physical Render (Stereo 48kHz WAV)";
        [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse result) {
            if (result == NSModalResponseOK && panel.URL) {
                auto model = self->_synth.getModalModel();
                if (!model) return;
                std::string path = [panel.URL.path UTF8String];
                RealTimeSynth offline;
                offline.prepare(48000.0);
                offline.setModalModel(model);
                offline.setParams(self->_synthParams);
                int total = 48000 * 4;
                std::vector<float> L(total), R(total);
                int chord[4] = {60, 64, 67, 72};
                for (int pos = 0; pos < total; pos += 128) {
                    int n = std::min(128, total - pos);
                    for (int k = 0; k < 4; ++k) {
                        if (pos == k * 14400) offline.noteOn(chord[k], 0.85f);
                        if (pos == k * 14400 + 48000) offline.noteOff(chord[k]);
                    }
                    offline.process(L.data() + pos, R.data() + pos, n);
                }
                WavWriter::writeStereo16(path, L, R, 48000);
            }
        }];
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
    (void)sender;
    return YES;
}

- (void)applicationWillTerminate:(NSNotification*)notification {
    (void)notification;
    [_visTimer invalidate];
    if (_outputUnit) {
        AudioOutputUnitStop(_outputUnit);
        AudioUnitUninitialize(_outputUnit);
        AudioComponentInstanceDispose(_outputUnit);
        _outputUnit = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(_femMutex);
        _femQuit = true;
    }
    _femCv.notify_all();
    if (_femThread.joinable()) _femThread.join();
}

@end

int main(int argc, const char* argv[]) {
    (void)argc; (void)argv;
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        StudioAppDelegate* delegate = [[StudioAppDelegate alloc] init];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}
