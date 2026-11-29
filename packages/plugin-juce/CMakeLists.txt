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

juce_add_plugin(FormantForgePlugin
    COMPANY_NAME "Altview Audio"
    PLUGIN_MANUFACTURER_CODE Alvw
    PLUGIN_CODE FmFg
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
)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set_target_properties(FormantForgePlugin PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
        XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
    )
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
)

target_compile_definitions(FormantForgePlugin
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
