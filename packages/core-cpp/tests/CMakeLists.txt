add_executable(test_physics_fem test_physics_fem.cpp)
target_compile_definitions(test_physics_fem PRIVATE FORMANT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(test_physics_fem PRIVATE formant_core)
add_test(NAME physics_fem COMMAND test_physics_fem)

add_executable(test_rt_audio test_rt_audio.cpp)
target_link_libraries(test_rt_audio PRIVATE formant_core)
add_test(NAME rt_audio COMMAND test_rt_audio)
