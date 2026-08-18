cmake_minimum_required(VERSION 4.2)

project(DualSenseAudioRouter VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(DualSenseAudioRouter
    src/common/main.cpp
    src/common/AudioClip.h
    src/common/WaveFile.h
    src/common/WaveFile.cpp
    src/common/VoiceDSP.h
    src/common/VoiceDSP.cpp
    src/common/Platform.h
)

target_include_directories(DualSenseAudioRouter PRIVATE src/common)

if(WIN32)
    target_sources(DualSenseAudioRouter PRIVATE src/platform/windows/PlatformWindows.cpp)
    target_compile_definitions(DualSenseAudioRouter PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(DualSenseAudioRouter PRIVATE ole32 xaudio2 setupapi hid)
elseif(APPLE)
    target_sources(DualSenseAudioRouter PRIVATE src/platform/macos/PlatformMac.cpp)

    find_library(COREAUDIO_FRAMEWORK CoreAudio REQUIRED)
    find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
    find_library(AUDIOUNIT_FRAMEWORK AudioUnit REQUIRED)
    find_library(COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    find_library(IOKIT_FRAMEWORK IOKit REQUIRED)

    target_link_libraries(DualSenseAudioRouter PRIVATE
        ${COREAUDIO_FRAMEWORK}
        ${AUDIOTOOLBOX_FRAMEWORK}
        ${AUDIOUNIT_FRAMEWORK}
        ${COREFOUNDATION_FRAMEWORK}
        ${IOKIT_FRAMEWORK}
    )
else()
    message(FATAL_ERROR "DualSenseAudioRouter currently supports Windows and macOS only.")
endif()

if(MSVC)
    target_compile_options(DualSenseAudioRouter PRIVATE /W4 /permissive-)
else()
    target_compile_options(DualSenseAudioRouter PRIVATE -Wall -Wextra -Wpedantic)
endif()

set_target_properties(DualSenseAudioRouter PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    XCODE_SCHEME_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    XCODE_GENERATE_SCHEME TRUE
)

source_group(TREE "${CMAKE_SOURCE_DIR}/src" PREFIX "Source" FILES
    src/common/main.cpp
    src/common/AudioClip.h
    src/common/WaveFile.h
    src/common/WaveFile.cpp
    src/common/VoiceDSP.h
    src/common/VoiceDSP.cpp
    src/common/Platform.h
)

if(WIN32)
    source_group("Source\\platform\\windows" FILES src/platform/windows/PlatformWindows.cpp)
elseif(APPLE)
    source_group("Source/platform/macos" FILES src/platform/macos/PlatformMac.cpp)
endif()
