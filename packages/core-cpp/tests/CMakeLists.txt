add_executable(test_physics_fem test_physics_fem.cpp)
target_compile_definitions(test_physics_fem PRIVATE FORMANT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(test_physics_fem PRIVATE formant_core)
add_test(NAME physics_fem COMMAND test_physics_fem)

add_executable(test_fem_accuracy test_fem_accuracy.cpp)
target_link_libraries(test_fem_accuracy PRIVATE formant_core)
add_test(NAME fem_accuracy COMMAND test_fem_accuracy)

add_executable(test_modal_analysis test_modal_analysis.cpp)
target_link_libraries(test_modal_analysis PRIVATE formant_analysis)
add_test(NAME modal_analysis COMMAND test_modal_analysis)

add_executable(test_measure_pipeline test_measure_pipeline.cpp)
target_link_libraries(test_measure_pipeline PRIVATE formant_analysis)
add_test(NAME measure_pipeline COMMAND test_measure_pipeline)

if(TARGET formant_measure)
    add_test(NAME measure_cli
        COMMAND ${CMAKE_COMMAND}
            -DMEASURE=$<TARGET_FILE:formant_measure>
            -DSPEC=${CMAKE_SOURCE_DIR}/docs/validation/examples/al-bar.json
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/measure_cli
            -P ${CMAKE_CURRENT_SOURCE_DIR}/measure_cli.cmake)
endif()

add_executable(test_rt_audio test_rt_audio.cpp)
target_link_libraries(test_rt_audio PRIVATE formant_core)
# Windows gives the main thread 1 MB of stack (macOS 8 MB): fail the build here on any frame over 256 KB,
# e.g. a ~1.15 MB AudioEngine local, instead of a segfault that only Windows CI sees.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_rt_audio PRIVATE -Wframe-larger-than=262144 -Werror=frame-larger-than)
endif()
add_test(NAME rt_audio COMMAND test_rt_audio)

add_executable(test_modal_bank test_modal_bank.cpp)
target_link_libraries(test_modal_bank PRIVATE formant_core)
add_test(NAME modal_bank COMMAND test_modal_bank)
