cmake_minimum_required(VERSION 3.22)

# MBStudio91 Bellafrate Arranger - arranger in stile Ketron per suonare con le basi.
project(BellafrateArranger VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(APPLE)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
    endif()
endif()

# Motore senza JUCE: lo usano il plugin e lo strumento di prova
add_library(bfa_engine STATIC
    Source/engine/Chord.cpp
    Source/engine/StyleReader.cpp
    Source/engine/Arranger.cpp
    Source/engine/TestSounds.cpp)
target_include_directories(bfa_engine PUBLIC Source/engine)

add_executable(arranger_test tools/arranger_test.cpp)
target_link_libraries(arranger_test PRIVATE bfa_engine)

option(BFA_ENGINE_ONLY "Compila solo il motore e i test (senza JUCE)" OFF)
if(BFA_ENGINE_ONLY)
    return()
endif()

include(FetchContent)
set(JUCE_DIR "" CACHE PATH "Percorso di una copia locale di JUCE")
if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.5
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(BFA_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND BFA_FORMATS AU)
endif()

juce_add_plugin(BellafrateArranger
    COMPANY_NAME "MBStudio91"
    COMPANY_WEBSITE "https://mbstudio91.fun"
    BUNDLE_ID "fun.mbstudio91.bellafratearranger"
    PRODUCT_NAME "BellafrateArranger"
    VERSION ${PROJECT_VERSION}
    PLUGIN_MANUFACTURER_CODE Mbst
    PLUGIN_CODE Mbfa
    FORMATS ${BFA_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Generator
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    HARDENED_RUNTIME_ENABLED TRUE
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/brand/icon.png")

include(MBStudioUI/MBStudioUI.cmake)
mbstudio_ui_add(BellafrateArranger)

file(GLOB BFA_STYLES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/styles/*.mid")
juce_add_binary_data(BellafrateStyles NAMESPACE BfaStyles HEADER_NAME BfaStyles.h SOURCES ${BFA_STYLES})

set(BFA_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_sources(BellafrateArranger PRIVATE ${BFA_SOURCES})

target_compile_definitions(BellafrateArranger PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_JACK=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

target_link_libraries(BellafrateArranger
    PRIVATE
        bfa_engine
        BellafrateStyles
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# Fotografia del pannello senza DAW (solo per lo sviluppo)
option(BFA_SNAPSHOT "Compila lo strumento che salva una foto del pannello" OFF)
if(BFA_SNAPSHOT)
    juce_add_gui_app(BfaSnapshot PRODUCT_NAME "BfaSnapshot")
    mbstudio_ui_add(BfaSnapshot)
    target_sources(BfaSnapshot PRIVATE tools/snapshot.cpp ${BFA_SOURCES})
    target_compile_definitions(BfaSnapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JucePlugin_Name="BellafrateArranger" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1 JucePlugin_IsMidiEffect=0)
    target_link_libraries(BfaSnapshot PRIVATE bfa_engine BellafrateStyles juce::juce_audio_utils)
endif()
