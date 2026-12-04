#include "PluginEditor.hpp"
#include "LicenseManager.hpp"

#include <algorithm>

#ifdef FORMANT_HAS_WEB_ZIP
#include "BinaryData.h"
#endif

namespace {

juce::String mimeTypeForPath(const juce::String& path) {
    if (path.endsWithIgnoreCase(".html")) return "text/html; charset=utf-8";
    if (path.endsWithIgnoreCase(".js") || path.endsWithIgnoreCase(".mjs")) return "text/javascript; charset=utf-8";
    if (path.endsWithIgnoreCase(".css")) return "text/css; charset=utf-8";
    if (path.endsWithIgnoreCase(".wasm")) return "application/wasm";
    if (path.endsWithIgnoreCase(".glb")) return "model/gltf-binary";
    if (path.endsWithIgnoreCase(".gltf")) return "model/gltf+json";
    if (path.endsWithIgnoreCase(".bin")) return "application/octet-stream";
    if (path.endsWithIgnoreCase(".svg")) return "image/svg+xml";
    if (path.endsWithIgnoreCase(".png")) return "image/png";
    if (path.endsWithIgnoreCase(".woff2")) return "font/woff2";
    if (path.endsWithIgnoreCase(".woff")) return "font/woff";
    if (path.endsWithIgnoreCase(".ttf")) return "font/ttf";
    if (path.endsWithIgnoreCase(".json")) return "application/json";
    return "text/plain; charset=utf-8";
}

juce::WebBrowserComponent::Options makeWebOptions(
    std::function<void(const juce::var&)> onMsg,
    juce::WebBrowserComponent::ResourceProvider provider) {
    auto opts = juce::WebBrowserComponent::Options{}
        .withNativeIntegrationEnabled(true)
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withEventListener("formantMsg", std::move(onMsg))
        .withResourceProvider(std::move(provider));

#if JUCE_WINDOWS
    const auto userDataDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Altview Audio")
        .getChildFile("FormantForge")
        .getChildFile("WebView2");
    userDataDir.createDirectory();

    opts = opts
        .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
        .withWinWebView2Options(
            juce::WebBrowserComponent::Options::WinWebView2{}
                .withUserDataFolder(userDataDir)
                .withStatusBarDisabled()
                .withBackgroundColour(juce::Colour(0xff070b11)));
#endif

    return opts;
}

} // namespace

FormantForgeEditor::FormantForgeEditor(FormantForgeProcessor& proc)
    : AudioProcessorEditor(&proc),
      processor_(proc),
      webView_(makeWebOptions(
          [this](const juce::var& msg) { handleFrontendMessage(msg); },
          [this](const juce::String& path) { return provideResource(path); })) {
    loadBundledWebAssets();

#if JUCE_IOS
    // iOS: the host (Standalone window or AUv3 view controller) owns the size.
    // Allow host-driven layout resizing while keeping desktop corner resizer off.
    setResizable(true, false);
    setSize(1024, 768);
#else
    setResizable(true, true);
    setResizeLimits(820, 540, 2560, 1600);
    setSize(1160, 720);
#endif

    addAndMakeVisible(webView_);
    webView_.goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
    startTimerHz(45);
}

FormantForgeEditor::~FormantForgeEditor() {
    stopTimer();
}

void FormantForgeEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff070b11));
}

void FormantForgeEditor::resized() {
    webView_.setBounds(getLocalBounds());
}

void FormantForgeEditor::loadBundledWebAssets() {
#ifdef FORMANT_HAS_WEB_ZIP
    juce::MemoryInputStream memStream(BinaryData::web_ui_dist_zip,
                                      BinaryData::web_ui_dist_zipSize,
                                      false);
    juce::ZipFile zip(memStream);
    for (int i = 0; i < zip.getNumEntries(); ++i) {
        const auto* entry = zip.getEntry(i);
        if (!entry || entry->filename.endsWithChar('/')) continue;

        std::unique_ptr<juce::InputStream> entryStream(zip.createStreamForEntry(i));
        if (!entryStream) continue;

        juce::MemoryBlock mb;
        entryStream->readIntoMemoryBlock(mb);

        juce::String norm = entry->filename;
        if (norm.startsWith("./")) norm = norm.substring(2);
        if (norm.startsWith("/")) norm = norm.substring(1);

        juce::WebBrowserComponent::Resource res;
        res.mimeType = mimeTypeForPath(norm);
        const auto* ptr = reinterpret_cast<const std::byte*>(mb.getData());
        res.data.assign(ptr, ptr + mb.getSize());
        webAssets_[norm] = std::move(res);
    }
#endif
}

