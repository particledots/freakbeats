#include "Parameters.h"
#include <freaks/Presets.h>
#include <freaks/Scales.h>

namespace FbtParams
{
const juce::StringArray sourceNames   { "Tempo clock", "Free rate", "Keys" };
const juce::StringArray clockNames    { "4 bars", "2 bars", "1 bar", "1/2 dotted", "1/2", "1/2T", "1/4 dotted", "1/4", "1/4T", "1/8 dotted", "1/8", "1/8T",
                                        "1/16 dotted", "1/16", "1/16T", "1/32", "1/32T" };
const juce::StringArray keysNames     { "True pitch", "1 octave down", "2 octaves down", "3 octaves down", "4 octaves down", "5 octaves down", "6 octaves down",
                                        "7 octaves down", "8 octaves down" };
const juce::StringArray restartNames  { "Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" };
const juce::StringArray fastestNames  { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
const juce::StringArray lengthNames   { "As the gate", "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "Until the next" };
const juce::StringArray keyNames      { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const juce::StringArray rangeNames    { "1 octave", "2 octaves", "3 octaves", "4 octaves", "5 octaves", "6 octaves" };
const juce::StringArray presetNames   { "Init", "Clock Shop", "Slow Drift", "One Light", "Carousel", "Low Wheel", "Half Asleep", "Diagonals", "Bursts",
                                        "Beating Pair", "Night Radio", "Hold a Note", "Dotted Orbit" };

juce::StringArray scaleNames()
{
    juce::StringArray a;
    for (const auto& s : freaks::scales::kScales) a.add (s.name);
    return a;
}
juce::String noteName (int pitch) { return juce::MidiMessage::getMidiNoteName (pitch, true, true, 3); }

juce::String fineText (int h)
{
    const int a = std::abs (h);
    return (h > 0 ? "+" : (h < 0 ? "-" : "")) + juce::String (a / 100) + "." + juce::String (a % 100).paddedLeft ('0', 2) + "%";
}
juce::String freeText (int step)
{
    const auto v = (int) freaks::freeTenthMilliHz (step);          // tenths of a thousandth of a hertz
    const int digits = v < 1000 ? 4 : (v < 10000 ? 3 : (v < 100000 ? 2 : (v < 1000000 ? 1 : 0)));
    int unit = 1;
    for (int i = 4 - digits; i > 0; --i) unit *= 10;
    int whole = 1;
    for (int i = digits; i > 0; --i) whole *= 10;
    const int n = v / unit;
    return digits == 0 ? juce::String (n) + " Hz" : juce::String (n / whole) + "." + juce::String (n % whole).paddedLeft ('0', digits) + " Hz";
}

using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
using Text = std::function<juce::String (int, int)>;
using Value = std::function<int (const juce::String&)>;

static void addChoice (Layout& l, const juce::String& id, const juce::String& name, const juce::StringArray& items, int def)
{
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
}
static void addBool (Layout& l, const juce::String& id, const juce::String& name, bool def)
{
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
}
static void addInt (Layout& l, const juce::String& id, const juce::String& name, int lo, int hi, int def, const juce::String& unit = {})
{
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id, 1 }, name, lo, hi, def,
                                                      juce::AudioParameterIntAttributes().withLabel (unit)));
}
// A whole number shown as something else (a note, a percentage, a frequency), in Logic's automation too.
static void addShown (Layout& l, const juce::String& id, const juce::String& name, int lo, int hi, int def, Text text, Value value)
{
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id, 1 }, name, lo, hi, def,
                                                      juce::AudioParameterIntAttributes().withStringFromValueFunction (std::move (text)).withValueFromStringFunction (std::move (value))));
}

