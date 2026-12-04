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

# Windows: WebView2 SDK (headers + WebView2LoaderStatic.lib), linked statically so no WebView2Loader.dll ships.
# The NuGet package has no CMakeLists.txt, so FetchContent_MakeAvailable only downloads and extracts it.
# Offline: pass -DFORMANT_WEBVIEW2_DIR=<extracted package> or extract it to .deps_cache/webview2-src.
if(WIN32)
    set(FORMANT_WEBVIEW2_DIR "" CACHE PATH "Optional local path to an extracted Microsoft.Web.WebView2 NuGet package")
    if(FORMANT_WEBVIEW2_DIR STREQUAL "" AND EXISTS "${CMAKE_SOURCE_DIR}/.deps_cache/webview2-src/build/native/include/WebView2.h")
        set(FORMANT_WEBVIEW2_DIR "${CMAKE_SOURCE_DIR}/.deps_cache/webview2-src")
    endif()

    if(FORMANT_WEBVIEW2_DIR STREQUAL "")
        FetchContent_Declare(
            webview2
            URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2792.45
            DOWNLOAD_NAME Microsoft.Web.WebView2.1.0.2792.45.zip
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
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

    set(_ff_webview2_lib "${_ff_webview2_root}/build/native/${_ff_webview2_arch}/WebView2LoaderStatic.lib")
    if(NOT EXISTS "${_ff_webview2_root}/build/native/include/WebView2.h" OR NOT EXISTS "${_ff_webview2_lib}")
        message(FATAL_ERROR "WebView2 SDK not found under ${_ff_webview2_root} (need build/native/include/WebView2.h and ${_ff_webview2_lib})")
    endif()

    add_library(FormantWebView2 INTERFACE)
    target_include_directories(FormantWebView2 SYSTEM INTERFACE "${_ff_webview2_root}/build/native/include")
    target_link_libraries(FormantWebView2 INTERFACE "${_ff_webview2_lib}")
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

# Offline license verification uses the OS crypto library: Security.framework on Apple, CNG (bcrypt) on Windows.
# Windows also shows the UI through WebView2 (Edge), statically linked; the default IE backend cannot run the UI.
function(formant_link_platform target)
    if(APPLE)
        target_link_libraries(${target} PRIVATE "-framework Security")
    elseif(WIN32)
        target_compile_definitions(${target}
            PUBLIC
                JUCE_USE_WIN_WEBVIEW2=1
                JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        )
        target_link_libraries(${target} PRIVATE bcrypt FormantWebView2)
    endif()
endfunction()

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
    # Zip exactly the filtered list (not "."), so the exclusions above also keep wasm/worklets out of the binary.
    set(WEB_DIST_REL_FILES "")
    foreach(_web_file IN LISTS WEB_DIST_FILES)
        file(RELATIVE_PATH _web_rel "${WEB_DIST_DIR}" "${_web_file}")
        list(APPEND WEB_DIST_REL_FILES "${_web_rel}")
    endforeach()
    if(WIN32)
        # cmd.exe caps a command line at 8191 characters and the file list is already ~7k, so read it from a file.
        list(JOIN WEB_DIST_REL_FILES "\n" _web_list_content)
        set(WEB_ASSETS_LIST "${CMAKE_CURRENT_BINARY_DIR}/web_ui_dist_files.txt")
        file(CONFIGURE OUTPUT "${WEB_ASSETS_LIST}" CONTENT "${_web_list_content}\n" @ONLY)
        set(_web_tar_inputs "--files-from=${WEB_ASSETS_LIST}")
    else()
        set(_web_tar_inputs ${WEB_DIST_REL_FILES})
    endif()
    add_custom_command(
        OUTPUT "${WEB_ASSETS_ZIP}"
        COMMAND ${CMAKE_COMMAND} -E rm -f "${WEB_ASSETS_ZIP}"
        COMMAND ${CMAKE_COMMAND} -E tar "cf" "${WEB_ASSETS_ZIP}" --format=zip ${_web_tar_inputs}
        WORKING_DIRECTORY "${WEB_DIST_DIR}"
        DEPENDS ${WEB_DIST_FILES}
        COMMENT "Packaging web-ui dist bundle for JUCE WebBrowserComponent"
        VERBATIM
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

formant_link_platform(FormantForgePlugin)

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

    formant_link_platform(FormantForgeFX)
endif()