std::optional<juce::WebBrowserComponent::Resource> FormantForgeEditor::provideResource(const juce::String& path) {
    juce::String key = path;
    if (key.startsWith("/")) key = key.substring(1);
    if (key.isEmpty()) key = "index.html";

    auto it = webAssets_.find(key);
    if (it != webAssets_.end()) return it->second;

    if (key == "index.html") {
        juce::String fallback = "<!doctype html><html><body style='background:#070b11;color:#e7effa;font-family:sans-serif;padding:24px'>FormantForge Web UI bundle not found.</body></html>";
        juce::WebBrowserComponent::Resource r;
        r.mimeType = "text/html; charset=utf-8";
        const auto* p = reinterpret_cast<const std::byte*>(fallback.toRawUTF8());
        r.data.assign(p, p + fallback.getNumBytesAsUTF8());
        return r;
    }
    return std::nullopt;
}

void FormantForgeEditor::handleFrontendMessage(const juce::var& msg) {
    if (!msg.isObject()) return;
    const juce::String type = msg["type"].toString();
    const juce::var payload = msg["payload"];

    if (type == "init-request") {
        auto* respPayload = new juce::DynamicObject();
        respPayload->setProperty("presets", processor_.getFactoryPresetsVar());
#if JUCE_IOS
        respPayload->setProperty("hostPlatform", "ios");
#else
        respPayload->setProperty("hostPlatform", "desktop");
#endif
        respPayload->setProperty("wrapperType",
            juce::AudioProcessor::getWrapperTypeDescription(processor_.wrapperType));
#ifdef FORMANT_IS_FX
        respPayload->setProperty("pluginMode", "fx");
#else
        respPayload->setProperty("pluginMode", "instrument");
#endif
        respPayload->setProperty("license", ff::plugin::LicenseManager::getStatus().toVar());
        respPayload->setProperty("currentParams", processor_.getAllParamsVar());
        const juce::var curSpec = processor_.getLatestSpecVar();
        if (curSpec.isObject()) respPayload->setProperty("currentSpec", curSpec);
        const juce::String cmpJson = processor_.getCompareSlotsJson();
        if (cmpJson.isNotEmpty()) respPayload->setProperty("compareSlotsJson", cmpJson);

        auto* env = new juce::DynamicObject();
        env->setProperty("type", "init-response");
        env->setProperty("payload", juce::var(respPayload));
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(env));

        // Force-push latest solved mesh if already ready
        lastSentRevision_ = 0;
        juce::var solved;
        if (processor_.copyLatestSolvedPayloadIfNewer(lastSentRevision_, solved)) {
            auto* solvedMsg = new juce::DynamicObject();
            solvedMsg->setProperty("type", "solved-mesh");
            solvedMsg->setProperty("payload", solved);
            webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(solvedMsg));
        }
    } else if (type == "solve-spec") {
        const uint64_t reqId = payload.hasProperty("reqId")
            ? static_cast<uint64_t>(std::max(0.0, static_cast<double>(payload["reqId"])))
            : 0ULL;
        auto spec = FormantForgeProcessor::parseSpecVar(payload["spec"], ff::getFactoryPresetByIndex(0).spec);
        processor_.requestSpecSolve(spec, reqId);
    } else if (type == "solve-custom-mesh") {
        const uint64_t reqId = payload.hasProperty("reqId")
            ? static_cast<uint64_t>(std::max(0.0, static_cast<double>(payload["reqId"])))
            : 0ULL;
        const juce::String b64 = payload["bytesBase64"].toString();
        const juce::String fname = payload["filename"].toString();
        juce::MemoryBlock decoded;
        juce::MemoryOutputStream mos(decoded, false);
        if (juce::Base64::convertFromBase64(mos, b64) && decoded.getSize() > 0) {
            const auto* ptr = static_cast<const uint8_t*>(decoded.getData());
            std::vector<uint8_t> bytes(ptr, ptr + decoded.getSize());
            auto spec = FormantForgeProcessor::parseSpecVar(payload["spec"], ff::getFactoryPresetByIndex(0).spec);
            processor_.requestCustomMeshSolve(std::move(bytes), fname, spec, reqId);
        } else {
            auto* errPl = new juce::DynamicObject();
            errPl->setProperty("reqId", static_cast<double>(reqId));
            errPl->setProperty("error", juce::String("Invalid custom mesh Base64 payload."));
            auto* errMsg = new juce::DynamicObject();
            errMsg->setProperty("type", "solved-mesh");
            errMsg->setProperty("payload", juce::var(errPl));
            webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(errMsg));
        }
    } else if (type == "set-param") {
        processor_.setParamFromUi(static_cast<int>(payload["id"]), static_cast<float>(payload["value"]));
    } else if (type == "param-gesture-begin") {
        processor_.beginParamGesture(static_cast<int>(payload["id"]));
    } else if (type == "param-gesture-end") {
        processor_.endParamGesture(static_cast<int>(payload["id"]));
    } else if (type == "set-compare-slots") {
        processor_.setCompareSlotsJson(payload["json"].toString());
    } else if (type == "note-on") {
        processor_.getAudioEngine().noteOn(static_cast<int>(payload["note"]),
                                           static_cast<float>(payload["velocity"]),
                                           payload.hasProperty("vertexId") ? static_cast<int>(payload["vertexId"]) : -1);
    } else if (type == "note-off") {
        processor_.getAudioEngine().noteOff(static_cast<int>(payload["note"]));
    } else if (type == "strike-vertex") {
        processor_.getAudioEngine().strikeVertex(static_cast<int>(payload["vertexId"]),
                                                 static_cast<float>(payload["velocity"]),
                                                 payload.hasProperty("midiNote") ? static_cast<int>(payload["midiNote"]) : -1);
    } else if (type == "sustain") {
        processor_.getAudioEngine().setSustainPedal(static_cast<bool>(payload["down"]));
    } else if (type == "all-notes-off") {
        processor_.getAudioEngine().allNotesOff();
    } else if (type == "capture-sweet-spot") {
        const int root = payload.hasProperty("rootNote") ? static_cast<int>(payload["rootNote"]) : 60;
        const float vel = payload.hasProperty("velocity") ? static_cast<float>(payload["velocity"]) : 0.92f;
        processor_.requestCaptureSweetSpot(root, vel);
    } else if (type == "export-sampler-wav") {
        const juce::MemoryBlock wav = processor_.buildCapturedWavBlock();
        bool sbValid = false;
        int sbFrames = 0;
        double sbSampleRate = 48000.0;
        processor_.getCapturedMeta(sbValid, sbFrames, sbSampleRate);
        auto* pl = new juce::DynamicObject();
        pl->setProperty("ok", wav.getSize() > 44 && sbValid);
        pl->setProperty("frames", sbValid ? sbFrames : 0);
        pl->setProperty("sampleRate", sbSampleRate);
        if (wav.getSize() > 44) {
            pl->setProperty("wavBase64", juce::Base64::toBase64(wav.getData(), wav.getSize()));
        }
        auto* wavMsg = new juce::DynamicObject();
        wavMsg->setProperty("type", "sampler-wav");
        wavMsg->setProperty("payload", juce::var(pl));
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(wavMsg));
    } else if (type == "resize-window") {
#if !JUCE_IOS // window size is fixed by iOS
        const int w = std::clamp(static_cast<int>(payload["width"]), 820, 2560);
        const int h = std::clamp(static_cast<int>(payload["height"]), 540, 1600);
        setSize(w, h);
#endif
    } else if (type == "license-activate") {
        const juce::String key = payload["key"].toString();
        juce::Component::SafePointer<FormantForgeEditor> safeThis(this);
        ff::plugin::LicenseManager::activateAsync(key, [safeThis](ff::plugin::LicenseStatus st) {
            if (safeThis == nullptr) return;
            safeThis->processor_.refreshLicenseStatus(st.licensed);
            auto* msgOut = new juce::DynamicObject();
            msgOut->setProperty("type", "license-result");
            msgOut->setProperty("payload", st.toVar());
            safeThis->webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(msgOut));
        });
    } else if (type == "license-deactivate") {
        juce::Component::SafePointer<FormantForgeEditor> safeThis(this);
        ff::plugin::LicenseManager::deactivateAsync([safeThis](ff::plugin::LicenseStatus st) {
            if (safeThis == nullptr) return;
            safeThis->processor_.refreshLicenseStatus(st.licensed);
            auto* msgOut = new juce::DynamicObject();
            msgOut->setProperty("type", "license-result");
            msgOut->setProperty("payload", st.toVar());
            safeThis->webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(msgOut));
        });
    } else if (type == "open-external-url") {
#if !JUCE_IOS
        const juce::String targetUrl = payload["url"].toString().trim();
        if (targetUrl.startsWithIgnoreCase("https://")) {
            juce::URL(targetUrl).launchInDefaultBrowser();
        }
#endif
    }
}

