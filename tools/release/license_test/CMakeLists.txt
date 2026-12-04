# Builds the license verifier CLI on its own (no JUCE), for run.sh on platforms without the clang++ one-liner.
#   cmake -S tools/release/license_test -B build/license-test && cmake --build build/license-test --config Release
#   VERIFY_BIN=build/license-test/Release/verify.exe bash tools/release/license_test/run.sh   (Windows)
cmake_minimum_required(VERSION 3.24)
project(formant_license_verify_test CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(verify verify_main.cpp ../../../packages/plugin-juce/src/LicenseVerify.cpp)

if(APPLE)
    target_link_libraries(verify PRIVATE "-framework Security" "-framework CoreFoundation")
elseif(WIN32)
    target_link_libraries(verify PRIVATE bcrypt)
endif()

if(MSVC)
    target_compile_options(verify PRIVATE /W4 /WX)
else()
    target_compile_options(verify PRIVATE -Wall -Wextra -Werror)
endif()
