Windows (x64) 向けの JUCE 8 VST3 (Instrument + FX) / Standalone ビルド、WebView2 静的リンク、Windows CNG によるオフラインライセンス署名検証、Inno Setup インストーラー、および GitHub Actions 配布パイプラインを完成させるための各ファイルの完全な修正コードです。

既存の macOS / iOS ビルドには一切影響を与えません。

---

### 1. `packages/plugin-juce/CMakeLists.txt`

主な変更点:
- プラットフォーム別に `FORMANT_PLUGIN_FORMATS` / `FORMANT_FX_FORMATS` を分岐（Windows では `AU` を除外）。
- `"-framework Security"` を `if(APPLE)` に限定。
- `if(WIN32)` ブロックを追加し、`Microsoft.Web.WebView2` NuGet パッケージを `FetchContent` で取得（オフライン環境向けに `-DFORMANT_WEBVIEW2_DIR=...` / `.deps_cache/webview2-src` もサポート）、`WebView2.h` と `WebView2LoaderStatic.lib` を提供する `FormantWebView2` ターゲットを作成。
- `FormantForgePlugin` と `FormantForgeFX` の両方に、Windows で `JUCE_USE_WIN_WEBVIEW2=1` / `JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1` と `bcrypt` (`bcrypt.lib`)・`FormantWebView2` をリンク。

