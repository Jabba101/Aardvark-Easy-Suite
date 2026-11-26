# =============================================================================
#  Aardvark Easy Suite - beginner-friendly mixing plugins (VST3 / AU), built on JUCE
#
#  You don't need to edit this file to build them. JUCE (the free audio
#  framework they're built on) is downloaded automatically the first time
#  the project is opened, so there's nothing else to install by hand.
#  See "HOW TO BUILD.txt" for the step-by-step guide.
#
#  When the build finishes, every plugin is in one folder:
#      (build folder)/Finished Plugins/
#
#  How the project is laid out:
#      Effects/   the sound-shaping code (no windows or knobs in there)
#      Shared/    the parts every plugin shares: the look, the help bar,
#                 BYPASS / AUTO-GAIN, the preset menu, saving with projects
#      Plugins/   one folder per plugin: its knobs, window and presets
# =============================================================================
cmake_minimum_required(VERSION 3.22)

project(EasyPlugins VERSION 1.38.0)

# Link-time optimisation squeezes a few more percent of speed out of the
# finished plugins, but makes every build much slower (each plugin is
# optimised again as a whole at the end). On by default; GitHub's build turns
# it off so a build takes minutes rather than an hour.
option(EASY_LTO "Link-time optimisation (slower builds, slightly faster plugins)" ON)

# Build the Visual C++ runtime into the plugins themselves, so they also work
# on a PC that doesn't have Visual Studio installed. (No effect on macOS / Linux.)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ---- Download JUCE ----------------------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.4.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(JUCE)

# ---- The parts every plugin shares ------------------------------------------
set(SHARED_SOURCES
    Shared/EasyProcessor.h  Shared/EasyProcessor.cpp
    Shared/EasyWindow.h     Shared/EasyWindow.cpp
    Shared/Look.h           Shared/Look.cpp
    Shared/PresetBrowser.h  Shared/PresetBrowser.cpp
    Shared/Widgets.h        Shared/Widgets.cpp
    Shared/Parameters.h
    Effects/FastMath.h
    Effects/LoudnessMatcher.h)

set(FINISHED_PLUGINS_FOLDER "${CMAKE_BINARY_DIR}/Finished Plugins")

# ---- PFFFT: the fast FFT behind Easy Verb's BITCH-SLAP burst (ThirdParty/pffft/README.txt)
add_library(pffft STATIC ThirdParty/pffft/pffft.c ThirdParty/pffft/pffft_common.c)
target_include_directories(pffft PUBLIC ThirdParty/pffft)
target_compile_definitions(pffft PUBLIC PFFFT_STATIC_DEFINE)
target_compile_options(pffft PRIVATE $<$<C_COMPILER_ID:MSVC>:/FImalloc.h>)   # (pffft.c uses _alloca but forgets this header on Windows)
set_target_properties(pffft PROPERTIES POSITION_INDEPENDENT_CODE ON)

# add_easy_plugin(<target>
#     NAME        "<the name your DAW shows>"
#     CODE        <4 characters, exactly one capital, unique per plugin - never change it>
#     VERSION     <x.y.z>
#     BUNDLE_ID   <com.something.unique>
#     CATEGORIES  <VST3 categories, e.g. Fx Dynamics>
#     SOURCES     <the plugin's own files>)
function(add_easy_plugin target)
    cmake_parse_arguments(PLUGIN "INSTRUMENT" "NAME;CODE;VERSION;BUNDLE_ID" "CATEGORIES;SOURCES" ${ARGN})
    if(PLUGIN_INSTRUMENT)   # (an instrument: played from MIDI, makes its own sound)
        set(PLUGIN_SYNTH TRUE)
        set(PLUGIN_AU_TYPE kAudioUnitType_MusicDevice)
    else()
        set(PLUGIN_SYNTH FALSE)
        set(PLUGIN_AU_TYPE kAudioUnitType_Effect)
    endif()

    juce_add_plugin(${target}
        VERSION                     ${PLUGIN_VERSION}
        PRODUCT_NAME                "${PLUGIN_NAME}"
        COMPANY_NAME                "Aardvark Easy Suite"   # the maker: DAWs list the plugins in a folder with this name
        BUNDLE_ID                   ${PLUGIN_BUNDLE_ID}
        PLUGIN_MANUFACTURER_CODE    Hmst              # 4 characters, the same for every plugin - never change it
        PLUGIN_CODE                 ${PLUGIN_CODE}
        FORMATS                     VST3 AU           # AU is only built on a Mac
        IS_SYNTH                    ${PLUGIN_SYNTH}
        NEEDS_MIDI_INPUT            ${PLUGIN_SYNTH}
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     TRUE              # into "Finished Plugins" (not your system folders)
        VST3_COPY_DIR               "${FINISHED_PLUGINS_FOLDER}"
        AU_COPY_DIR                 "${FINISHED_PLUGINS_FOLDER}"
        NEEDS_WEB_BROWSER           FALSE
        NEEDS_CURL                  FALSE
        VST3_CATEGORIES             ${PLUGIN_CATEGORIES}
        AU_MAIN_TYPE                ${PLUGIN_AU_TYPE})

    target_sources(${target} PRIVATE ${PLUGIN_SOURCES} ${SHARED_SOURCES})
    target_include_directories(${target} PRIVATE Shared Effects)

    target_compile_definitions(${target}
        PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            $<$<BOOL:${EASY_LTO}>:juce::juce_recommended_lto_flags>
            juce::juce_recommended_warning_flags)