void FormantForgeEditor::timerCallback() {
    const bool showing = isShowing();
    if (showing && !wasShowing_) {
        lastSentRevision_ = 0;
        lastTelemetrySilent_ = false;
    }
    wasShowing_ = showing;
    if (!showing) return;

    const juce::var dirtyParams = processor_.consumeDirtyParamsVar();
    if (dirtyParams.isObject()) {
        auto* syncMsg = new juce::DynamicObject();
        syncMsg->setProperty("type", "sync-params");
        syncMsg->setProperty("payload", dirtyParams);
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(syncMsg));
    }

    juce::var hostSpec;
    if (processor_.copyLatestHostSpecIfNewer(lastSentHostSpecRevision_, hostSpec)) {
        auto* specMsg = new juce::DynamicObject();
        specMsg->setProperty("type", "sync-spec");
        specMsg->setProperty("payload", hostSpec);
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(specMsg));
    }

    juce::var solved;
    if (processor_.copyLatestSolvedPayloadIfNewer(lastSentRevision_, solved)) {
        auto* solvedMsg = new juce::DynamicObject();
        solvedMsg->setProperty("type", "solved-mesh");
        solvedMsg->setProperty("payload", solved);
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(solvedMsg));
    }

    juce::var captured;
    if (processor_.copyLatestCaptureResultIfNewer(lastSentCaptureRevision_, captured)) {
        auto* capMsg = new juce::DynamicObject();
        capMsg->setProperty("type", "capture-result");
        capMsg->setProperty("payload", captured);
        webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(capMsg));
    }

    ff::dsp::VisualTelemetry vt;
    processor_.getAudioEngine().readVisualTelemetry(vt);

    const bool isSilent = (vt.peakLevel < 1e-6f && vt.activeModeCount == 0 && vt.strikeFlash <= 1e-5f);
    if (isSilent && lastTelemetrySilent_) {
        return;
    }
    lastTelemetrySilent_ = isSilent;

    juce::Array<juce::var> energyArr;
    energyArr.ensureStorageAllocated(ff::dsp::kVisualModeCount);
    for (int i = 0; i < ff::dsp::kVisualModeCount; ++i) {
        energyArr.add(vt.modeEnergy[static_cast<size_t>(i)]);
    }

    juce::Array<juce::var> waveArr;
    waveArr.ensureStorageAllocated(ff::dsp::kVisualWaveSamples);
    for (int i = 0; i < ff::dsp::kVisualWaveSamples; ++i) {
        waveArr.add(vt.waveform[static_cast<size_t>(i)]);
    }

    auto* payload = new juce::DynamicObject();
    payload->setProperty("modeEnergy", juce::var(energyArr));
    payload->setProperty("waveform", juce::var(waveArr));
    payload->setProperty("activeModeCount", vt.activeModeCount);
    payload->setProperty("lastStrikeVertex", vt.lastStrikeVertex);
    payload->setProperty("strikeFlash", vt.strikeFlash);
    payload->setProperty("peakLevel", vt.peakLevel);

    auto* telMsg = new juce::DynamicObject();
    telMsg->setProperty("type", "telemetry");
    telMsg->setProperty("payload", juce::var(payload));
    webView_.emitEventIfBrowserIsVisible("formantHostEvent", juce::var(telMsg));
}