```cmake
cmake_minimum_required(VERSION 3.24)

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FORMANT_PLUGIN_FORMATS AUv3 Standalone)
elseif(APPLE)
    set(FORMANT_PLUGIN_FORMATS VST3 AU Standalone)
else()
    set(FORMANT_PLUGIN_FORMATS VST3 Standalone)
endif()

if(APPLE)
    set(FORMANT_FX_FORMATS VST3 AU)
else()
    set(FORMANT_FX_FORMATS VST3)
endif()

# Windows: WebView2 SDK (headers + WebView2LoaderStatic.lib) for static linking
if(WIN32)
    set(FORMANT_WEBVIEW2_DIR "" CACHE PATH "Optional local path to extracted Microsoft.Web.WebView2 NuGet package")
    if(FORMANT_WEBVIEW2_DIR STREQUAL "" AND EXISTS "${CMAKE_SOURCE_DIR}/.deps_cache/webview2-src/build/native/include/WebView2.h")
        set(FORMANT_WEBVIEW2_DIR "${CMAKE_SOURCE_DIR}/.deps_cache/webview2-src")
    endif()

    if(FORMANT_WEBVIEW2_DIR STREQUAL "")
        FetchContent_Declare(
            webview2
            URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2792.45
            DOWNLOAD_NAME Microsoft.Web.WebView2.1.0.2792.45.zip
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            SOURCE_SUBDIR "nonexistent_skip_cmakelists"
        )
        FetchContent_MakeAvailable(webview2)
        set(_ff_webview2_root "${webview2_SOURCE_DIR}")
    else()
        set(_ff_webview2_root "${FORMANT_WEBVIEW2_DIR}")
    endif()

    if(CMAKE_VS_PLATFORM_NAME MATCHES "ARM64" OR CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|arm64")
        set(_ff_webview2_arch "arm64")
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(_ff_webview2_arch "x86")
    else()
        set(_ff_webview2_arch "x64")
    endif()

    add_library(FormantWebView2 INTERFACE)
    target_include_directories(FormantWebView2 SYSTEM INTERFACE
        "${_ff_webview2_root}/build/native/include"
    )
    target_link_libraries(FormantWebView2 INTERFACE
        "${_ff_webview2_root}/build/native/${_ff_webview2_arch}/WebView2LoaderStatic.lib"
    )
endif()

# iOS code signing: leave empty for unsigned Simulator / CI builds.
# For device / TestFlight builds pass -DFORMANT_IOS_DEVELOPMENT_TEAM=<10-char Team ID>.
set(FORMANT_IOS_DEVELOPMENT_TEAM "" CACHE STRING "Apple Developer Team ID for signed iOS builds")

option(FORMANT_REQUIRE_LICENSE "Require a signed license key on desktop" OFF)
# Public half of the key site-worker signs license keys with (P-256, raw, base64).
# The private half lives outside the repo: ~/Library/Application Support/FormantForge-release/
set(FORMANT_LICENSE_PUBKEY "BLfEkD+nCIVageMGnawNDoLxeyO1AtxYjuVJ4d1/+pS5WDM5KxlF4NgMYbmi0B+GBW2pzdfRIPQqQVL13BvqNCM=" CACHE STRING "License verification public key")
set(FORMANT_CHECKOUT_URL "https://formantforge.ormant-orge.workers.dev/#pricing" CACHE STRING "Where the Buy button goes")
set(_ff_require_license_num 0)
if(FORMANT_REQUIRE_LICENSE)
    set(_ff_require_license_num 1)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FORMANT_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon-iOS.png")
else()
    set(FORMANT_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon-macOS.png")
endif()

juce_add_plugin(FormantForgePlugin
    COMPANY_NAME "Altview Audio"
    PLUGIN_MANUFACTURER_CODE Alvw
    PLUGIN_CODE FmFg
    ICON_BIG "${FORMANT_APP_ICON}"
    ICON_SMALL "${FORMANT_APP_ICON}"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS ${FORMANT_PLUGIN_FORMATS}
    PRODUCT_NAME "FormantForge"
    BUNDLE_ID "com.altviewaudio.formantforge"
    NEEDS_WEB_BROWSER TRUE
    MICROPHONE_PERMISSION_ENABLED FALSE
    IPHONEOS_DEPLOYMENT_TARGET "15.0"
    TARGETED_DEVICE_FAMILY "1,2"
    BACKGROUND_AUDIO_ENABLED TRUE
    REQUIRES_FULL_SCREEN FALSE
    DEVELOPMENT_TEAM_ID "${FORMANT_IOS_DEVELOPMENT_TEAM}"
)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_ff_ios_targets FormantForgePlugin FormantForgePlugin_Standalone FormantForgePlugin_AUv3)
    foreach(_t IN LISTS _ff_ios_targets)
        set_target_properties(${_t} PROPERTIES XCODE_ATTRIBUTE_ENABLE_BITCODE "NO")
        if(FORMANT_IOS_DEVELOPMENT_TEAM STREQUAL "")
            set_target_properties(${_t} PROPERTIES XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
        endif()
    endforeach()
endif()

# Bundle built packages/web-ui/dist files into C++ BinaryData or embedded zip
# For zero-dependency plugin shipping, embed index.html + assets via a generated resource zip or BinaryData.
set(WEB_DIST_DIR "${CMAKE_SOURCE_DIR}/packages/web-ui/dist")
file(GLOB_RECURSE WEB_DIST_FILES CONFIGURE_DEPENDS "${WEB_DIST_DIR}/*")

# Exclude large WASM files from native JUCE plugin BinaryData (native plugin uses native C++ core!)
list(FILTER WEB_DIST_FILES EXCLUDE REGEX ".*/wasm/.*")
list(FILTER WEB_DIST_FILES EXCLUDE REGEX ".*/worklets/.*")

if(WEB_DIST_FILES)
    set(WEB_ASSETS_ZIP "${CMAKE_CURRENT_BINARY_DIR}/web_ui_dist.zip")
    add_custom_command(
        OUTPUT "${WEB_ASSETS_ZIP}"
        COMMAND ${CMAKE_COMMAND} -E tar "cf" "${WEB_ASSETS_ZIP}" --format=zip .
        WORKING_DIRECTORY "${WEB_DIST_DIR}"
        DEPENDS ${WEB_DIST_FILES}
        COMMENT "Packaging web-ui dist bundle for JUCE WebBrowserComponent"
    )
    add_custom_target(FormantWebAssets DEPENDS "${WEB_ASSETS_ZIP}")
    juce_add_binary_data(FormantWebData
        SOURCES "${WEB_ASSETS_ZIP}"
    )
    add_dependencies(FormantWebData FormantWebAssets)
    target_link_libraries(FormantForgePlugin PRIVATE FormantWebData)
    target_compile_definitions(FormantForgePlugin PRIVATE FORMANT_HAS_WEB_ZIP=1)
endif()

target_sources(FormantForgePlugin
    PRIVATE
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/LicenseManager.cpp
        src/LicenseVerify.cpp
)

target_compile_definitions(FormantForgePlugin
    PRIVATE
        FORMANT_REQUIRE_LICENSE=${_ff_require_license_num}
        FORMANT_LICENSE_PUBKEY="${FORMANT_LICENSE_PUBKEY}"
        FORMANT_CHECKOUT_URL="${FORMANT_CHECKOUT_URL}"
    PUBLIC
        JUCE_WEB_BROWSER=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(FormantForgePlugin
    PRIVATE
        formant_core
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(APPLE)
    target_link_libraries(FormantForgePlugin PRIVATE "-framework Security")
elseif(WIN32)
    target_compile_definitions(FormantForgePlugin
        PUBLIC
            JUCE_USE_WIN_WEBVIEW2=1
            JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
    )
    target_link_libraries(FormantForgePlugin
        PRIVATE
            bcrypt
            FormantWebView2
    )
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    juce_add_plugin(FormantForgeFX
        COMPANY_NAME "Altview Audio"
        PLUGIN_MANUFACTURER_CODE Alvw
        PLUGIN_CODE FmFx
        ICON_BIG "${FORMANT_APP_ICON}"
        ICON_SMALL "${FORMANT_APP_ICON}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
        FORMATS ${FORMANT_FX_FORMATS}
        PRODUCT_NAME "FormantForge FX"
        BUNDLE_ID "com.altviewaudio.formantforge.fx"
        NEEDS_WEB_BROWSER TRUE
        MICROPHONE_PERMISSION_ENABLED FALSE
    )

    if(WEB_DIST_FILES)
        target_link_libraries(FormantForgeFX PRIVATE FormantWebData)
        target_compile_definitions(FormantForgeFX PRIVATE FORMANT_HAS_WEB_ZIP=1)
    endif()

    target_sources(FormantForgeFX
        PRIVATE
            src/PluginProcessor.cpp
            src/PluginEditor.cpp
            src/LicenseManager.cpp
            src/LicenseVerify.cpp
    )

    target_compile_definitions(FormantForgeFX
        PRIVATE
            FORMANT_IS_FX=1
            FORMANT_REQUIRE_LICENSE=${_ff_require_license_num}
            FORMANT_LICENSE_PUBKEY="${FORMANT_LICENSE_PUBKEY}"
            FORMANT_CHECKOUT_URL="${FORMANT_CHECKOUT_URL}"
        PUBLIC
            JUCE_WEB_BROWSER=1
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0
    )

    target_link_libraries(FormantForgeFX
        PRIVATE
            formant_core
            juce::juce_audio_utils
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
    )

    if(APPLE)
        target_link_libraries(FormantForgeFX PRIVATE "-framework Security")
    elseif(WIN32)
        target_compile_definitions(FormantForgeFX
            PUBLIC
                JUCE_USE_WIN_WEBVIEW2=1
                JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        )
        target_link_libraries(FormantForgeFX
            PRIVATE
                bcrypt
                FormantWebView2
        )
    endif()
endif()
```