endfunction()

# ---- The plugins ------------------------------------------------------------
add_easy_plugin(EasyComp
    NAME        "Easy Comp"
    CODE        Ezcp
    VERSION     1.10.0
    BUNDLE_ID   com.homestudio.easycomp
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/Compressor.h
                Plugins/EasyComp/Presets.h
                Plugins/EasyComp/PluginProcessor.h
                Plugins/EasyComp/PluginProcessor.cpp
                Plugins/EasyComp/PluginEditor.h
                Plugins/EasyComp/PluginEditor.cpp)

add_easy_plugin(EasyTransient          # (called Easy Transient up to 1.2.0)
    NAME        "Easy Trans"
    CODE        Eztr
    VERSION     1.3.0
    BUNDLE_ID   com.homestudio.easytransient
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/TransientShaper.h
                Plugins/EasyTransient/Presets.h
                Plugins/EasyTransient/PluginProcessor.h
                Plugins/EasyTransient/PluginProcessor.cpp
                Plugins/EasyTransient/PluginEditor.h
                Plugins/EasyTransient/PluginEditor.cpp)

add_easy_plugin(EasyGate
    NAME        "Easy Gate"
    CODE        Ezgt
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easygate
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/Gate.h
                Plugins/EasyGate/Presets.h
                Plugins/EasyGate/PluginProcessor.h
                Plugins/EasyGate/PluginProcessor.cpp
                Plugins/EasyGate/PluginEditor.h
                Plugins/EasyGate/PluginEditor.cpp)

add_easy_plugin(EasyDS
    NAME        "Easy DS"
    CODE        Ezds
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easyds
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/DeEsser.h
                Effects/HarshnessFinder.h
                Plugins/EasyDS/Presets.h
                Plugins/EasyDS/PluginProcessor.h
                Plugins/EasyDS/PluginProcessor.cpp
                Plugins/EasyDS/PluginEditor.h
                Plugins/EasyDS/PluginEditor.cpp)

# Easy Verb - called Bitch-Slap up to 1.0.x (the gated burst is now one TYPE of it).
# The folder, target, CODE and bundle ID stay as they were, so your DAW sees the
# same plugin: projects that used Bitch-Slap open in Easy Verb, sounding the same.
add_easy_plugin(BitchSlap
    NAME        "Easy Verb"
    CODE        Ezbs
    VERSION     2.1.0
    BUNDLE_ID   com.homestudio.bitchslap
    CATEGORIES  Fx Reverb
    SOURCES     Effects/GatedReverb.h
                Effects/NaturalReverb.h
                Effects/VerbEngine.h
                Plugins/BitchSlap/Presets.h
                Plugins/BitchSlap/PluginProcessor.h
                Plugins/BitchSlap/PluginProcessor.cpp
                Plugins/BitchSlap/PluginEditor.h
                Plugins/BitchSlap/PluginEditor.cpp)
target_link_libraries(BitchSlap PRIVATE pffft)

