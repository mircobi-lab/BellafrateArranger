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
    Source/engine/TestSounds.cpp
    Source/engine/Song.cpp Source/engine/StyleWriter.cpp Source/engine/Sf2Subset.cpp Source/engine/StyleBuilder.cpp)
target_include_directories(bfa_engine PUBLIC Source/engine)

include(FetchContent)

# FluidSynth (LGPL 2.1) come libreria statica: solo il sintetizzatore, niente driver audio/MIDI e niente glib
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
foreach(opt alsa aufile dbus ipv6 jack ladspa libsndfile midishare network oss dsound wasapi waveout winmidi sdl3
            pulseaudio pipewire readline openmp native-dls signalsmith portaudio systemd coreaudio coremidi framework
            threads unicode opensles oboe)
    set(enable-${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(osal "cpp11" CACHE STRING "" FORCE)
set(FLUIDSYNTH_DIR "" CACHE PATH "Percorso di una copia locale di FluidSynth")
if(FLUIDSYNTH_DIR AND EXISTS "${FLUIDSYNTH_DIR}/CMakeLists.txt")
    add_subdirectory("${FLUIDSYNTH_DIR}" fluidsynth EXCLUDE_FROM_ALL)
    set(fluidsynth_SOURCE_DIR "${FLUIDSYNTH_DIR}")
    set(fluidsynth_BINARY_DIR "${CMAKE_BINARY_DIR}/fluidsynth")
else()
    FetchContent_Declare(fluidsynth
        GIT_REPOSITORY https://github.com/FluidSynth/fluidsynth.git
        GIT_TAG v2.6.3
        GIT_SHALLOW TRUE
        GIT_SUBMODULES gcem
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(fluidsynth)
endif()

# Gli oggetti di FluidSynth entrano direttamente in bfa_gm: il generatore Xcode non compila una libreria
# fatta solo di $<TARGET_OBJECTS> (la libfluidsynth di FluidSynth), mentre una con un sorgente suo sì.
add_library(bfa_gm STATIC Source/engine/GmSynth.cpp)
target_link_libraries(bfa_gm PUBLIC bfa_engine libfluidsynth-OBJ)
target_include_directories(bfa_gm PUBLIC "${fluidsynth_SOURCE_DIR}/include" "${fluidsynth_BINARY_DIR}/include")
target_compile_definitions(bfa_gm PUBLIC FLUIDSYNTH_NOT_A_DLL)

# Rubber Band 4.0.0 (GPL 2 o successive): velocità e tonalità delle basi audio, versione a file unico
set(RUBBERBAND_DIR "" CACHE PATH "Percorso di una copia locale di Rubber Band")
if(RUBBERBAND_DIR AND EXISTS "${RUBBERBAND_DIR}/single/RubberBandSingle.cpp")
    set(rubberband_SOURCE_DIR "${RUBBERBAND_DIR}")
else()
    FetchContent_Declare(rubberband
        GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
        GIT_TAG v4.0.0
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(rubberband)   # niente CMakeLists dentro: scarica soltanto
endif()
add_library(bfa_audio STATIC Source/engine/AudioPlayer.cpp "${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp")
target_include_directories(bfa_audio PUBLIC "${rubberband_SOURCE_DIR}" Source/engine)
set_target_properties(bfa_audio PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_definitions(bfa_audio PRIVATE _USE_MATH_DEFINES NOMINMAX)
endif()

# libusb (LGPL 2.1): solo per il display del Push 2, statica dentro il plugin (come in Sample Forge)
if(NOT BFA_ENGINE_ONLY)
    set(LIBUSB_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(LIBUSB_INSTALL_TARGETS OFF CACHE BOOL "" FORCE)
    set(LIBUSB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(LIBUSB_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(LIBUSB_ENABLE_UDEV OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(libusb
        GIT_REPOSITORY https://github.com/libusb/libusb-cmake.git
        GIT_TAG        v1.0.30-0
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(libusb)
    set_target_properties(usb-1.0 PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

add_executable(arranger_test tools/arranger_test.cpp)
target_link_libraries(arranger_test PRIVATE bfa_gm bfa_audio)
target_compile_definitions(arranger_test PRIVATE BFA_WITH_GM=1)

option(BFA_ENGINE_ONLY "Compila solo il motore e i test (senza JUCE)" OFF)
if(BFA_ENGINE_ONLY)
    return()
endif()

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

set(BFA_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ControlSurface.cpp Source/PushPages.cpp
                Source/push2/Push2Display.cpp Source/push2/Push2Protocol.cpp)
target_sources(BellafrateArranger PRIVATE ${BFA_SOURCES})

target_compile_definitions(BellafrateArranger PUBLIC
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_JACK=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

target_link_libraries(BellafrateArranger
    PRIVATE
        bfa_gm
        bfa_audio
        usb-1.0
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
    target_compile_definitions(BfaSnapshot PRIVATE JUCE_USE_MP3AUDIOFORMAT=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JucePlugin_Name="BellafrateArranger" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1 JucePlugin_IsMidiEffect=0)
    target_link_libraries(BfaSnapshot PRIVATE bfa_gm bfa_audio usb-1.0 BellafrateStyles juce::juce_audio_utils)
endif()
