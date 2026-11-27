cmake_minimum_required(VERSION 3.22)
project(Carrageenan VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Windows: bundle the C++ runtime into the .exe so nothing else needs installing.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ---------------------------------------------------------------------------
# JUCE: use a local copy if CARRAGEENAN_JUCE_DIR is given, otherwise download it.
# ---------------------------------------------------------------------------
set(CARRAGEENAN_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")
if(CARRAGEENAN_JUCE_DIR)
    add_subdirectory(${CARRAGEENAN_JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Optional: Steinberg ASIO SDK (GPLv3 option) for low-latency audio interfaces.
# Point this at the SDK's "common" folder (the one containing iasiodrv.h).
set(CARRAGEENAN_ASIO_SDK_COMMON "" CACHE PATH "Path to ASIO SDK 'common' folder (optional)")

juce_add_gui_app(Carrageenan
    PRODUCT_NAME "Carrageenan"
    COMPANY_NAME "IMN8"
    VERSION 0.4.0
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
    Source/UI/MainComponent.cpp
    Source/UI/ArrangeView.cpp
    Source/UI/MixerView.cpp
    Source/UI/PianoRollView.cpp
    Source/UI/StepView.cpp
    Source/UI/Dialogs.cpp
    Source/UI/Tuner.cpp)

target_include_directories(Carrageenan PRIVATE Source)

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
        Source/Engine/Export.cpp Source/Engine/ExportDsp.cpp Source/Engine/PitchDetector.cpp Source/Engine/Mp3Writer.cpp)
    target_include_directories(CarrageenanEngineTests PRIVATE Source)
    target_compile_definitions(CarrageenanEngineTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1
        JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
    target_link_libraries(CarrageenanEngineTests PRIVATE juce::juce_audio_utils juce::juce_audio_processors
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)
    if(WIN32)
        target_link_libraries(CarrageenanEngineTests PRIVATE mfplat mfreadwrite mfuuid ole32)
    endif()
endif()