---

### 2. `packages/plugin-juce/src/PluginEditor.cpp`

主な変更点:
- `#if JUCE_WINDOWS` で `Backend::webview2` を明示指定し、`%APPDATA%\Altview Audio\FormantForge\WebView2` を書き込み可能な `userDataFolder` に設定（DAW 実行ディレクトリ `Program Files` への書込み権限エラーを回避）。
- 背景色 (`0xff070b11`) とステータスバー無効化を併せて設定し、初回ロード時の白フラッシュを防止。
- MSVC 向けに `#include <algorithm>` を明示追加。

```cpp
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
```

---

### 3. `packages/plugin-juce/src/LicenseVerify.cpp`

主な変更点:
- `#elif defined(_WIN32)` で Windows CNG (`bcrypt.h`) による P-256 ECDSA-SHA256 署名検証を実装。
- 65byte 非圧縮公開鍵 (`0x04 || X(32) || Y(32)`) を `BCRYPT_ECCKEY_BLOB` (`BCRYPT_ECDSA_PUBLIC_P256_MAGIC`, `cbKey = 32`) に変換して `BCryptImportKeyPair` で読み込み。
- macOS 実装と同一の対象（`payloadSeg` の生 ASCII バイト列）を `BCRYPT_SHA256_ALGORITHM` でハッシュし、64byte raw `r||s` 署名をそのまま `BCryptVerifySignature` で検証。
- `appendDerInteger` / `rawSignatureToDer` を `#if defined(__APPLE__)` 内に収め、Windows での未使用関数警告を防止。

