// Every control of Freaks Beat, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never change. Saved
// projects and automation refer to them. If something must be added one day, add it at the END with ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <freaks/Engine.h>

namespace FbtParams
{
    inline constexpr const char* source[2] = { "in1Source", "in2Source" };
    inline constexpr const char* clocking[2]  = { "in1Clock", "in2Clock" };
    inline constexpr const char* fine[2]   = { "in1Fine", "in2Fine" };
    inline constexpr const char* freeRate[2]   = { "in1Free", "in2Free" };
    inline constexpr const char* keys[2]   = { "in1Keys", "in2Keys" };
    inline constexpr const char* late      = "in2Late";
    inline constexpr const char* restart   = "restart";
    inline constexpr const char* fastest   = "fastest";
    inline constexpr const char* length    = "length";
    inline constexpr const char* scale     = "scale";
    inline constexpr const char* key       = "key";
    inline constexpr const char* lowest    = "lowest";
    inline constexpr const char* range     = "range";
    inline constexpr const char* on[4]       = { "ring1On", "ring2On", "ring3On", "ring4On" };
    inline constexpr const char* octave[4]   = { "ring1Octave", "ring2Octave", "ring3Octave", "ring4Octave" };
    inline constexpr const char* velocity[4] = { "ring1Velocity", "ring2Velocity", "ring3Velocity", "ring4Velocity" };
    inline constexpr const char* channel[4]  = { "ring1Channel", "ring2Channel", "ring3Channel", "ring4Channel" };
    inline constexpr const char* gate[16]    = { "ring1Gate1", "ring1Gate2", "ring1Gate3", "ring1Gate4", "ring2Gate1", "ring2Gate2", "ring2Gate3", "ring2Gate4",
                                                 "ring3Gate1", "ring3Gate2", "ring3Gate3", "ring3Gate4", "ring4Gate1", "ring4Gate2", "ring4Gate3", "ring4Gate4" };
    inline constexpr const char* preset    = "preset";

    inline constexpr int kNumControls = 51;
    inline constexpr int kLowestFrom = 12, kLowestTo = 72;            // C-1 to C4

    extern const juce::StringArray sourceNames, clockNames, keysNames, restartNames, fastestNames, lengthNames, keyNames, rangeNames, presetNames;
    juce::StringArray scaleNames();                                   // the 28 scales; Chromatic, the last, is the off position

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Reads every control the engine uses, without looking anything up by name while audio runs.
    class Reader
    {
    public:
        explicit Reader (juce::AudioProcessorValueTreeState&);
        freaks::Settings read() const;
    private:
        enum { iSource, iClock = iSource + 2, iFine = iClock + 2, iFree = iFine + 2, iKeys = iFree + 2, iLate = iKeys + 2, iRestart, iFastest, iLength,
               iScale, iKey, iLowest, iRange, iOn, iOctave = iOn + 4, iVelocity = iOctave + 4, iChannel = iVelocity + 4, iGate = iChannel + 4, kNum = iGate + 16 };
        int get (int i) const { return juce::roundToInt (v[i]->load()); }
        bool is (int i) const { return v[i]->load() >= 0.5f; }
        std::atomic<float>* v[kNum] {};
    };

    // Moves the controls to these settings (a preset). A control that already has its value is not touched.
    void write (juce::AudioProcessorValueTreeState&, const freaks::Settings&);

    juce::String noteName (int pitch);      // "C2" = 48, as Logic writes it
    juce::String fineText (int hundredths); // "+0.23%"
    juce::String freeText (int step);       // "8.00 Hz"
}
