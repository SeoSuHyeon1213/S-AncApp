cmake_minimum_required(VERSION 3.22.1)
project(ancengine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Oboe는 Gradle 의존성(com.google.oboe:oboe)의 prefab 패키지로 제공된다.
find_package(oboe REQUIRED CONFIG)

add_library(ancengine SHARED
        AdaptiveFilter.cpp
        AncProcessor.cpp
        NativeAudioEngine.cpp
        jni_bridge.cpp)

# -ffast-math 는 std::isfinite 기반 발산 감지를 무력화하므로 사용하지 않는다.
target_compile_options(ancengine PRIVATE -Wall -Wextra -O3)
# NDK r27 requires explicit 16 KB ELF alignment for Android page-size compatibility.
target_link_options(ancengine PRIVATE
        "-Wl,-z,max-page-size=16384"
        "-Wl,-z,common-page-size=16384")
target_link_libraries(ancengine PRIVATE oboe::oboe log android)