add_easy_plugin(EasyClip
    NAME        "Easy Clip"
    CODE        Ezcl
    VERSION     1.1.1
    BUNDLE_ID   com.homestudio.easyclip
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/Clipper.h
                Plugins/EasyClip/Presets.h
                Plugins/EasyClip/PluginProcessor.h
                Plugins/EasyClip/PluginProcessor.cpp
                Plugins/EasyClip/PluginEditor.h
                Plugins/EasyClip/PluginEditor.cpp)
target_link_libraries(EasyClip PRIVATE juce::juce_dsp)   # (oversampling)

add_easy_plugin(EasyAmp
    NAME        "Easy Amp"
    CODE        Ezam
    VERSION     1.1.2
    BUNDLE_ID   com.homestudio.easyamp
    CATEGORIES  Fx Distortion
    SOURCES     Effects/ValveAmp.h
                Plugins/EasyAmp/Presets.h
                Plugins/EasyAmp/PluginProcessor.h
                Plugins/EasyAmp/PluginProcessor.cpp
                Plugins/EasyAmp/PluginEditor.h
                Plugins/EasyAmp/PluginEditor.cpp)
target_link_libraries(EasyAmp PRIVATE juce::juce_dsp)   # (oversampling)

add_easy_plugin(EasyTape
    NAME        "Easy Tape"
    CODE        Eztp
    VERSION     1.1.1
    BUNDLE_ID   com.homestudio.easytape
    CATEGORIES  Fx Distortion
    SOURCES     Effects/TapeMachine.h
                Plugins/EasyTape/Presets.h
                Plugins/EasyTape/PluginProcessor.h
                Plugins/EasyTape/PluginProcessor.cpp
                Plugins/EasyTape/PluginEditor.h
                Plugins/EasyTape/PluginEditor.cpp)
target_link_libraries(EasyTape PRIVATE juce::juce_dsp)   # (oversampling)

add_easy_plugin(EasyDelay
    NAME        "Easy Delay"
    CODE        Ezdl
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easydelay
    CATEGORIES  Fx Delay
    SOURCES     Effects/StereoDelay.h
                Plugins/EasyDelay/Presets.h
                Plugins/EasyDelay/PluginProcessor.h
                Plugins/EasyDelay/PluginProcessor.cpp
                Plugins/EasyDelay/PluginEditor.h
                Plugins/EasyDelay/PluginEditor.cpp)

add_easy_plugin(EasyTremolo
    NAME        "Easy Tremolo"
    CODE        Eztm
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easytremolo
    CATEGORIES  Fx Modulation
    SOURCES     Effects/Tremolo.h
                Plugins/EasyTremolo/Presets.h
                Plugins/EasyTremolo/PluginProcessor.h
                Plugins/EasyTremolo/PluginProcessor.cpp
                Plugins/EasyTremolo/PluginEditor.h
                Plugins/EasyTremolo/PluginEditor.cpp)

add_easy_plugin(EasyWah
    NAME        "Easy Wah"
    CODE        Ezwh
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easywah
    CATEGORIES  Fx Filter
    SOURCES     Effects/AutoWah.h
                Plugins/EasyWah/Presets.h
                Plugins/EasyWah/PluginProcessor.h
                Plugins/EasyWah/PluginProcessor.cpp
                Plugins/EasyWah/PluginEditor.h
                Plugins/EasyWah/PluginEditor.cpp)

add_easy_plugin(EasyFlange
    NAME        "Easy Flange"
    CODE        Ezfl
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easyflange
    CATEGORIES  Fx Modulation
    SOURCES     Effects/Flanger.h
                Plugins/EasyFlange/Presets.h
                Plugins/EasyFlange/PluginProcessor.h
                Plugins/EasyFlange/PluginProcessor.cpp
                Plugins/EasyFlange/PluginEditor.h
                Plugins/EasyFlange/PluginEditor.cpp)

add_easy_plugin(EasyFilter
    NAME        "Easy Filter"
    CODE        Ezft
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easyfilter
    CATEGORIES  Fx Filter
    SOURCES     Effects/ModFilter.h
                Plugins/EasyFilter/Presets.h
                Plugins/EasyFilter/PluginProcessor.h
                Plugins/EasyFilter/PluginProcessor.cpp
                Plugins/EasyFilter/PluginEditor.h
                Plugins/EasyFilter/PluginEditor.cpp)