```cpp
#include "LicenseVerify.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace ff::plugin {

namespace {

bool base64Decode(const std::string& in, std::vector<uint8_t>& out, bool urlSafe) {
    out.clear();
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == (urlSafe ? '-' : '+')) v = 62;
        else if (c == (urlSafe ? '_' : '/')) v = 63;
        else if (c == '=') break;
        else if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        else return false;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return true;
}

#if defined(__APPLE__)
// One DER INTEGER from a 32-byte big-endian unsigned value.
void appendDerInteger(std::vector<uint8_t>& der, const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i + 1 < n && p[i] == 0) ++i;
    const bool pad = (p[i] & 0x80) != 0;
    der.push_back(0x02);
    der.push_back(static_cast<uint8_t>(n - i + (pad ? 1 : 0)));
    if (pad) der.push_back(0x00);
    der.insert(der.end(), p + i, p + n);
}

// WebCrypto signs ECDSA as raw r||s; Security.framework wants X9.62 DER.
std::vector<uint8_t> rawSignatureToDer(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> body;
    appendDerInteger(body, raw.data(), 32);
    appendDerInteger(body, raw.data() + 32, 32);
    std::vector<uint8_t> der{0x30, static_cast<uint8_t>(body.size())};
    der.insert(der.end(), body.begin(), body.end());
    return der;
}
#endif

} // namespace

LicenseVerifyResult verifyLicenseKey(const std::string& keyIn, const std::string& publicKeyBase64) {
    LicenseVerifyResult res;

    std::string key;
    for (char c : keyIn) {
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t') key.push_back(c);
    }
    if (key.rfind("FF1-", 0) != 0) {
        res.error = "This is not a FormantForge license key (it should start with FF1-).";
        return res;
    }
    const size_t dot = key.find('.', 4);
    if (dot == std::string::npos) {
        res.error = "The license key is incomplete. Copy the whole key from your purchase page.";
        return res;
    }
    const std::string payloadSeg = key.substr(4, dot - 4);
    std::vector<uint8_t> payload, sig, pub;
    if (!base64Decode(payloadSeg, payload, true) || !base64Decode(key.substr(dot + 1), sig, true) || sig.size() != 64) {
        res.error = "The license key is damaged. Copy the whole key from your purchase page.";
        return res;
    }
    if (!base64Decode(publicKeyBase64, pub, false) || pub.size() != 65 || pub[0] != 0x04) {
        res.error = "This build has no license public key.";
        return res;
    }

#if defined(__APPLE__)
    const void* keys[] = {kSecAttrKeyType, kSecAttrKeyClass};
    const void* vals[] = {kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClassPublic};
    CFDictionaryRef attrs = CFDictionaryCreate(nullptr, keys, vals, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDataRef pubData = CFDataCreate(nullptr, pub.data(), static_cast<CFIndex>(pub.size()));
    SecKeyRef secKey = SecKeyCreateWithData(pubData, attrs, nullptr);

    const std::vector<uint8_t> der = rawSignatureToDer(sig);
    CFDataRef msg = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(payloadSeg.data()),
                                 static_cast<CFIndex>(payloadSeg.size()));
    CFDataRef sigData = CFDataCreate(nullptr, der.data(), static_cast<CFIndex>(der.size()));

    const bool ok = secKey != nullptr &&
        SecKeyVerifySignature(secKey, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, msg, sigData, nullptr);

    CFRelease(sigData);
    CFRelease(msg);
    if (secKey) CFRelease(secKey);
    CFRelease(pubData);
    CFRelease(attrs);

    if (!ok) {
        res.error = "This license key is not valid.";
        return res;
    }
    res.valid = true;
    res.payloadJson.assign(payload.begin(), payload.end());
#elif defined(_WIN32)
    BCRYPT_ALG_HANDLE hHashAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    BCRYPT_ALG_HANDLE hSignAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    do {
        // 1. Compute SHA-256 digest of payloadSeg (same signed bytes as macOS/WebCrypto)
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hHashAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
            break;
        }
        DWORD hashObjLen = 0;
        DWORD cbData = 0;
        if (!BCRYPT_SUCCESS(BCryptGetProperty(hHashAlg, BCRYPT_OBJECT_LENGTH,
                                              reinterpret_cast<PUCHAR>(&hashObjLen),
                                              sizeof(hashObjLen), &cbData, 0))) {
            break;
        }
        std::vector<uint8_t> hashObj(hashObjLen);
        if (!BCRYPT_SUCCESS(BCryptCreateHash(hHashAlg, &hHash, hashObj.data(), hashObjLen, nullptr, 0, 0))) {
            break;
        }
        if (!BCRYPT_SUCCESS(BCryptHashData(hHash,
                                           reinterpret_cast<PUCHAR>(const_cast<char*>(payloadSeg.data())),
                                           static_cast<ULONG>(payloadSeg.size()), 0))) {
            break;
        }
        uint8_t digest[32]{};
        if (!BCRYPT_SUCCESS(BCryptFinishHash(hHash, digest, static_cast<ULONG>(sizeof(digest)), 0))) {
            break;
        }

        // 2. Import 65-byte uncompressed SEC1 P-256 public key (0x04 || X(32) || Y(32))
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hSignAlg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0))) {
            break;
        }
        BCRYPT_ECCKEY_BLOB blobHeader{};
        blobHeader.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
        blobHeader.cbKey = 32;

        std::vector<uint8_t> keyBlob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
        std::memcpy(keyBlob.data(), &blobHeader, sizeof(BCRYPT_ECCKEY_BLOB));
        std::memcpy(keyBlob.data() + sizeof(BCRYPT_ECCKEY_BLOB), pub.data() + 1, 64);

        if (!BCRYPT_SUCCESS(BCryptImportKeyPair(hSignAlg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &hKey,
                                                keyBlob.data(), static_cast<ULONG>(keyBlob.size()), 0))) {
            break;
        }

        // 3. Verify 64-byte raw r||s ECDSA signature directly (CNG expects raw r||s)
        const NTSTATUS verifyStatus = BCryptVerifySignature(
            hKey,
            nullptr,
            digest,
            static_cast<ULONG>(sizeof(digest)),
            const_cast<PUCHAR>(sig.data()),
            static_cast<ULONG>(sig.size()),
            0);
        ok = (verifyStatus == 0);
    } while (false);

    if (hKey) BCryptDestroyKey(hKey);
    if (hSignAlg) BCryptCloseAlgorithmProvider(hSignAlg, 0);
    if (hHash) BCryptDestroyHash(hHash);
    if (hHashAlg) BCryptCloseAlgorithmProvider(hHashAlg, 0);

    if (!ok) {
        res.error = "This license key is not valid.";
        return res;
    }
    res.valid = true;
    res.payloadJson.assign(payload.begin(), payload.end());
#else
    res.error = "License keys cannot be verified on this platform.";
#endif
    return res;
}

} // namespace ff::plugin
```

