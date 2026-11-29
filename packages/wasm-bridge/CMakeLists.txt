cmake_minimum_required(VERSION 3.24)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "packages/wasm-bridge requires Emscripten toolchain")
endif()

set(WASM_OUT_DIR "${CMAKE_SOURCE_DIR}/packages/web-ui/public/wasm")
file(MAKE_DIRECTORY "${WASM_OUT_DIR}")

# 1. Standalone WASM DSP module for AudioWorklet (zero JS glue, zero dynamic memory growth)
add_executable(formant_dsp dsp_worklet_abi.cpp)
target_link_libraries(formant_dsp PRIVATE formant_core)
set_target_properties(formant_dsp PROPERTIES
    SUFFIX ".wasm"
    RUNTIME_OUTPUT_DIRECTORY "${WASM_OUT_DIR}"
)
target_link_options(formant_dsp PRIVATE
    "-O3"
    "-msimd128"
    "--no-entry"
    "-sSTANDALONE_WASM=1"
    "-sSTACK_SIZE=262144"
    "-sINITIAL_MEMORY=33554432"
    "-sALLOW_MEMORY_GROWTH=0"
    "-sERROR_ON_UNDEFINED_SYMBOLS=0"
)

# 2. Modularized ES6 Worker WASM module for 3D Geometry + Sparse FEM + PAT + Mesh Import
add_executable(formant_fem fem_worker_bindings.cpp)
target_link_libraries(formant_fem PRIVATE formant_core)
set_target_properties(formant_fem PROPERTIES
    SUFFIX ".js"
    RUNTIME_OUTPUT_DIRECTORY "${WASM_OUT_DIR}"
)
target_link_options(formant_fem PRIVATE
    "-O3"
    "-lembind"
    "-sMODULARIZE=1"
    "-sEXPORT_ES6=1"
    "-sENVIRONMENT=worker"
    "-sSTACK_SIZE=1048576"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=33554432"
)