add_easy_plugin(EasyLimiter
    NAME        "Easy Limiter"
    CODE        Ezlm
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easylimiter
    CATEGORIES  Fx Dynamics
    SOURCES     Effects/TruePeakLimiter.h
                Plugins/EasyLimiter/Presets.h
                Plugins/EasyLimiter/PluginProcessor.h
                Plugins/EasyLimiter/PluginProcessor.cpp
                Plugins/EasyLimiter/PluginEditor.h
                Plugins/EasyLimiter/PluginEditor.cpp)

add_easy_plugin(EasyMaster
    NAME        "Easy Master"
    CODE        Ezms
    VERSION     1.9.0
    BUNDLE_ID   com.homestudio.easymaster
    CATEGORIES  Fx Dynamics Mastering
    SOURCES     Effects/Compressor.h
                Effects/TruePeakLimiter.h
                Effects/LoudnessMeter.h
                Effects/ResonanceTamer.h
                Effects/MasteringEQ.h
                Effects/MultibandCompressor.h
                Effects/TransientShaper.h
                Effects/StereoWidth.h
                Effects/ReferenceTrack.h
                Effects/Dither.h
                Effects/Inflator.h
                Effects/PultecEQ.h
                Effects/VariMu.h
                Plugins/EasyMaster/Presets.h
                Plugins/EasyMaster/PluginProcessor.h
                Plugins/EasyMaster/PluginProcessor.cpp
                Plugins/EasyMaster/PluginEditor.h
                Plugins/EasyMaster/PluginEditor.cpp
                Plugins/EasyMaster/MasterLook.h
                Plugins/EasyMaster/MasterLook.cpp
                Plugins/EasyMaster/MasterConsole.h
                Plugins/EasyMaster/MasterConsole.cpp
                Plugins/EasyMaster/MasterHints.h
                Plugins/EasyStrip/HoloLook.h
                Plugins/EasyStrip/HoloLook.cpp
                Plugins/EasyStrip/HoloControls.h
                Plugins/EasyStrip/HoloControls.cpp
                Plugins/EasyStrip/StripSettings.h
                Plugins/EasyStrip/StripSettings.cpp)

target_link_libraries(EasyMaster PRIVATE pffft juce::juce_dsp)   # (INFLATE's oversampling)
target_include_directories(EasyMaster PRIVATE Plugins/EasyStrip)

add_easy_plugin(EasyUnbleed
    NAME        "Easy Unbleed"
    CODE        Ezub
    VERSION     1.1.0
    BUNDLE_ID   com.homestudio.easyunbleed
    CATEGORIES  Fx Restoration
    SOURCES     Effects/SpectralUnbleed.h
                Plugins/EasyUnbleed/Presets.h
                Plugins/EasyUnbleed/PluginProcessor.h
                Plugins/EasyUnbleed/PluginProcessor.cpp
                Plugins/EasyUnbleed/PluginEditor.h
                Plugins/EasyUnbleed/PluginEditor.cpp)
target_link_libraries(EasyUnbleed PRIVATE pffft)

add_easy_plugin(EasyEQ
    NAME        "Easy EQ"
    CODE        Ezeq
    VERSION     1.3.0
    BUNDLE_ID   com.homestudio.easyeq
    CATEGORIES  Fx EQ
    SOURCES     Effects/Equalizer.h
                Effects/LinearPhaseEQ.h
                Plugins/EasyEQ/Presets.h
                Plugins/EasyEQ/PluginProcessor.h
                Plugins/EasyEQ/PluginProcessor.cpp
                Plugins/EasyEQ/PluginEditor.h
                Plugins/EasyEQ/PluginEditor.cpp)
target_link_libraries(EasyEQ PRIVATE juce::juce_dsp)   # (MASTER's convolution, the analyser's FFT)

# ---- The Easy Strip: every plugin above, in one channel strip ---------------
# (It builds each plugin's own code in as a module, so they sound identical.)
set(STRIP_MODULES EasyGate EasyAmp EasyEQ EasyDS EasyComp EasyTransient BitchSlap EasyClip EasyTape EasyDelay EasyTremolo EasyWah EasyFlange EasyFilter EasyLimiter)
set(STRIP_MODULE_SOURCES)
foreach(module ${STRIP_MODULES})
    list(APPEND STRIP_MODULE_SOURCES
        Plugins/${module}/PluginProcessor.cpp
        Plugins/${module}/PluginEditor.cpp)