---

### 4. `CMakePresets.json`

主な変更点:
- `configurePresets` / `buildPresets` に `plugin-windows` を追加（Visual Studio 17 2022・x64・Release）。
- `CMAKE_MSVC_RUNTIME_LIBRARY` に `MultiThreaded$<$<CONFIG:Debug>:Debug>`（静的 CRT `/MT`）を指定し、`WebView2LoaderStatic.lib` との CRT 不一致（`LNK2038`）を防ぎつつ、エンドユーザー環境での VC++ 再頒布可能パッケージ依存を排除。

```json
{
  "version": 6,
  "cmakeMinimumRequired": {
    "major": 3,
    "minor": 24,
    "patch": 0
  },
  "configurePresets": [
    {
      "name": "core-release",
      "displayName": "Core C++20 Engine + Tests + Analyzer (Release)",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/core-release",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Release",
        "FORMANT_BUILD_TESTS": "ON",
        "FORMANT_BUILD_ANALYZER": "ON",
        "FORMANT_BUILD_WASM": "OFF",
        "FORMANT_BUILD_PLUGIN": "OFF"
      }
    },
    {
      "name": "core-debug",
      "displayName": "Core C++20 Engine + Tests (Debug)",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/core-debug",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "FORMANT_BUILD_TESTS": "ON",
        "FORMANT_BUILD_ANALYZER": "ON",
        "FORMANT_BUILD_WASM": "OFF",
        "FORMANT_BUILD_PLUGIN": "OFF"
      }
    },
    {
      "name": "wasm-release",
      "displayName": "Emscripten WASM Targets (FEM Worker + Standalone AudioWorklet)",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/wasm-release",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Release",
        "FORMANT_BUILD_TESTS": "OFF",
        "FORMANT_BUILD_ANALYZER": "OFF",
        "FORMANT_BUILD_WASM": "ON",
        "FORMANT_BUILD_PLUGIN": "OFF"
      }
    },
    {
      "name": "plugin-macos",
      "displayName": "JUCE 8 macOS VST3 + AU + Standalone",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/plugin-macos",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Release",
        "FORMANT_BUILD_TESTS": "OFF",
        "FORMANT_BUILD_ANALYZER": "OFF",
        "FORMANT_BUILD_WASM": "OFF",
        "FORMANT_BUILD_PLUGIN": "ON",
        "CMAKE_OSX_ARCHITECTURES": "arm64",
        "CMAKE_OSX_DEPLOYMENT_TARGET": "12.0"
      }
    },
    {
      "name": "plugin-windows",
      "displayName": "JUCE 8 Windows x64 VST3 + Standalone",
      "generator": "Visual Studio 17 2022",
      "architecture": {
        "value": "x64",
        "strategy": "set"
      },
      "binaryDir": "${sourceDir}/build/plugin-windows",
      "cacheVariables": {
        "CMAKE_MSVC_RUNTIME_LIBRARY": "MultiThreaded$<$<CONFIG:Debug>:Debug>",
        "FORMANT_BUILD_TESTS": "OFF",
        "FORMANT_BUILD_ANALYZER": "OFF",
        "FORMANT_BUILD_WASM": "OFF",
        "FORMANT_BUILD_PLUGIN": "ON"
      }
    },
    {
      "name": "plugin-ios",
      "displayName": "JUCE 8 iOS Standalone + AUv3 (Xcode, device)",
      "generator": "Xcode",
      "binaryDir": "${sourceDir}/build/plugin-ios",
      "cacheVariables": {
        "CMAKE_SYSTEM_NAME": "iOS",
        "CMAKE_OSX_DEPLOYMENT_TARGET": "15.0",
        "FORMANT_BUILD_TESTS": "OFF",
        "FORMANT_BUILD_ANALYZER": "OFF",
        "FORMANT_BUILD_WASM": "OFF",
        "FORMANT_BUILD_PLUGIN": "ON",
        "CMAKE_OSX_SYSROOT": "iphoneos"
      }
    },
    {
      "name": "plugin-ios-sim",
      "displayName": "JUCE 8 iOS Standalone + AUv3 (Xcode, Simulator)",
      "inherits": "plugin-ios",
      "binaryDir": "${sourceDir}/build/plugin-ios-sim",
      "cacheVariables": {
        "CMAKE_OSX_SYSROOT": "iphonesimulator"
      }
    }
  ],
  "buildPresets": [
    { "name": "core-release", "configurePreset": "core-release" },
    { "name": "core-debug", "configurePreset": "core-debug" },
    { "name": "wasm-release", "configurePreset": "wasm-release" },
    { "name": "plugin-macos", "configurePreset": "plugin-macos" },
    { "name": "plugin-windows", "configurePreset": "plugin-windows", "configuration": "Release" },
    { "name": "plugin-ios", "configurePreset": "plugin-ios", "configuration": "Release" },
    { "name": "plugin-ios-sim", "configurePreset": "plugin-ios-sim", "configuration": "Debug" }
  ],
  "testPresets": [
    {
      "name": "core-release",
      "configurePreset": "core-release",
      "output": { "outputOnFailure": true }
    }
  ]
}
```

