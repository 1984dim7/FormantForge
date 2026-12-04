cmake_minimum_required(VERSION 3.24)

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

set(FORMANT_PLUGIN_FORMATS VST3 AU Standalone)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FORMANT_PLUGIN_FORMATS AUv3 Standalone)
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
    # Zip exactly the filtered list (not "."), so the exclusions above also keep wasm/worklets out of the binary.
    set(WEB_DIST_REL_FILES "")
    foreach(_web_file IN LISTS WEB_DIST_FILES)
        file(RELATIVE_PATH _web_rel "${WEB_DIST_DIR}" "${_web_file}")
        list(APPEND WEB_DIST_REL_FILES "${_web_rel}")
    endforeach()
    add_custom_command(
        OUTPUT "${WEB_ASSETS_ZIP}"
        COMMAND ${CMAKE_COMMAND} -E rm -f "${WEB_ASSETS_ZIP}"
        COMMAND ${CMAKE_COMMAND} -E tar "cf" "${WEB_ASSETS_ZIP}" --format=zip ${WEB_DIST_REL_FILES}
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
        "-framework Security"
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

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
        FORMATS VST3 AU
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
            "-framework Security"
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
    )
endif()
