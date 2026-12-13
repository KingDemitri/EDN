cmake_minimum_required(VERSION 3.22)
project(EDN VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
# Static MSVC runtime: the .vst3 works without the VC++ redistributable installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    # keep symbols (a separate .pdb) so a crash in a host can be traced to a line
    add_compile_options("$<$<CONFIG:Release>:/Zi>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")
endif()

# Use a local JUCE checkout if JUCE_DIR is given, otherwise download it.
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(EDN_FORMATS VST3 AU)
else()
    set(EDN_FORMATS VST3)
endif()

set(EDN_SOURCES source/PluginProcessor.cpp source/PluginEditor.cpp)
set(EDN_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1)
# Headless Linux CI/dev boxes may lack some X11 extension headers; these are optional for us.
if(UNIX AND NOT APPLE)
    set(EDN_LINUX_DEFS JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0)
endif()

# PLUGIN_CODE and PLUGIN_MANUFACTURER_CODE must never change, or saved projects lose the plugin.
juce_add_plugin(Eden
    COMPANY_NAME "Eden"
    PLUGIN_MANUFACTURER_CODE Edng
    PLUGIN_CODE Edn1
    FORMATS ${EDN_FORMATS}
    PRODUCT_NAME "Eden"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_plugin(EdnFx
    COMPANY_NAME "Eden"
    PLUGIN_MANUFACTURER_CODE Edng
    PLUGIN_CODE EdnF
    FORMATS ${EDN_FORMATS}
    PRODUCT_NAME "EDN FX"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Delay Reverb
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

foreach(T Eden EdnFx)
    target_sources(${T} PRIVATE ${EDN_SOURCES})
    target_include_directories(${T} PRIVATE engine source)
    target_compile_definitions(${T} PUBLIC ${EDN_DEFS} ${EDN_LINUX_DEFS})
    target_link_libraries(${T}
        PRIVATE
            juce::juce_audio_processors
            juce::juce_audio_formats
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    # Link-time optimisation is left off on Windows: it was implicated in a crash-on-click in FL Studio.
    if(NOT WIN32)
        target_link_libraries(${T} PUBLIC juce::juce_recommended_lto_flags)
    endif()
endforeach()
target_compile_definitions(Eden PUBLIC EDN_FX=0)
target_compile_definitions(EdnFx PUBLIC EDN_FX=1)

# ---- headless test harness (not part of the plugin build)
option(EDN_BUILD_TESTS "Build the headless test apps" OFF)
if(EDN_BUILD_TESTS)
    foreach(V 0 1)
        if(V EQUAL 0)
            set(TN EdenTest)
        else()
            set(TN EdnFxTest)
        endif()
        juce_add_console_app(${TN} PRODUCT_NAME "${TN}")
        target_sources(${TN} PRIVATE tests/PluginTest.cpp ${EDN_SOURCES})
        target_include_directories(${TN} PRIVATE engine source)
        target_compile_definitions(${TN} PRIVATE ${EDN_DEFS} ${EDN_LINUX_DEFS} EDN_FX=${V}
            JucePlugin_Name="${TN}" JUCE_MODAL_LOOPS_PERMITTED=1)
        if(UNIX AND NOT APPLE)
            target_link_libraries(${TN} PRIVATE X11) # the test keeps an X connection open (see main)
        endif()
        target_link_libraries(${TN} PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
    endforeach()

    add_executable(EdnRender tools/render.cpp)
    target_include_directories(EdnRender PRIVATE engine)
endif()