---

### 5-A. `tools/release/build_windows_installer.iss`（新規作成）

主な内容:
- `FormantForge.vst3` および `FormantForge FX.vst3` バンドルを標準 VST3 フォルダ（`C:\Program Files\Common Files\VST3`）へ、Standalone `FormantForge.exe` を `C:\Program Files\Altview Audio\FormantForge` へインストール。
- コンポーネント選択（Instrument VST3 / FX VST3 / Standalone）、スタートメニュー＆デスクトップショートカット、アンインストーラー登録に対応。
- WebView2 Runtime 未導入環境ではインストール完了時に案内メッセージを表示（サイレントインストール時は抑止）。
- `/DMyAppVersion=x.y.z` で `CMakeLists.txt` のバージョンを外部から注入可能。

```iss
; FormantForge Windows x64 Installer (Inno Setup 6)
; Usage:
;   iscc /DMyAppVersion=2.1.0 tools\release\build_windows_installer.iss

#ifndef MyAppVersion
  #define MyAppVersion "2.1.0"
#endif

#ifndef BuildDir
  #define BuildDir "..\..\build\plugin-windows"
#endif

#ifndef OutputDirPath
  #define OutputDirPath "..\..\dist-installer"
#endif

#define MyAppName "FormantForge"
#define MyAppPublisher "Altview Audio"
#define MyAppURL "https://formantforge.ormant-orge.workers.dev/"
#define MyAppExeName "FormantForge.exe"

[Setup]
AppId={{8C9E4F71-5A2B-4E1C-9D3A-7F1B2C4E8A90}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf64}\{#MyAppPublisher}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
#if VER >= 0x06030000
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#else
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
#endif
OutputDir={#OutputDirPath}
OutputBaseFilename=FormantForge-{#MyAppVersion}-Windows-x64-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Full installation (Recommended)"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "FormantForge Instrument VST3 Plugin (64-bit)"; Types: full custom
Name: "fx_vst3"; Description: "FormantForge FX Resonator VST3 Effect (64-bit)"; Types: full custom
Name: "standalone"; Description: "FormantForge Standalone Studio"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Components: standalone; Flags: unchecked

[Files]
; Instrument VST3 bundle -> C:\Program Files\Common Files\VST3\FormantForge.vst3
Source: "{#BuildDir}\packages\plugin-juce\FormantForgePlugin_artefacts\Release\VST3\FormantForge.vst3\*"; DestDir: "{commoncf64}\VST3\FormantForge.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

; FX Resonator VST3 bundle -> C:\Program Files\Common Files\VST3\FormantForge FX.vst3
Source: "{#BuildDir}\packages\plugin-juce\FormantForgeFX_artefacts\Release\VST3\FormantForge FX.vst3\*"; DestDir: "{commoncf64}\VST3\FormantForge FX.vst3"; Components: fx_vst3; Flags: ignoreversion recursesubdirs createallsubdirs

; Standalone application -> C:\Program Files\Altview Audio\FormantForge\FormantForge.exe
Source: "{#BuildDir}\packages\plugin-juce\FormantForgePlugin_artefacts\Release\Standalone\{#MyAppExeName}"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Components: standalone; Flags: nowait postinstall skipifsilent

[Code]
function IsWebView2Installed(): Boolean;
var
  pv: String;
begin
  Result :=
    (RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0')) or
    (RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0')) or
    (RegQueryStringValue(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and (not IsWebView2Installed()) then
  begin
    if not WizardSilent() then
      MsgBox('Microsoft Edge WebView2 Runtime was not detected on this PC.' #13#10 +
             'FormantForge requires WebView2 Runtime to display its user interface.' #13#10 +
             'Please install it from https://developer.microsoft.com/microsoft-edge/webview2/',
             mbInformation, MB_OK);
  end;
end;
```

