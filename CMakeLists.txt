cmake_minimum_required(VERSION 3.22)
project(Carrageenan VERSION 0.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Windows: bundle the C++ runtime into the .exe so nothing else needs installing.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Downloaded archives get the time they were unpacked (avoids needless rebuilds)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

# ---------------------------------------------------------------------------
# JUCE: use a local copy if CARRAGEENAN_JUCE_DIR is given, otherwise download it.
# ---------------------------------------------------------------------------
set(CARRAGEENAN_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")
if(CARRAGEENAN_JUCE_DIR)
    add_subdirectory(${CARRAGEENAN_JUCE_DIR} JUCE)
else()
    include(FetchContent)
    # Plain archive downloads (not git), so building only needs Visual Studio and CMake
    FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.10.zip)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# Signalsmith Stretch (MIT): pitch-shifts audio clips for remixes. Header-only.
# Use local copies with CARRAGEENAN_STRETCH_DIR / CARRAGEENAN_LINEAR_DIR, otherwise download.
# ---------------------------------------------------------------------------
set(CARRAGEENAN_STRETCH_DIR "" CACHE PATH "Path to signalsmith-stretch 1.4.0 (optional)")
set(CARRAGEENAN_LINEAR_DIR "" CACHE PATH "Path to signalsmith linear 0.6.4 (optional)")
if(NOT CARRAGEENAN_STRETCH_DIR OR NOT CARRAGEENAN_LINEAR_DIR)
    include(FetchContent)
    # SOURCE_SUBDIR points nowhere on purpose: only the headers are needed, not their build files
    FetchContent_Declare(sstretch URL https://github.com/Signalsmith-Audio/signalsmith-stretch/archive/refs/tags/1.4.0.zip
                         SOURCE_SUBDIR no-build)
    FetchContent_Declare(slinear URL https://github.com/Signalsmith-Audio/linear/archive/refs/tags/0.6.4.zip
                         SOURCE_SUBDIR no-build)
    FetchContent_MakeAvailable(sstretch slinear)
    set(CARRAGEENAN_STRETCH_DIR ${sstretch_SOURCE_DIR})
    set(CARRAGEENAN_LINEAR_DIR ${slinear_SOURCE_DIR})
endif()
set(CARRAGEENAN_STRETCH_INCLUDES ${CARRAGEENAN_STRETCH_DIR}/include ${CARRAGEENAN_LINEAR_DIR}/include)

# Optional: Steinberg ASIO SDK (GPLv3 option) for low-latency audio interfaces.
# Point this at the SDK's "common" folder (the one containing iasiodrv.h).
set(CARRAGEENAN_ASIO_SDK_COMMON "" CACHE PATH "Path to ASIO SDK 'common' folder (optional)")

# Optional: VST2 plugin hosting. Steinberg no longer licenses its VST2 SDK, so this uses
# FST, an independent clean-room VST2 header (GPLv3, https://git.iem.at/zmoelnig/FST).
# Point this at a checkout of FST (the folder containing fst/fst.h).
set(CARRAGEENAN_FST_DIR "" CACHE PATH "Path to an FST checkout for VST2 hosting (optional)")
set(CARRAGEENAN_VST2_INCLUDE "")
if(CARRAGEENAN_FST_DIR AND EXISTS "${CARRAGEENAN_FST_DIR}/fst/fst.h")
    message(STATUS "Carrageenan: building with VST2 support (FST header from ${CARRAGEENAN_FST_DIR})")
    set(CARRAGEENAN_VST2_INCLUDE "${CMAKE_BINARY_DIR}/vst2-headers")
    # FST declares the speaker list as an open-ended array, but JUCE sizes its memory for it
    # the way the original header did (room for 8 speakers). Make a copy that matches, or JUCE
    # writes past the end of a buffer when it asks a plugin about its channels.
    file(READ "${CARRAGEENAN_FST_DIR}/fst/fst.h" FST_TEXT)
    # The same goes for the MIDI note-name buffer (64 characters), which JUCE keeps on the stack.
    string(REPLACE "t_fstSpeakerProperties speakers[];" "t_fstSpeakerProperties speakers[8];" FST_FIXED "${FST_TEXT}")
    string(REPLACE "char keyName[];" "char keyName[64];" FST_FIXED2 "${FST_FIXED}")
    if(FST_FIXED STREQUAL FST_TEXT OR FST_FIXED2 STREQUAL FST_FIXED)
        message(FATAL_ERROR "FST header layout changed: couldn't size its arrays. Use the pinned FST version.")
    endif()
    set(FST_FIXED "${FST_FIXED2}")
    file(WRITE "${CARRAGEENAN_VST2_INCLUDE}/fst/fst.h" "${FST_FIXED}")
    # JUCE expects the original file names; these tiny wrappers point it at FST.
    foreach(H aeffect.h aeffectx.h)
        file(WRITE "${CARRAGEENAN_VST2_INCLUDE}/pluginterfaces/vst2.x/${H}"
             "#pragma once\n#ifndef FST2VST\n#define FST2VST 1\n#endif\n#ifndef FST_DONT_DEPRECATE_UNKNOWN\n#define FST_DONT_DEPRECATE_UNKNOWN 1\n#endif\n#include \"../../fst/fst.h\"\n")
    endforeach()
endif()

juce_add_gui_app(Carrageenan
    PRODUCT_NAME "Carrageenan"
    COMPANY_NAME "IMN8"
    VERSION 0.7.0
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png)

target_sources(Carrageenan PRIVATE
    Source/Main.cpp
    Source/Engine/Model.cpp
    Source/Engine/Engine.cpp
    Source/Engine/BuiltinPlugins.cpp
    Source/Engine/Export.cpp
    Source/Engine/ExportDsp.cpp
    Source/Engine/PitchDetector.cpp
    Source/Engine/Mp3Writer.cpp
    Source/Engine/MusicKey.cpp
    Source/Engine/PitchShift.cpp
    Source/Engine/Sequencer.cpp
    Source/Engine/Tempo.cpp
    Source/UI/MainComponent.cpp
    Source/UI/ArrangeView.cpp
    Source/UI/MixerView.cpp
    Source/UI/PianoRollView.cpp
    Source/UI/StepView.cpp
    Source/UI/Dialogs.cpp
    Source/UI/Tuner.cpp)

target_include_directories(Carrageenan PRIVATE Source ${CARRAGEENAN_STRETCH_INCLUDES})
if(MSVC)
    set_source_files_properties(Source/Engine/PitchShift.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()

target_compile_definitions(Carrageenan PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Carrageenan,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Carrageenan,JUCE_VERSION>"
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(CARRAGEENAN_VST2_INCLUDE)
    target_include_directories(Carrageenan PRIVATE ${CARRAGEENAN_VST2_INCLUDE})
    target_compile_definitions(Carrageenan PRIVATE JUCE_PLUGINHOST_VST=1)
endif()

if(CARRAGEENAN_ASIO_SDK_COMMON)
    message(STATUS "Carrageenan: building with ASIO support from ${CARRAGEENAN_ASIO_SDK_COMMON}")
    target_include_directories(Carrageenan PRIVATE ${CARRAGEENAN_ASIO_SDK_COMMON})
    target_compile_definitions(Carrageenan PRIVATE JUCE_ASIO=1)
endif()

target_link_libraries(Carrageenan
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(WIN32)
    target_link_libraries(Carrageenan PRIVATE mfplat mfreadwrite mfuuid ole32)
endif()

# ---------------------------------------------------------------------------
# Small headless test of the export DSP (loudness + true-peak limiter).
# ---------------------------------------------------------------------------
option(CARRAGEENAN_BUILD_TESTS "Build DSP tests" OFF)
if(CARRAGEENAN_BUILD_TESTS)
    juce_add_console_app(CarrageenanTests PRODUCT_NAME "CarrageenanTests")
    target_sources(CarrageenanTests PRIVATE Tests/DspTests.cpp Source/Engine/ExportDsp.cpp Source/Engine/PitchDetector.cpp)
    target_include_directories(CarrageenanTests PRIVATE Source)
    target_compile_definitions(CarrageenanTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(CarrageenanTests PRIVATE juce::juce_audio_basics juce::juce_dsp juce::juce_core)

    juce_add_console_app(CarrageenanEngineTests PRODUCT_NAME "CarrageenanEngineTests")
    target_sources(CarrageenanEngineTests PRIVATE Tests/EngineTests.cpp
        Source/Engine/Model.cpp Source/Engine/Engine.cpp Source/Engine/BuiltinPlugins.cpp
        Source/Engine/Export.cpp Source/Engine/ExportDsp.cpp Source/Engine/PitchDetector.cpp Source/Engine/Mp3Writer.cpp
        Source/Engine/MusicKey.cpp Source/Engine/PitchShift.cpp Source/Engine/Sequencer.cpp Source/Engine/Tempo.cpp)
    target_include_directories(CarrageenanEngineTests PRIVATE Source ${CARRAGEENAN_STRETCH_INCLUDES})
    target_compile_definitions(CarrageenanEngineTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1
        JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
    target_link_libraries(CarrageenanEngineTests PRIVATE juce::juce_audio_utils juce::juce_audio_processors
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)
    if(WIN32)
        target_link_libraries(CarrageenanEngineTests PRIVATE mfplat mfreadwrite mfuuid ole32)
    endif()
    if(CARRAGEENAN_VST2_INCLUDE)
        target_include_directories(CarrageenanEngineTests PRIVATE ${CARRAGEENAN_VST2_INCLUDE})
        target_compile_definitions(CarrageenanEngineTests PRIVATE JUCE_PLUGINHOST_VST=1)
        # A tiny VST2 synth built with the same header, so the tests can load a real VST2
        add_library(CarrageenanTestVst2 MODULE Tests/TestVst2Plugin.cpp)
        target_include_directories(CarrageenanTestVst2 PRIVATE ${CARRAGEENAN_VST2_INCLUDE})
        set_target_properties(CarrageenanTestVst2 PROPERTIES PREFIX "" OUTPUT_NAME "CarrageenanTestVst2"
                              LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/testvst2"
                              LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/testvst2"
                              LIBRARY_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/testvst2")
        add_dependencies(CarrageenanEngineTests CarrageenanTestVst2)
        target_compile_definitions(CarrageenanEngineTests PRIVATE
            CARRAGEENAN_TEST_VST2_DIR="${CMAKE_BINARY_DIR}/testvst2")
    endif()
endif()
