cmake_minimum_required(VERSION 3.22)

project(BeatFlip VERSION 0.8.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # Static runtime: the .vst3 works without installing the VC++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

#==============================================================================
# Stem separation: demucs.cpp (MIT) + Eigen (header-only, MPL2).
# Built as its own static library so it is always optimised, even in Debug builds.
include(FetchContent)
FetchContent_Declare(eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/dd8c71e62852b2fe429edb6682ac91fd1c578a26/eigen-dd8c71e62852b2fe429edb6682ac91fd1c578a26.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR do-not-add-eigen-cmake)
FetchContent_MakeAvailable(eigen)

option(BEATFLIP_AVX2 "Compile the separation engine with AVX2/FMA on x86-64 (much faster)" ON)

file(GLOB BEATFLIP_DEMUCS_SOURCES CONFIGURE_DEPENDS third_party/demucs.cpp/src/*.cpp)
add_library(beatflip_demucs STATIC ${BEATFLIP_DEMUCS_SOURCES} third_party/demucs.cpp/glue/beatflip_demucs.cpp)
target_include_directories(beatflip_demucs
    PUBLIC  third_party/demucs.cpp/glue
    PRIVATE third_party/demucs.cpp/src ${eigen_SOURCE_DIR})
target_compile_definitions(beatflip_demucs PRIVATE NDEBUG EIGEN_NO_DEBUG)
set_target_properties(beatflip_demucs PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(beatflip_demucs PRIVATE /O2 /Ob2 /fp:fast /bigobj /W0 /EHsc)
    if(BEATFLIP_AVX2 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_compile_options(beatflip_demucs PRIVATE /arch:AVX2)
    endif()
else()
    target_compile_options(beatflip_demucs PRIVATE -O3 -fno-math-errno -freciprocal-math -fno-signed-zeros -fno-trapping-math -w)
    if(BEATFLIP_AVX2 AND NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
        target_compile_options(beatflip_demucs PRIVATE -mavx2 -mfma)
    endif()
endif()

set(BEATFLIP_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND BEATFLIP_FORMATS AU)
endif()

juce_add_plugin(BeatFlip
    COMPANY_NAME            "BeatFlip"
    PRODUCT_NAME            "BeatFlip"
    BUNDLE_ID               "com.beatflip.beatflip"
    PLUGIN_MANUFACTURER_CODE Btfl
    PLUGIN_CODE             Bfp1
    IS_SYNTH                TRUE
    NEEDS_MIDI_INPUT        FALSE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES         Instrument Sampler
    AU_MAIN_TYPE            kAudioUnitType_MusicDevice
    FORMATS                 ${BEATFLIP_FORMATS})

set(BEATFLIP_ENGINE_SOURCES
    Source/Engine/Analysis.cpp
    Source/Engine/Generator.cpp
    Source/Engine/ChopEngine.cpp
    Source/Engine/DrumSynth.cpp
    Source/Engine/Export.cpp
    Source/Engine/Separator.cpp
    Source/Engine/SampleKit.cpp
    Source/Engine/Taste.cpp
    Source/Engine/UserKits.cpp)

target_sources(BeatFlip PRIVATE
    ${BEATFLIP_ENGINE_SOURCES}
    Source/History.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/UI/WaveformView.cpp
    Source/UI/HistoryPanel.cpp
    Source/UI/KitEditor.cpp
    Source/UI/Theme.cpp)

target_include_directories(BeatFlip PRIVATE Source)

target_compile_definitions(BeatFlip PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(BeatFlip
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        beatflip_demucs
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(BEATFLIP_DEV_HOOKS "Enable development screenshot hooks" OFF)
if(BEATFLIP_DEV_HOOKS)
    target_compile_definitions(BeatFlip PRIVATE BEATFLIP_DEV_HOOKS=1)
endif()

# Command-line tool for testing the engine without a DAW.
option(BEATFLIP_BUILD_CLI "Build the BeatFlip command-line test tool" OFF)
if(BEATFLIP_BUILD_CLI)
    juce_add_console_app(BeatFlipCli PRODUCT_NAME "BeatFlipCli")
    target_sources(BeatFlipCli PRIVATE tools/Cli.cpp ${BEATFLIP_ENGINE_SOURCES})
    target_include_directories(BeatFlipCli PRIVATE Source)
    target_compile_definitions(BeatFlipCli PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
    target_link_libraries(BeatFlipCli PRIVATE
        juce::juce_audio_formats juce::juce_dsp beatflip_demucs
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