---

### 5-B. `.github/workflows/ci.yml`

主な変更点:
- `plugin-windows` ジョブで `cmake --preset plugin-windows` を使用して x64 Release ビルド＆テストを実行。
- `tools/release/build_windows_installer.iss` を Inno Setup (`ISCC.exe`) でコンパイルしてインストーラー `.exe` を生成。
- VST3（Instrument + FX）・Standalone `.exe`・インストーラー `.exe` を `dist-win-artifacts/` に整理し、`actions/upload-artifact@v4` でアップロード。
- `core-and-wasm` / `plugin-macos` / `plugin-ios` はそのまま維持。

```yaml
name: FormantForge CI

on:
  push:
    branches: [ main, master ]
  pull_request:

jobs:
  core-and-wasm:
    runs-on: macos-15
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-node@v4
        with:
          node-version: '22'
      - name: Install build tools
        run: brew install cmake ninja emscripten
      - name: Install Web UI dependencies
        run: npm --prefix packages/web-ui ci || npm --prefix packages/web-ui install
      - name: Run full multi-agent harness
        run: ./tools/agent-harness/verify_all.sh

  plugin-macos:
    runs-on: macos-15
    needs: core-and-wasm
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-node@v4
        with:
          node-version: '22'
      - name: Install build tools
        run: brew install cmake ninja
      - name: Build Web UI dist for embedded WebView
        run: |
          npm --prefix packages/web-ui ci || npm --prefix packages/web-ui install
          npm --prefix packages/web-ui run build
      - name: Build and verify VST3 / AU / Standalone
        run: ./tools/agent-harness/verify_plugin_macos.sh

  plugin-ios:
    runs-on: macos-15
    needs: core-and-wasm
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-node@v4
        with:
          node-version: '22'
      - name: Install build tools
        run: brew install cmake
      - name: Build Web UI dist for embedded WKWebView
        run: |
          npm --prefix packages/web-ui ci || npm --prefix packages/web-ui install
          npm --prefix packages/web-ui run build
      - name: Build and verify iOS Standalone + AUv3 (Simulator, unsigned)
        run: ./tools/agent-harness/verify_plugin_ios.sh

  plugin-windows:
    runs-on: windows-latest
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-node@v4
        with:
          node-version: '22'
      - name: Build Web UI dist
        run: |
          npm --prefix packages/web-ui ci || npm --prefix packages/web-ui install
          npm --prefix packages/web-ui run build
      - name: Configure & Build Windows VST3 / Standalone
        shell: pwsh
        run: |
          cmake --preset plugin-windows -DFORMANT_BUILD_TESTS=ON
          cmake --build --preset plugin-windows --parallel
          ctest --test-dir build/plugin-windows -C Release --output-on-failure
      - name: Build Windows Installer (.exe)
        shell: pwsh
        run: |
          $match = Select-String -Path CMakeLists.txt -Pattern '^project\(FormantForge VERSION ([0-9.]+)'
          $version = if ($match) { $match.Matches[0].Groups[1].Value } else { "2.1.0" }
          $isccCmd = Get-Command iscc -ErrorAction SilentlyContinue
          $iscc = if ($isccCmd) { $isccCmd.Source } else { "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
          if (-not (Test-Path $iscc)) {
            choco install innosetup -y --no-progress
            $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
          }
          & $iscc "/DMyAppVersion=$version" "tools\release\build_windows_installer.iss"
      - name: Stage Windows Artifacts
        shell: pwsh
        run: |
          $artRoot = "dist-win-artifacts"
          New-Item -ItemType Directory -Force -Path "$artRoot/VST3", "$artRoot/Standalone", "$artRoot/Installer" | Out-Null

          $vst3Inst = "build/plugin-windows/packages/plugin-juce/FormantForgePlugin_artefacts/Release/VST3/FormantForge.vst3"
          $vst3Fx   = "build/plugin-windows/packages/plugin-juce/FormantForgeFX_artefacts/Release/VST3/FormantForge FX.vst3"
          $appExe   = "build/plugin-windows/packages/plugin-juce/FormantForgePlugin_artefacts/Release/Standalone/FormantForge.exe"
          $setupExe = Get-ChildItem -Path "dist-installer" -Filter "FormantForge-*-Windows-x64-Setup.exe" | Select-Object -First 1

          if (-not (Test-Path $vst3Inst)) { throw "Missing Instrument VST3: $vst3Inst" }
          if (-not (Test-Path $vst3Fx))   { throw "Missing FX VST3: $vst3Fx" }
          if (-not (Test-Path $appExe))   { throw "Missing Standalone EXE: $appExe" }
          if (-not $setupExe)             { throw "Missing Windows Installer EXE in dist-installer/" }

          Copy-Item -Recurse -Force $vst3Inst "$artRoot/VST3/"
          Copy-Item -Recurse -Force $vst3Fx   "$artRoot/VST3/"
          Copy-Item -Force $appExe            "$artRoot/Standalone/"
          Copy-Item -Force $setupExe.FullName "$artRoot/Installer/"
      - name: Upload Windows Artifacts (VST3 + Standalone + Installer)
        uses: actions/upload-artifact@v4
        with:
          name: FormantForge-Windows-x64
          path: dist-win-artifacts
          if-no-files-found: error
```

