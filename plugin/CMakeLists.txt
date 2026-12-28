# The Freaks Beat plugin wrapper: what Logic sees (an AU MIDI effect, type aumi), the controls and the panel.
# The counter, the rings, the inputs and the notes live in ../engine.
#
# The identifiers below were chosen once, for the first build (0.1.0), and must never change (Logic finds saved projects'
# plugins by them). Plugin code Frbt: not used by any other particledots plugin (checked in the repos, 2026-12-27).

juce_add_plugin(FreaksBeat
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.freaksbeat
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Frbt
    FORMATS                     AU VST3
    PRODUCT_NAME                "FreaksBeat"
    PLUGIN_NAME                 "${FBT_DISPLAY_NAME}"
    DESCRIPTION                 "Sixteen gates from the beating of two clocks (inspired by the Nonlinearcircuits Beat Freqs; not affiliated)"
    IS_SYNTH                    FALSE
    IS_MIDI_EFFECT              TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx
    AU_MAIN_TYPE                kAudioUnitType_MIDIProcessor
)

target_sources(FreaksBeat PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(FreaksBeat PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(FreaksBeat
    PRIVATE
        fbt_engine
        FbtFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
