cmake_minimum_required(VERSION 3.24)
project(FormantForge VERSION 2.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(FORMANT_BUILD_TESTS "Build physics & real-time safety unit tests" ON)
option(FORMANT_BUILD_ANALYZER "Build headless WAV + JSON acoustic analyzer CLI" ON)
option(FORMANT_BUILD_WASM "Build Emscripten WASM worker & AudioWorklet targets" OFF)
option(FORMANT_BUILD_PLUGIN "Build JUCE 8 VST3/AU/Standalone/AUv3 targets" OFF)

# Keep subbuild directories per-binaryDir (prevents Ninja vs Xcode generator clashes)
# while reusing already-downloaded sources in .deps_cache when present.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/eigen-src/Eigen")
    set(FETCHCONTENT_SOURCE_DIR_EIGEN "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/eigen-src" CACHE PATH "" FORCE)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/spectra-src/include")
    set(FETCHCONTENT_SOURCE_DIR_SPECTRA "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/spectra-src" CACHE PATH "" FORCE)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/juce-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/.deps_cache/juce-src" CACHE PATH "" FORCE)
endif()

include(FetchContent)

# Header-only Eigen 3.4.0 (bypass subproject CMake for zero cross-compile friction)
FetchContent_Declare(
    eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR "nonexistent_skip_cmakelists"
)
FetchContent_MakeAvailable(eigen)

add_library(Eigen3_Eigen INTERFACE)
add_library(Eigen3::Eigen ALIAS Eigen3_Eigen)
target_include_directories(Eigen3_Eigen SYSTEM INTERFACE "${eigen_SOURCE_DIR}")

# Header-only Spectra 1.0.1
FetchContent_Declare(
    spectra
    URL https://github.com/yixuan/spectra/archive/refs/tags/v1.0.1.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR "nonexistent_skip_cmakelists"
)
FetchContent_MakeAvailable(spectra)

add_library(Spectra INTERFACE)
target_include_directories(Spectra SYSTEM INTERFACE "${spectra_SOURCE_DIR}/include")
target_link_libraries(Spectra INTERFACE Eigen3::Eigen)

add_subdirectory(packages/core-cpp)

if(FORMANT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(packages/core-cpp/tests)
endif()

if(FORMANT_BUILD_WASM)
    add_subdirectory(packages/wasm-bridge)
endif()

if(FORMANT_BUILD_PLUGIN)
    add_subdirectory(packages/plugin-juce)
endif()