---

### 補足（リリースビルド時のライセンス有効化）
Windows でライセンス認証を有効にしたリリース用インストーラーをローカル／リリースワークフローでビルドする場合は、以下のように `-DFORMANT_REQUIRE_LICENSE=ON` を渡してビルドしてください（macOS 側 `build_macos_installer.sh` と同じ CMake 変数です）。

```powershell
npm --prefix packages/web-ui run build
cmake --preset plugin-windows -DFORMANT_REQUIRE_LICENSE=ON
cmake --build --preset plugin-windows --parallel
iscc /DMyAppVersion=2.1.0 tools\release\build_windows_installer.iss
```
---

### 実装メモ（2026-12-04, branch `claude/windows-x64-pipeline-10d684`）

上の計画を HEAD (`52d791b`) に当てはめた際の差分:

- `FetchContent_Declare(webview2 ...)` から `SOURCE_SUBDIR "nonexistent_skip_cmakelists"` を外した（NuGet 展開が壊れるため）。パッケージに CMakeLists.txt が無いので、`FetchContent_MakeAvailable` は取得と展開だけを行う。macOS 上で同じ宣言を単体の CMake で取得し、`build/native/include/WebView2.h`・`WebView2EnvironmentOptions.h`・`build/native/x64/WebView2LoaderStatic.lib` が揃うことを確認済み。見つからなければ configure 時に `FATAL_ERROR` で止める。
- web UI の zip は HEAD のフィルタ済みファイル一覧（`WEB_DIST_REL_FILES`, `VERBATIM`）を維持。一覧が約 7,300 文字あり cmd.exe の 8,191 文字制限に近いので、Windows だけ `cmake -E tar --files-from=<一覧ファイル>` で渡す（Apple は従来どおり引数で渡す。zip の中身は同一であることを確認済み）。
- `"-framework Security"` / `bcrypt` + WebView2 の分岐は `formant_link_platform()` 関数にまとめ、Instrument と FX の両方から呼ぶ。Apple 側のリンク内容は変わらない。
- `LicenseVerify.cpp` の CNG 部分は計画どおり。`sizeof` → `ULONG` の明示キャストと `BCRYPT_SUCCESS(verifyStatus)` だけ変更。
- ライセンスの往復テスト（`tools/release/license_test/run.sh`）に `VERIFY_BIN` を追加し、検証 CLI を単体でビルドする `tools/release/license_test/CMakeLists.txt` を追加。CI の Windows ジョブで CNG 版をこのテストに通す（macOS の動作は変更なし）。
- インストーラーの出力先は `dist-installer-windows/`（`dist-installer/` は macOS リリース用のため分けた）。`DefaultDirName` は `{autopf}`（64-bit モードで Program Files）。
- CI の Windows ジョブは `core-and-wasm` を待たずに並列で走る（計画どおり）。各ネイティブコマンドの終了コードを pwsh で確認する。

未検証（Windows 実機または CI でしか確認できないもの）:
MSVC での core-cpp / JUCE / プラグインのコンパイルとリンク（`/MT` と `WebView2LoaderStatic.lib` の CRT 整合を含む）、CNG による署名検証の実動作、WebView2 での UI 表示、VST3 のホスト読み込み、Inno Setup のコンパイルとインストール／アンインストール、署名なし exe に対する SmartScreen の挙動。Windows の Authenticode コード署名は未対応。
- 2026-12-04 CI 初回: `windows-latest` ランナーは Visual Studio 2026（18）になっていて、`plugin-windows` プリセットの `"generator": "Visual Studio 17 2022"` で configure が止まった。generator の指定を外し、インストール済みの最新の Visual Studio を CMake に選ばせる（2022 だけの PC でもそのまま動く）。