endforeach()

add_easy_plugin(EasyStrip
    NAME        "Easy Strip"
    CODE        Ezst
    VERSION     0.18.1
    BUNDLE_ID   com.homestudio.easystrip
    CATEGORIES  Fx
    SOURCES     Effects/LoudnessMeter.h
                Effects/GainStager.h
                Effects/ConsoleColour.h
                Shared/MixNetwork.h
                Plugins/EasyStrip/PluginProcessor.h
                Plugins/EasyStrip/PluginProcessor.cpp
                Plugins/EasyStrip/PluginEditor.h
                Plugins/EasyStrip/PluginEditor.cpp
                Plugins/EasyStrip/StripPresets.h
                Plugins/EasyStrip/StripSettings.h
                Plugins/EasyStrip/StripSettings.cpp
                Plugins/EasyStrip/HoloLook.h
                Plugins/EasyStrip/HoloLook.cpp
                Plugins/EasyStrip/HoloControls.h
                Plugins/EasyStrip/HoloControls.cpp
                Plugins/EasyStrip/HoloScreen.h
                Plugins/EasyStrip/HoloScreen.cpp
                Plugins/EasyStrip/HoloView.h
                Plugins/EasyStrip/HoloView.cpp
                Plugins/EasyStrip/HoloSlabs.h
                Plugins/EasyStrip/HoloSlabs.cpp
                ${STRIP_MODULE_SOURCES})
target_compile_definitions(EasyStrip PRIVATE EASY_STRIP_MODULE=1)

# The HOLOGRAM look's fonts, built into the plugin (free fonts - see ThirdParty/Fonts)
juce_add_binary_data(StripFonts
    HEADER_NAME StripFonts.h
    NAMESPACE   StripFonts
    SOURCES     ThirdParty/Fonts/BarlowCondensed-Medium.ttf
                ThirdParty/Fonts/BarlowCondensed-SemiBold.ttf
                ThirdParty/Fonts/BarlowCondensed-Bold.ttf
                ThirdParty/Fonts/Orbitron-Bold.ttf)
