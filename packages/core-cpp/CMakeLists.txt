cmake_minimum_required(VERSION 3.24)

add_library(formant_core STATIC
    src/schema/SchemaPresets.cpp
    src/schema/JsonSpecIo.cpp
    src/geometry/ParametricBuilders.cpp
    src/geometry/ObjStlLoader.cpp
    src/fem/ShellElement.cpp
    src/fem/TetElement.cpp
    src/fem/HexElement.cpp
    src/fem/PhysicalDamping.cpp
    src/fem/AcousticRadiation.cpp
    src/fem/CavityAndTail.cpp
    src/fem/SparseFemSolver.cpp
    src/dsp/WaveguideString.cpp
    src/dsp/WaveguideBore.cpp
    src/dsp/AcousticSpace.cpp
    src/dsp/AudioEngine.cpp
)

target_include_directories(formant_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(formant_core
    PUBLIC
        Eigen3::Eigen
        Spectra
)

target_compile_features(formant_core PUBLIC cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(formant_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(EMSCRIPTEN)
    target_compile_options(formant_core PUBLIC -msimd128)
endif()

if(FORMANT_BUILD_ANALYZER AND NOT EMSCRIPTEN)
    add_executable(formant_analyzer tools/formant_analyzer.cpp)
    target_link_libraries(formant_analyzer PRIVATE formant_core)
endif()

# Offline measurement analysis (WAV reading, modal parameter extraction, comparison of a struck bar or plate with the
# FEM prediction). Host tools and tests only: never linked into the audio engine, the plugin or the WASM modules.
if(NOT EMSCRIPTEN AND (FORMANT_BUILD_ANALYZER OR FORMANT_BUILD_TESTS))
    add_library(formant_analysis STATIC
        src/analysis/WavIo.cpp
        src/analysis/ModalAnalysis.cpp
        src/analysis/SyntheticImpact.cpp
        src/analysis/MiniJson.cpp
        src/analysis/SpecimenModel.cpp
        src/analysis/ModeMatching.cpp
        src/analysis/Comparison.cpp
    )
    target_include_directories(formant_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(formant_analysis PUBLIC formant_core)
    target_compile_features(formant_analysis PUBLIC cxx_std_20)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(formant_analysis PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
    if(FORMANT_BUILD_ANALYZER)
        add_executable(formant_measure tools/formant_measure.cpp)
        target_link_libraries(formant_measure PRIVATE formant_analysis)
    endif()
endif()
