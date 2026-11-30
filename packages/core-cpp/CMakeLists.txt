cmake_minimum_required(VERSION 3.24)

add_library(formant_core STATIC
    src/schema/SchemaPresets.cpp
    src/schema/JsonSpecIo.cpp
    src/geometry/ParametricBuilders.cpp
    src/geometry/ObjStlLoader.cpp
    src/fem/ShellElement.cpp
    src/fem/TetElement.cpp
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