set_target_properties(StripFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(EasyStrip PRIVATE juce::juce_dsp pffft StripFonts)
target_link_libraries(EasyMaster PRIVATE StripFonts)   # (Easy Master's HOLOGRAM skin uses the same fonts)

# ---- The HOLOGRAM look for the single plugins --------------------------------
# Each plugin shows the same panel the Easy Strip shows for it (and its page of
# the strip's big screen). HOLO_ONLY_MODULE builds just that module's parts, so
# a plugin doesn't need the others' code. (CLASSIC stays a choice in SETUP.)
set(HOLO_SOLO_SOURCES
    Plugins/EasyStrip/StripSettings.h
    Plugins/EasyStrip/StripSettings.cpp
    Plugins/EasyStrip/HoloHost.h
    Plugins/EasyStrip/HoloLook.h
    Plugins/EasyStrip/HoloLook.cpp
    Plugins/EasyStrip/HoloControls.h
    Plugins/EasyStrip/HoloControls.cpp
    Plugins/EasyStrip/HoloScreen.h
    Plugins/EasyStrip/HoloScreen.cpp
    Plugins/EasyStrip/HoloSlabs.h
    Plugins/EasyStrip/HoloSlabs.cpp
    Plugins/EasyStrip/HoloSolo.h
    Plugins/EasyStrip/HoloSolo.cpp
    Plugins/EasyStrip/HoloUnbleed.cpp)

function(add_holo_look target moduleIndex)
    target_sources(${target} PRIVATE ${HOLO_SOLO_SOURCES})
    target_include_directories(${target} PRIVATE Plugins/EasyStrip)
    target_compile_definitions(${target} PRIVATE EASY_HOLO_SOLO=1 HOLO_ONLY_MODULE=${moduleIndex})
    target_link_libraries(${target} PRIVATE juce::juce_dsp pffft StripFonts)
endfunction()

# (the numbers are the strip's module numbers: StripModules in Plugins/EasyStrip/PluginProcessor.h)
add_holo_look(EasyGate 0)
add_holo_look(EasyAmp 1)
add_holo_look(EasyEQ 2)
add_holo_look(EasyDS 3)
add_holo_look(EasyComp 4)
add_holo_look(EasyTransient 5)
add_holo_look(BitchSlap 6)
add_holo_look(EasyClip 7)
add_holo_look(EasyTape 8)
add_holo_look(EasyDelay 9)
add_holo_look(EasyTremolo 10)
add_holo_look(EasyWah 11)
add_holo_look(EasyFlange 12)
add_holo_look(EasyFilter 13)
add_holo_look(EasyLimiter 14)
add_holo_look(EasyUnbleed 15)   # (not in the strip: its own panel, HoloUnbleed.cpp)

# ---- Aardvark Kit: the modelled drum kit, an instrument ---------------------
# (an Easy Strip on each group: the strip's own sources, built in the same way)
set(KIT_STRIP_SOURCES
    Effects/LoudnessMeter.h Effects/GainStager.h Effects/ConsoleColour.h Shared/MixNetwork.h
    Plugins/EasyStrip/PluginProcessor.h Plugins/EasyStrip/PluginProcessor.cpp
    Plugins/EasyStrip/PluginEditor.h Plugins/EasyStrip/PluginEditor.cpp
    Plugins/EasyStrip/StripPresets.h Plugins/EasyStrip/StripSettings.h Plugins/EasyStrip/StripSettings.cpp
    Plugins/EasyStrip/HoloLook.h Plugins/EasyStrip/HoloLook.cpp Plugins/EasyStrip/HoloControls.h Plugins/EasyStrip/HoloControls.cpp
    Plugins/EasyStrip/HoloScreen.h Plugins/EasyStrip/HoloScreen.cpp Plugins/EasyStrip/HoloView.h Plugins/EasyStrip/HoloView.cpp
    Plugins/EasyStrip/HoloSlabs.h Plugins/EasyStrip/HoloSlabs.cpp
    ${STRIP_MODULE_SOURCES})
add_easy_plugin(AardvarkKit
    INSTRUMENT
    NAME        "Aardvark Kit"
    CODE        Akit
    VERSION     0.6.2
    BUNDLE_ID   com.homestudio.aardvarkkit
    CATEGORIES  Instrument Drum
    SOURCES     Effects/Kit/KitEngine.h
                Effects/Kit/CymEngine.h
                Effects/Kit/OhEngine.h
                Plugins/AardvarkKit/PluginProcessor.h
                Plugins/AardvarkKit/PluginProcessor.cpp
                Plugins/AardvarkKit/PluginEditor.h
                Plugins/AardvarkKit/PluginEditor.cpp
                ${KIT_STRIP_SOURCES})

juce_add_binary_data(KitData
    HEADER_NAME KitData.h
    NAMESPACE   KitData
    SOURCES     Plugins/AardvarkKit/Data/kitdata.txt
                Plugins/AardvarkKit/Data/cymdata.txt
                Plugins/AardvarkKit/Data/ohdata.txt
                Plugins/AardvarkKit/Data/ohir.bin)
set_target_properties(KitData PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(AardvarkKit PRIVATE KitData pffft juce::juce_dsp StripFonts)
target_compile_definitions(AardvarkKit PRIVATE EASY_STRIP_MODULE=1 EASY_STRIP_INSIDE_KIT=1)
target_include_directories(AardvarkKit PRIVATE Plugins/EasyStrip)
# (0.5.4: no /arch:AVX any more - with the Easy Strip code built inside the kit, the user's i7-2600K crashed in the
#  first strip's desk set-up - plain arithmetic - while the standalone Easy Strip, built without it, runs fine)

# ---- DevTools: a tiny VST3 host for crash hunting (off unless asked for) ----
option(EASY_DEVHOST "Build the plugin load test host" OFF)
if(EASY_DEVHOST)
    juce_add_console_app(PluginLoadTest)
    target_sources(PluginLoadTest PRIVATE DevTools/PluginLoadTest/main.cpp)
    target_compile_definitions(PluginLoadTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PluginLoadTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()