Layout createLayout()
{
    const freaks::Settings d;
    Layout l;
    for (int i = 0; i < 2; ++i)
    {
        const juce::String in = "IN " + juce::String (i + 1) + " ";
        addChoice (l, source[i], in + "source", sourceNames, d.source[i]);
        addChoice (l, clocking[i], in + "clock", clockNames, d.clock[i]);
        addShown (l, fine[i], in + "fine", -freaks::kMaxFine, freaks::kMaxFine, d.fine[i], [] (int v, int) { return fineText (v); },
                  [] (const juce::String& t) { return juce::jlimit (-freaks::kMaxFine, freaks::kMaxFine, juce::roundToInt (t.trim().getDoubleValue() * 100.0)); });
        addShown (l, freeRate[i], in + "free rate", 0, freaks::kFreeSteps - 1, d.free[i], [] (int v, int) { return freeText (v); },
                  [] (const juce::String& t) { return freaks::freeStepFor (t.trim().getDoubleValue()); });
        addChoice (l, keys[i], in + "keys", keysNames, d.down[i]);
    }
    addInt (l, late, "IN 2 starts late", 0, freaks::kMaxLate, d.late, "%");
    addChoice (l, restart, "Restart", restartNames, d.restart);
    addChoice (l, fastest, "Fastest", fastestNames, d.fastest);
    addChoice (l, length, "Length", lengthNames, d.length);
    addChoice (l, scale, "Scale", scaleNames(), d.scale);
    addChoice (l, key, "Key", keyNames, d.key);
    addShown (l, lowest, "Lowest note", kLowestFrom, kLowestTo, d.lowest, [] (int v, int) { return noteName (v); }, [] (const juce::String& t)
    {
        for (int i = kLowestFrom; i <= kLowestTo; ++i) if (noteName (i).equalsIgnoreCase (t.trim())) return i;
        return juce::jlimit (kLowestFrom, kLowestTo, t.getIntValue());
    });
    addChoice (l, range, "Range", rangeNames, d.range - 1);
    auto ring = [] (int i, const char* what) { return "Ring " + juce::String (i + 1) + " " + what; };
    for (int i = 0; i < 4; ++i) addBool (l, on[i], ring (i, "on"), d.on[i]);
    for (int i = 0; i < 4; ++i) addInt (l, octave[i], ring (i, "octave"), -3, 3, d.octave[i]);
    for (int i = 0; i < 4; ++i) addInt (l, velocity[i], ring (i, "velocity"), 1, 127, d.velocity[i]);
    for (int i = 0; i < 4; ++i) addInt (l, channel[i], ring (i, "channel"), 1, 16, d.channel[i]);
    for (int i = 0; i < 16; ++i) addInt (l, gate[i], ring (i / 4, "gate ") + juce::String (i % 4 + 1) + " note", 1, freaks::kGatePlaces, d.gate[i]);
    // "Meta": it moves other controls. Apple's validator insists that such a control says so.
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { preset, 1 }, "Preset", presetNames, 0,
                                                         juce::AudioParameterChoiceAttributes().withMeta (true)));
    return l;
}

Reader::Reader (juce::AudioProcessorValueTreeState& a)
{
    auto at = [&] (int i, const juce::String& id) { v[i] = a.getRawParameterValue (id); jassert (v[i] != nullptr); };
    for (int i = 0; i < 2; ++i) { at (iSource + i, source[i]); at (iClock + i, clocking[i]); at (iFine + i, fine[i]); at (iFree + i, freeRate[i]); at (iKeys + i, keys[i]); }
    at (iLate, late); at (iRestart, restart); at (iFastest, fastest); at (iLength, length); at (iScale, scale); at (iKey, key); at (iLowest, lowest); at (iRange, range);
    for (int i = 0; i < 4; ++i) { at (iOn + i, on[i]); at (iOctave + i, octave[i]); at (iVelocity + i, velocity[i]); at (iChannel + i, channel[i]); }
    for (int i = 0; i < 16; ++i) at (iGate + i, gate[i]);
}

freaks::Settings Reader::read() const
{
    freaks::Settings s;
    for (int i = 0; i < 2; ++i) { s.source[i] = get (iSource + i); s.clock[i] = get (iClock + i); s.fine[i] = get (iFine + i); s.free[i] = get (iFree + i); s.down[i] = get (iKeys + i); }
    s.late = get (iLate); s.restart = get (iRestart); s.fastest = get (iFastest); s.length = get (iLength);
    s.scale = get (iScale); s.key = get (iKey); s.lowest = get (iLowest); s.range = get (iRange) + 1;
    for (int i = 0; i < 4; ++i) { s.on[i] = is (iOn + i); s.octave[i] = get (iOctave + i); s.velocity[i] = get (iVelocity + i); s.channel[i] = get (iChannel + i); }
    for (int i = 0; i < 16; ++i) s.gate[i] = get (iGate + i);
    return s;
}

void write (juce::AudioProcessorValueTreeState& a, const freaks::Settings& s)
{
    auto move = [&a] (const juce::String& id, int value)
    {
        auto* p = a.getParameter (id);
        if (p == nullptr || juce::roundToInt (p->convertFrom0to1 (p->getValue())) == value) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
        p->endChangeGesture();
    };
    for (int i = 0; i < 2; ++i) { move (source[i], s.source[i]); move (clocking[i], s.clock[i]); move (fine[i], s.fine[i]); move (freeRate[i], s.free[i]); move (keys[i], s.down[i]); }
    move (late, s.late); move (restart, s.restart); move (fastest, s.fastest); move (length, s.length);
    move (scale, s.scale); move (key, s.key); move (lowest, s.lowest); move (range, s.range - 1);
    for (int i = 0; i < 4; ++i) { move (on[i], s.on[i] ? 1 : 0); move (octave[i], s.octave[i]); move (velocity[i], s.velocity[i]); move (channel[i], s.channel[i]); }
    for (int i = 0; i < 16; ++i) move (gate[i], s.gate[i]);
}
}
