cmake_minimum_required(VERSION 3.22)
project(anc_measurement_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(measurement_tests main.cpp p0_tests.cpp read_guard_tests.cpp
    ../../app/src/main/cpp/AncProcessor.cpp
    ../../app/src/main/cpp/AdaptiveFilter.cpp)
target_include_directories(measurement_tests PRIVATE ../../app/src/main/cpp)
if(MSVC)
    target_compile_options(measurement_tests PRIVATE /utf-8)
endif()
enable_testing()
add_test(NAME measurement_tests COMMAND measurement_tests)