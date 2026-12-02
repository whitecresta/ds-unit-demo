cmake_minimum_required(VERSION 3.22)
project(DrumSynth VERSION 0.39.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: use a local checkout if given (-DJUCE_PATH=...), otherwise download it.
if(DEFINED JUCE_PATH)
    add_subdirectory(${JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# The Mac also gets an Audio Unit (Logic and GarageBand load nothing else) and is built for
# both Apple Silicon and Intel (the workflow sets the architectures). macOS 11 or later.
if(APPLE)
    set(DSUNIT_FORMATS VST3 AU Standalone)
else()
    set(DSUNIT_FORMATS VST3 Standalone)
endif()

# The free demo (-DDSUNIT_DEMO=ON): the same instrument with saving and exporting taken out
# and a pause in the sound every minute and a half (src/Demo.h). It has its own name, plugin
# code and bundle ID, so it installs beside the full version and a DAW tells the two apart.
option(DSUNIT_DEMO "Build the free demo instead of the full version" OFF)
if(DSUNIT_DEMO)
    set(DSUNIT_PRODUCT "DS-Unit Demo")
    set(DSUNIT_CODE Dsy0)
    set(DSUNIT_BUNDLE com.chrisperkins.drumsynth.demo)
    set(DSUNIT_DEMO_FLAG 1)
else()
    set(DSUNIT_PRODUCT "DS-Unit")
    set(DSUNIT_CODE Dsy1)
    set(DSUNIT_BUNDLE com.chrisperkins.drumsynth)
    set(DSUNIT_DEMO_FLAG 0)
endif()

juce_add_plugin(DrumSynth
    COMPANY_NAME "Chris Perkins"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Cprk
    PLUGIN_CODE ${DSUNIT_CODE}
    FORMATS ${DSUNIT_FORMATS}
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED TRUE          # recording into a Sample track (macOS asks once)
    MICROPHONE_PERMISSION_TEXT "DS-Unit records from the audio input when you sample into a track."
    HARDENED_RUNTIME_ENABLED TRUE               # needed for Apple's notarisation, once the builds are signed
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
    VST3_CATEGORIES Instrument Drum
    PRODUCT_NAME "${DSUNIT_PRODUCT}"   # DS-Unit since v0.26 (was DrumSynth: the codes and bundle ID stay, so DAW projects still find it)
    BUNDLE_ID ${DSUNIT_BUNDLE})

target_sources(DrumSynth PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/SampleBank.cpp
    src/WaveBank.cpp
    src/Undo.cpp
    src/Presets.cpp
    src/Panels.cpp
    src/Mixer.cpp
    src/ModPanels.cpp
    src/Workflow.cpp
    src/Components.cpp
    src/MachineViews.cpp
    src/Browser.cpp
    src/Projects.cpp
    src/Keys.cpp
    src/Demos.cpp)

# The standalone app: its own window, which starts with a new project each time
target_sources(DrumSynth_Standalone PRIVATE src/StandaloneApp.cpp)
target_compile_definitions(DrumSynth_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

# The display font (DotGothic16, SIL Open Font License: assets/fonts/OFL.txt)
juce_add_binary_data(DrumSynthAssets SOURCES assets/fonts/DotGothic16-Regular.ttf)
set_target_properties(DrumSynthAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_include_directories(DrumSynth PRIVATE dsp src third_party/signalsmith)

target_compile_definitions(DrumSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    DSUNIT_DEMO=${DSUNIT_DEMO_FLAG}
    DRUMSYNTH_VERSION="${PROJECT_VERSION}")

target_link_libraries(DrumSynth
    PRIVATE
        DrumSynthAssets
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Headless test: loads the processor, plays MIDI, checks the output.
option(DRUMSYNTH_TESTS "Build the headless processor test" OFF)
if(DRUMSYNTH_TESTS)
    juce_add_console_app(ProcessorTest PRODUCT_NAME "ProcessorTest")
    target_sources(ProcessorTest PRIVATE tests/ProcessorTest.cpp src/PluginProcessor.cpp src/PluginEditor.cpp src/SampleBank.cpp src/WaveBank.cpp src/Undo.cpp src/Presets.cpp
    src/Panels.cpp src/Mixer.cpp src/ModPanels.cpp src/Workflow.cpp src/Components.cpp src/MachineViews.cpp src/Browser.cpp src/Projects.cpp src/Keys.cpp src/Demos.cpp)
    target_include_directories(ProcessorTest PRIVATE dsp src third_party/signalsmith)
    target_compile_definitions(ProcessorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 DRUMSYNTH_TEST_BUILD=1 DSUNIT_DEMO=${DSUNIT_DEMO_FLAG} DRUMSYNTH_VERSION="${PROJECT_VERSION}")
    target_link_libraries(ProcessorTest PRIVATE DrumSynthAssets juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)

    # The DSP checks (plain C++, no JUCE) and the processor test, run by ctest
    # and by the GitHub workflow on every push.
    enable_testing()
    set(DRUMSYNTH_TEST_OUT ${CMAKE_CURRENT_BINARY_DIR}/test-output)
    file(MAKE_DIRECTORY ${DRUMSYNTH_TEST_OUT})
    foreach(t test_fx test_lfo test_sample test_sequencer test_reference test_circuits test_ladder test_ota test_bass test_arp test_spaces test_fmsynth test_loudness test_poly test_wave)
        add_executable(${t} tools/${t}.cpp)
        target_include_directories(${t} PRIVATE dsp tools third_party/signalsmith)
        target_compile_definitions(${t} PRIVATE _USE_MATH_DEFINES)
    endforeach()

    # The tests keep whole patterns (about 140 KB each) as local variables, which
    # overflows Windows' default 1 MB stack. Give the test programs 16 MB there.
    # (Linux and macOS already give 8 MB.) The plugin and app keep the default.
    if(MSVC)
        foreach(t ProcessorTest test_fx test_lfo test_sample test_sequencer test_reference test_circuits test_ladder test_ota test_bass test_arp test_spaces test_fmsynth test_loudness test_poly test_wave)
            target_link_options(${t} PRIVATE /STACK:16777216)
        endforeach()
    endif()
    add_test(NAME dsp_effects   COMMAND test_fx ${DRUMSYNTH_TEST_OUT})
    add_test(NAME dsp_lfo       COMMAND test_lfo ${DRUMSYNTH_TEST_OUT})
    add_test(NAME dsp_sample    COMMAND test_sample ${DRUMSYNTH_TEST_OUT})
    add_test(NAME dsp_sequencer COMMAND test_sequencer ${DRUMSYNTH_TEST_OUT})
    add_test(NAME dsp_circuits  COMMAND test_circuits ${DRUMSYNTH_TEST_OUT})
    add_test(NAME dsp_ladder    COMMAND test_ladder)
    add_test(NAME dsp_ota       COMMAND test_ota)
    add_test(NAME dsp_bass      COMMAND test_bass)
    add_test(NAME dsp_arp       COMMAND test_arp)
    add_test(NAME dsp_spaces    COMMAND test_spaces)
    add_test(NAME dsp_fmsynth   COMMAND test_fmsynth)
    add_test(NAME dsp_poly      COMMAND test_poly)
    add_test(NAME dsp_wave      COMMAND test_wave)
    add_test(NAME dsp_loudness  COMMAND test_loudness)
    add_test(NAME dsp_reference COMMAND test_reference ${DRUMSYNTH_TEST_OUT} ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference_sounds.txt)
    add_test(NAME processor     COMMAND ProcessorTest)
    add_test(NAME input_gate     COMMAND ProcessorTest --gate)
    add_test(NAME device_rate    COMMAND ProcessorTest --rate)
    if(DSUNIT_DEMO)   # the demo's workflow job runs just this one (ctest -R demo_limits)
        add_test(NAME demo_limits COMMAND ProcessorTest --demo)
    endif()
endif()
