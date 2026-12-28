// FreaksCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any check fails.
// Built like Quids Axonanon's check.
//
//   1. The control list is exactly what each earlier version shipped (golden/layout-<version>.txt).
//   2. Projects saved by each earlier version load unchanged.
//   3. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail, 51 controls.
//   4. The MIDI path: first load makes notes on Play; keys pass unless an input uses them, everything else always. Every control is
//      heard. The presets: each loads what it should and leaves Scale, Key and the channels alone; opening a project never loads one.
//   5. Heavy automation of every control, Stop, reset, bypass, a pause in Logic's calls: no note is left on.
//   6. The panel at five zooms: the title inside its ornaments (in the drawn pixels), every text fits and none touches
//      another or a control, no controls overlap, every menu entry fits, every control moves only its own parameter, controls
//      that do nothing are dimmed, the lights are where the module has them.
//   7. The panel shows what the plugin does: lights, gates, the count, which input is faster, the notes allowed, the place.
//   8. The fixed artwork is a stored picture; the live update is much lighter than drawing the whole panel; nothing is
//      redrawn when nothing changed.
//   --write-golden writes this version's golden files; --snapshot <folder> writes pictures of the panel.

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Parameters.h"
#include <freaks/Presets.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <vector>

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

using namespace FbtParams;
static const char* const kVersions[] = { "0.1.0" };   // every version that shipped a golden list and state

static std::vector<juce::RangedAudioParameter*> allParams (FbtProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base)) v.push_back (p);
    return v;
}
static juce::RangedAudioParameter* P (FbtProcessor& proc, const juce::String& id) { return proc.getValueTreeState().getParameter (id); }
static float realOf (FbtProcessor& proc, const juce::String& id) { return P (proc, id)->convertFrom0to1 (P (proc, id)->getValue()); }
static void setReal (FbtProcessor& proc, const juce::String& id, float v) { P (proc, id)->setValueNotifyingHost (P (proc, id)->convertTo0to1 (v)); }

struct Out { int pos; juce::MidiMessage m; };

// The plugin with a play head we can start, stop and move.
struct Runner final : juce::AudioPlayHead
{
    FbtProcessor proc;
    bool playing = false, looping = false;
    double ppq = 0.0, bpm = 120.0, sr = 48000.0, now = 0.0, loopStart = 0.0, loopEnd = 4.0;
    int beats = 4, unit = 4;
    std::map<std::pair<int, int>, bool> on;                     // what a synth has on
    std::vector<Out> last;

    Runner()
    {
        proc.clock = [this] { return now; };
        proc.setPlayHead (this);
        proc.setRateAndBufferSizeDetails (sr, 512);
        proc.prepareToPlay (sr, 512);
    }
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying (playing);
        i.setPpqPosition (ppq);
        i.setBpm (bpm);
        i.setTimeSignature (TimeSignature { beats, unit });
        i.setIsLooping (looping);
        i.setLoopPoints (LoopPoints { loopStart, loopEnd });
        return i;
    }
    std::vector<Out>& block (juce::MidiBuffer midi = {}, int n = 512, bool bypassed = false)
    {
        juce::AudioBuffer<float> audio (0, n);
        if (bypassed) proc.processBlockBypassed (audio, midi); else proc.processBlock (audio, midi);
        last.clear();
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            last.push_back ({ meta.samplePosition, m });
            if (m.isNoteOn()) on[{ m.getChannel(), m.getNoteNumber() }] = true;
            if (m.isNoteOff()) on[{ m.getChannel(), m.getNoteNumber() }] = false;
            if (m.isAllNotesOff()) for (auto& k : on) if (k.first.first == m.getChannel()) k.second = false;
        }
        now += 1000.0 * n / sr;
        if (playing) { ppq += n * bpm / 60.0 / sr; if (looping && ppq >= loopEnd) ppq -= loopEnd - loopStart; }
        return last;
    }
    int notesOn() const { int n = 0; for (auto& k : on) n += k.second ? 1 : 0; return n; }
    void playTo (double q) { playing = true; while (ppq < q) block(); }
};
static juce::MidiBuffer one (const juce::MidiMessage& m, int pos = 0) { juce::MidiBuffer b; b.addEvent (m, pos); return b; }

// ------------------------------------------------------------------------------------------------ 1, 2. control list, old projects

static juce::StringArray dumpLayout (FbtProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 3) << ".." << juce::String (r.end, 3) << " step " << juce::String (r.interval, 3)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 3);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

// The value every control gets in a golden project: away from its default. Never change this for a shipped version.
static float goldenValue (juce::RangedAudioParameter* p, int i, const juce::String& version)
{
    const int n = juce::jmin (p->getNumSteps(), 1000);
    int k = version == "0.1.0" ? (i * 7 + 3) % n : (i * 5 + 2) % n;
    float v = (float) k / (float) (n - 1);
    if (std::abs (v - p->getDefaultValue()) < 1.0e-3f) v = (float) ((k + 1) % n) / (float) (n - 1);
    return p->convertTo0to1 (p->convertFrom0to1 (v));
}

static void testControlList (const juce::File& dir, bool write)
{
    FbtProcessor proc;
    const auto now = dumpLayout (proc);
    if (write)
    {   // writes the golden files of THIS version only, and never overwrites a version that already shipped
        const juce::String version (JucePlugin_VersionString);
        const auto golden = dir.getChildFile ("layout-" + version + ".txt"), state = dir.getChildFile ("state-" + version + ".xml");
        if (golden.existsAsFile() || state.existsAsFile()) { std::printf ("golden files for %s already exist: not touched\n", version.toRawUTF8()); return; }
        golden.replaceWithText (now.joinIntoString ("\n") + "\n", false, false, "\n");
        auto params = allParams (proc);
        // the preset first: it moves other controls, which then get their own values
        for (int i = (int) params.size(); --i >= 0;) params[(size_t) i]->setValueNotifyingHost (goldenValue (params[(size_t) i], i, version));
        proc.setZoom (3);
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        state.replaceWithText (juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize())->toString(), false, false, "\n");
        std::printf ("wrote %s (%d controls) and %s\n", golden.getFileName().toRawUTF8(), now.size(), state.getFileName().toRawUTF8());
        return;
    }
    for (const char* version : kVersions)
    {
        juce::StringArray old;
        old.addLines (dir.getChildFile (juce::String ("layout-") + version + ".txt").loadFileAsString());
        old.removeEmptyStrings();
        CHECK (old.size() >= kNumControls && now.size() >= old.size(), "%s shipped %d controls, now %d", version, old.size(), now.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, version, old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%d of %d controls identical to %s", same, old.size(), version);
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, version);
    }
    for (int i = kNumControls; i < now.size(); ++i) CHECK (now[i].contains (" v2 "), "a control added after 0.1.0 must be version 2: %s", now[i].toRawUTF8());
}

static void testOldProjects (const juce::File& dir)
{
    for (const char* version : kVersions)
    {
        const auto xml = juce::parseXML (dir.getChildFile (juce::String ("state-") + version + ".xml"));
        CHECK (xml != nullptr, "golden state %s readable", version);
        if (xml == nullptr) continue;
        CHECK (xml->getStringAttribute ("pluginVersion") == version, "golden state is from %s", version);
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        Runner r;
        r.proc.setStateInformation (mb.getData(), (int) mb.getSize());
        auto params = allParams (r.proc);
        int same = 0;
        for (int i = 0; i < kNumControls; ++i)
        {
            auto* p = params[(size_t) i];
            const float want = goldenValue (p, i, version);
            if (std::abs (p->convertFrom0to1 (p->getValue()) - p->convertFrom0to1 (want)) < 0.01f) ++same;
            else std::printf ("  %s: %f, saved %f\n", p->paramID.toRawUTF8(), p->getValue(), want);
        }
        CHECK (same == kNumControls, "project saved by %s: %d of %d controls restored", version, same, kNumControls);
        CHECK (r.proc.getZoom() == 3, "its zoom too (%d)", r.proc.getZoom());
        juce::MemoryBlock again;
        r.proc.getStateInformation (again);
        FbtProcessor second;
        second.setStateInformation (again.getData(), (int) again.getSize());
        auto p2 = allParams (second);
        int same2 = 0;
        for (int i = 0; i < kNumControls; ++i) same2 += juce::approximatelyEqual (p2[(size_t) i]->convertFrom0to1 (p2[(size_t) i]->getValue()), params[(size_t) i]->convertFrom0to1 (params[(size_t) i]->getValue())) ? 1 : 0;
        CHECK (same2 == kNumControls, "save and reopen: %d of %d", same2, kNumControls);
        r.playTo (32.0); r.playing = false; r.block();
        CHECK (r.notesOn() == 0, "it plays and stops with nothing left on");
        std::printf ("old projects: %s restored (%d controls)\n", version, same);
    }
    FbtProcessor proc;
    const char junk[] = "not a saved state";
    proc.setStateInformation (junk, (int) sizeof (junk));
    for (auto* p : allParams (proc)) CHECK (juce::approximatelyEqual (p->getValue(), p->getDefaultValue()), "a junk state is ignored (%s)", p->paramID.toRawUTF8());
    // Every step of the finest controls survives Logic's 0 to 1 values and saving.
    int wrong = 0;
    for (int x = 0; x < freaks::kFreeSteps; x += 7)
    {
        FbtProcessor a, b;
        setReal (a, freeRate[0], (float) x); setReal (a, freeRate[1], (float) (freaks::kFreeSteps - 1 - x)); setReal (a, fine[0], (float) (x % 2001 - 1000)); setReal (a, fine[1], (float) (1000 - x % 2001));
        setReal (a, late, (float) (x % 100)); setReal (a, lowest, (float) (kLowestFrom + x % 61)); setReal (a, gate[x % 16], (float) (1 + x % freaks::kGatePlaces));
        juce::MemoryBlock mb; a.getStateInformation (mb); b.setStateInformation (mb.getData(), (int) mb.getSize());
        const auto t = b.getReader().read();
        wrong += t.free[0] != x || t.free[1] != freaks::kFreeSteps - 1 - x || t.fine[0] != x % 2001 - 1000 || t.fine[1] != 1000 - x % 2001 || t.late != x % 100 || t.lowest != kLowestFrom + x % 61 || t.gate[x % 16] != 1 + x % freaks::kGatePlaces ? 1 : 0;
    }
    CHECK (wrong == 0, "every rate, fine tuning and note survives saving (%d wrong)", wrong);
}

// ------------------------------------------------------------------------------------------------ 3. flags

static bool sameSettings (const freaks::Settings& a, const freaks::Settings& b)
{
    bool same = a.late == b.late && a.restart == b.restart && a.fastest == b.fastest && a.length == b.length && a.scale == b.scale && a.key == b.key && a.lowest == b.lowest && a.range == b.range;
    for (int i = 0; i < 2; ++i) same = same && a.source[i] == b.source[i] && a.clock[i] == b.clock[i] && a.fine[i] == b.fine[i] && a.free[i] == b.free[i] && a.down[i] == b.down[i];
    for (int i = 0; i < 4; ++i) same = same && a.on[i] == b.on[i] && a.octave[i] == b.octave[i] && a.velocity[i] == b.velocity[i] && a.channel[i] == b.channel[i];
    for (int i = 0; i < 16; ++i) same = same && a.gate[i] == b.gate[i];
    return same;
}

static void testFlags()
{
    FbtProcessor proc;
    CHECK (proc.isMidiEffect() && proc.acceptsMidi() && proc.producesMidi(), "MIDI effect, MIDI in and out");
    CHECK (proc.getBusCount (true) == 0 && proc.getBusCount (false) == 0, "no audio buses");
    CHECK (proc.getLatencySamples() == 0 && proc.getTailLengthSeconds() <= 0.0, "no latency, no tail");
    CHECK (proc.getName() == "Freaks Beat", "name: %s", proc.getName().toRawUTF8());
    CHECK ((int) allParams (proc).size() == kNumControls, "%d controls", (int) allParams (proc).size());
    std::map<juce::String, int> names;
    for (auto* p : allParams (proc)) { ++names[p->getName (100)]; CHECK (! p->paramID.containsAnyOf ("- ."), "plain id %s", p->paramID.toRawUTF8()); }
    CHECK ((int) names.size() == kNumControls, "every control has its own name");
    // Apple's validator fails a plugin whose control moves others without saying so ("meta"). Try every control.
    for (auto* p : allParams (proc))
    {
        FbtProcessor fresh;
        auto* own = P (fresh, p->paramID);
        int others = 0;
        for (float v : { 1.0f, 0.0f, 0.5f })
        {
            std::vector<float> before; for (auto* q : allParams (fresh)) before.push_back (q->getValue());
            own->setValueNotifyingHost (v);
            size_t i = 0; for (auto* q : allParams (fresh)) { others += q != own && ! juce::approximatelyEqual (q->getValue(), before[i]) ? 1 : 0; ++i; }
        }
        CHECK (others == 0 ? (! own->isMetaParameter() || p->paramID == preset) : own->isMetaParameter(), "%s moves %d other controls and is %sdeclared as a control that does", p->paramID.toRawUTF8(), others, own->isMetaParameter() ? "" : "not ");
    }
    // The controls' defaults are the engine's.
    CHECK (sameSettings (proc.getReader().read(), freaks::Settings()), "the defaults");
    auto* n1 = P (proc, lowest);
    int texts = 0;
    for (int i = kLowestFrom; i <= kLowestTo; ++i) texts += n1->getText (n1->convertTo0to1 ((float) i), 0) == noteName (i) && juce::roundToInt (n1->convertFrom0to1 (n1->getValueForText (noteName (i)))) == i ? 1 : 0;
    CHECK (texts == 61, "notes are shown and read by name (%d of 61)", texts);
    auto* f1 = P (proc, freeRate[0]); auto* e1 = P (proc, fine[0]);
    int badText = 0;
    for (int i = 0; i < freaks::kFreeSteps; ++i) badText += juce::roundToInt (f1->convertFrom0to1 (f1->getValueForText (freeText (i)))) != i || std::abs (freeText (i).getDoubleValue() * 10000.0 - (double) freaks::freeTenthMilliHz (i)) > 0.01;
    for (int i = -1000; i <= 1000; ++i) badText += juce::roundToInt (e1->convertFrom0to1 (e1->getValueForText (fineText (i)))) != i;
    CHECK (badText == 0 && freeText (0) == "0.0500 Hz" && freeText (2100) == "8.00 Hz" && freeText (freaks::kFreeSteps - 1) == "2000 Hz" && fineText (-7) == "-0.07%", "rates and fine tunings are shown and read back (%d wrong)", badText);
    CHECK (noteName (48) == "C2" && noteName (60) == "C3" && noteName (51) == "D#2", "Logic's note names");
}

// ------------------------------------------------------------------------------------------------ 4. the MIDI path

static void testMidiPath()
{
    {   // first load, stopped: silent. Play: four notes at once, on channels 1 to 4.
        Runner r;
        int n = 0;
        for (int i = 0; i < 50; ++i) n += (int) r.block().size();
        CHECK (n == 0, "nothing is sent before Play (%d)", n);
        r.playing = true;
        r.block();
        int notes_ = 0;
        for (auto& o : r.last) notes_ += o.m.isNoteOn() ? 1 : 0;
        CHECK (notes_ == 4, "first load: Play makes four notes at once (%d)", notes_);
        int ons[5] = {}, wrong = 0;
        while (r.ppq < 64.0) for (auto& o : r.block())
        {
            if (! o.m.isNoteOnOrOff() || o.m.getChannel() > 4) { ++wrong; continue; }
            if (o.m.isNoteOn()) { ++ons[o.m.getChannel()]; wrong += ((freaks::allowedNotes (5) >> (o.m.getNoteNumber() % 12)) & 1u) == 0; }
        }
        CHECK (ons[1] > 100 && ons[2] > 60 && ons[3] > 100 && ons[4] > 100 && wrong == 0, "and goes on: %d, %d, %d and %d notes in 16 bars, in key, nothing else (%d wrong)", ons[1], ons[2], ons[3], ons[4], wrong);
        r.playing = false; r.block();
        CHECK (r.notesOn() == 0, "Stop ends every note");
        std::printf ("first load: %d notes in 16 bars, four rings\n", ons[1] + ons[2] + ons[3] + ons[4]);
    }
    for (int src = 0; src < 4; ++src) for (int playing = 0; playing < 2; ++playing)
    {
        Runner r;
        setReal (r.proc, source[0], src == 3 ? 0.0f : (float) src); setReal (r.proc, source[1], src == 3 ? 2.0f : 0.0f);
        for (auto* id : on) setReal (r.proc, id, 0.0f);
        r.playing = playing != 0;
        r.block();
        const juce::uint8 sys[] = { 0x43, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        juce::MidiBuffer in;
        in.addEvent (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 77), 5);
        in.addEvent (juce::MidiMessage::controllerEvent (1, 1, 64), 5);
        in.addEvent (juce::MidiMessage::pitchWheel (2, 9000), 6);
        in.addEvent (juce::MidiMessage::createSysExMessage (sys, 10), 7);
        in.addEvent (juce::MidiMessage::channelPressureChange (1, 40), 8);
        in.addEvent (juce::MidiMessage::controllerEvent (9, 20, 3), 9);
        in.addEvent (juce::MidiMessage::programChange (1, 4), 400);
        in.addEvent (juce::MidiMessage::noteOff (3, 60), 500);
        std::vector<Out> want;
        const bool uses = src >= 2;
        for (const auto meta : in) { const auto m = meta.getMessage(); if (! uses || ! m.isNoteOnOrOff()) want.push_back ({ meta.samplePosition, m }); }
        const auto got = r.block (in);
        bool same = got.size() == want.size();
        for (size_t i = 0; same && i < got.size(); ++i)
            same = got[i].pos == want[i].pos && got[i].m.getRawDataSize() == want[i].m.getRawDataSize() && std::memcmp (got[i].m.getRawData(), want[i].m.getRawData(), (size_t) want[i].m.getRawDataSize()) == 0;
        CHECK (same, "keys %s, %s: messages pass byte for byte, at their place and in order (%d of %d)", uses ? "used" : "not used", playing ? "playing" : "stopped", (int) got.size(), (int) want.size());
    }
    {   // every control is heard (from settings where it can be)
        int silent = 0;
        FbtProcessor names;
        for (auto* np : allParams (names))
        {
            const auto id = np->paramID;
            Runner a, b;
            for (auto* r : { &a, &b })
                for (int i = 0; i < 2; ++i)
                {
                    if (id == freeRate[i]) setReal (r->proc, source[i], 1.0f);
                    if (id == keys[i]) setReal (r->proc, source[i], 2.0f);
                }
            auto* p = P (b.proc, id);
            p->setValueNotifyingHost (p->getValue() < 0.5f ? 1.0f : 0.0f);
            if (id == restart) setReal (b.proc, id, 1.0f);                                 // every bar, inside the 3.7 bars played
            if (id == fine[0] || id == fine[1]) setReal (b.proc, id, 300.0f);
            if (id == late) setReal (b.proc, id, 25.0f);
            a.playing = b.playing = true;
            bool same = true;
            for (int i = 0; i < 700 && same; ++i)
            {
                juce::MidiBuffer in;
                if (i % 40 == 20) in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 80), 3);
                if (i % 40 == 39) in.addEvent (juce::MidiMessage::noteOff (1, 60), 3);
                a.block (in); b.block (in);
                same = a.last.size() == b.last.size();
                for (size_t k = 0; same && k < a.last.size(); ++k) same = a.last[k].pos == b.last[k].pos && a.last[k].m.getDescription() == b.last[k].m.getDescription();
            }
            silent += same ? 1 : 0; CHECK (! same, "%s is heard", id.toRawUTF8());
        }
        std::printf ("controls: %d of %d heard\n", kNumControls - silent, kNumControls);
    }
}

static void testPresets()
{
    namespace presets = freaks::presets;
    CHECK (presetNames.size() == presets::kNum, "%d presets", presetNames.size());
    for (int i = 0; i < presets::kNum; ++i) CHECK (presetNames[i] == presets::kNames[i], "preset %d is %s in the menu and in the engine", i, presets::kNames[i]);
    juce::StringArray kept { scale, key };
    for (int i = 0; i < 4; ++i) kept.add (channel[i]);
    std::vector<std::vector<float>> all;
    for (int i = 0; i < presets::kNum; ++i)
    {
        FbtProcessor proc;
        proc.setZoom (3);
        std::map<juce::String, float> own;
        setReal (proc, preset, i == 0 ? 1.0f : 0.0f);
        for (auto* p : allParams (proc)) if (p->paramID != preset) { p->setValueNotifyingHost (goldenValue (p, 5, "0.1.0")); own[p->paramID] = p->getValue(); }
        const auto mine = proc.getReader().read();
        setReal (proc, preset, (float) i);
        std::vector<float> v;
        for (auto* p : allParams (proc))
        {
            if (kept.contains (p->paramID)) CHECK (juce::approximatelyEqual (p->getValue(), own[p->paramID]), "%s leaves %s alone", presets::kNames[i], p->paramID.toRawUTF8());
            else if (p->paramID != preset) v.push_back (p->getValue());
        }
        all.push_back (v);
        CHECK (juce::roundToInt (realOf (proc, preset)) == i && proc.getZoom() == 3, "the menu names it, the zoom stays");
        CHECK (sameSettings (proc.getReader().read(), presets::apply (i, mine)), "%s sets every control to exactly what the engine's preset says", presets::kNames[i]);
        // A change after loading survives saving and reopening: opening never loads the preset, in a fresh plugin or over another preset.
        setReal (proc, velocity[0], 11.0f); setReal (proc, clocking[0], 1.0f);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        for (int other = -1; other < presets::kNum; other += 7)
        {
            FbtProcessor reopened;
            if (other >= 0) setReal (reopened, preset, (float) other);
            reopened.setStateInformation (mb.getData(), (int) mb.getSize());
            CHECK (sameSettings (reopened.getReader().read(), proc.getReader().read()) && juce::roundToInt (realOf (reopened, preset)) == i, "%s: a changed sound reopens as saved", presets::kNames[i]);
            setReal (reopened, preset, (float) i);                       // a host repeating the value it already has
            CHECK (juce::roundToInt (realOf (reopened, velocity[0])) == 11, "the same value once more loads nothing");
            setReal (reopened, preset, (float) ((i + 1) % presets::kNum));
            CHECK (juce::roundToInt (realOf (reopened, clocking[0])) == presets::make ((i + 1) % presets::kNum).clock[0], "and the menu still works after opening");
        }
        proc.loadPreset();
        CHECK (juce::roundToInt (realOf (proc, clocking[0])) == presets::make (i).clock[0] && juce::roundToInt (realOf (proc, velocity[0])) == presets::make (i).velocity[0], "loading it again brings it back");
    }
    for (size_t i = 0; i < all.size(); ++i) for (size_t k = i + 1; k < all.size(); ++k) CHECK (all[i] != all[k], "presets %d and %d differ", (int) i, (int) k);
    { FbtProcessor proc; setReal (proc, velocity[0], 11.0f); setReal (proc, preset, 0.0f); CHECK (juce::roundToInt (realOf (proc, velocity[0])) == 11, "a host setting Preset to the Init it already shows changes nothing"); }
    {   // changed while playing, one after another: nothing left on
        Runner r; r.playing = true;
        for (int i = 0; i < 40; ++i) { setReal (r.proc, preset, (float) ((i * 5) % presets::kNum)); r.playTo (r.ppq + 1.3); }
        r.playing = false; r.block(); CHECK (r.notesOn() == 0, "changing presets while playing leaves nothing on (%d)", r.notesOn());
    }
    std::printf ("presets: %d, each loads, leaves Scale, Key and the channels alone, and never loads when a project is opened\n", presets::kNum);
}

// ------------------------------------------------------------------------------------------------ 5. rough treatment

static void testAutomation()
{
    std::mt19937 g (11);
    int messages = 0, blocks = 0, stuck = 0, bypassLeft = 0;
    for (int round = 0; round < 24; ++round)
    {
        Runner r;
        auto params = allParams (r.proc);
        r.playing = true;
        std::map<int, bool> down;
        for (int i = 0; i < 1500; ++i)
        {
            // every control moving all the time
            for (auto* p : params) if (g() % 6 == 0) p->setValueNotifyingHost ((float) (g() % 1001) / 1000.0f);
            juce::MidiBuffer in;
            if (g() % 5 == 0) { const int k = 36 + (int) (g() % 48); in.addEvent (down[k] ? juce::MidiMessage::noteOff (1, k) : juce::MidiMessage::noteOn (1, k, (juce::uint8) 80), 0); down[k] = ! down[k]; }
            if (g() % 60 == 0) r.playing = ! r.playing;
            if (g() % 60 == 0) r.ppq = (double) (g() % 4000) / 10.0;
            if (g() % 80 == 0) r.proc.reset();
            if (g() % 150 == 0) { r.proc.releaseResources(); r.proc.prepareToPlay (r.sr, 512); }
            if (g() % 100 == 0) r.now += 5000.0;
            const bool bypass = g() % 50 == 0;
            messages += (int) r.block (in, g() % 20 == 0 ? (int) (g() % 3) : 512, bypass).size();
            ++blocks;
            if (bypass) for (auto& k : r.on) bypassLeft += k.second && k.first.first <= 16 && ! down[k.first.second] ? 1 : 0;
        }
        juce::MidiBuffer in;
        for (auto& k : down) if (k.second) in.addEvent (juce::MidiMessage::noteOff (1, k.first), 0);
        r.playing = false;
        r.block (in); r.block();
        stuck += r.notesOn();
    }
    CHECK (stuck == 0 && bypassLeft == 0, "every control automated in %d blocks, with stops, jumps, resets and bypass: %d notes left on", blocks, stuck);
    std::printf ("automation: %d blocks with every control moving, %d messages, %d notes left on\n", blocks, messages, stuck);
}

// ------------------------------------------------------------------------------------------------ 6. the panel

static juce::Component* findById (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* child : c.getChildren())
        if (auto* f = findById (*child, id)) return f;
    return nullptr;
}
static std::unique_ptr<FbtEditor> open (FbtProcessor& proc)
{
    std::unique_ptr<FbtEditor> ed (dynamic_cast<FbtEditor*> (proc.createEditor()));
    return ed;
}
static juce::MouseEvent mouse (juce::Component& c, float x, float y, juce::Point<float> from)
{
    const auto t = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), { x, y }, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, t, from, t, 1, false };
}
static void click (juce::Component& c, float x, float y) { const auto e = mouse (c, x, y, { x, y }); c.mouseDown (e); c.mouseUp (e); }

static void testTexts (FbtProcessor& proc, const char* what)
{
    auto ed = open (proc);
    auto& panel = ed->getPanel();
    std::vector<FbtDraw::Drawn> texts;
    panel.getBackdrop().setBufferedToImage (false);
    FbtDraw::recorder = &texts;
    ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    FbtDraw::recorder = nullptr;
    CHECK (texts.size() > 100, "%s: %d texts drawn", what, (int) texts.size());
    int bad = 0;
    auto say = [&] (const char* why, const juce::String& a, const juce::String& b) { if (++bad <= 12) std::printf ("   %s: %s: \"%s\" / \"%s\"\n", what, why, a.toRawUTF8(), b.toRawUTF8()); };
    const juce::Rectangle<float> all (8.0f, 6.0f, FbtStyle::panelW - 16.0f, FbtStyle::panelH - 12.0f);
    for (size_t i = 0; i < texts.size(); ++i)
    {
        if (! all.contains (texts[i].area)) say ("outside the panel", texts[i].text, {});
        for (size_t k = i + 1; k < texts.size(); ++k)
            if (texts[i].area.expanded (1.5f, 0.0f).intersects (texts[k].area.expanded (1.5f, 0.0f))) say ("two texts touch", texts[i].text, texts[k].text);
        for (auto* c : panel.getChildren())
        {
            if (c == &panel.getBackdrop()) continue;
            const bool own = c->getName() == texts[i].where;
            const bool control = dynamic_cast<FbtMenu*> (c) || dynamic_cast<FbtKnob*> (c) || dynamic_cast<FbtLamp*> (c) || dynamic_cast<FbtNumber*> (c)
                                 || dynamic_cast<FbtGate*> (c) || dynamic_cast<FbtKeyboard*> (c) || dynamic_cast<FbtMeter*> (c) || dynamic_cast<FbtIndicator*> (c) || dynamic_cast<juce::ComboBox*> (c);
            auto area = c->getBounds().toFloat();
            if (dynamic_cast<FbtKnob*> (c)) area = area.withTrimmedBottom (5.0f);           // the ring is open at the bottom
            if (own && (dynamic_cast<FbtText*> (c) != nullptr || dynamic_cast<FbtWord*> (c) != nullptr) && area.contains (texts[i].area.getCentre())
                && (texts[i].area.getY() < area.getY() + 1.0f || texts[i].area.getX() < area.getX() || texts[i].area.getRight() > area.getRight())) say ("cut off", texts[i].text, c->getName());
            if (own && dynamic_cast<FbtText*> (c) == nullptr && dynamic_cast<FbtWord*> (c) == nullptr)
            {
                if (dynamic_cast<juce::ComboBox*> (c)) area = area.withTrimmedLeft (6.0f).withTrimmedRight (16.0f);
                if (control && ! area.contains (texts[i].area)) say ("does not fit its control", texts[i].text, c->getName());
            }
            else if (control && ! own && area.intersects (texts[i].area)) say ("text on a control", texts[i].text, c->getName());
        }
    }
    CHECK (bad == 0, "%s: every text fits and none touches another or a control (%d problems)", what, bad);
}

static void testPanel()
{
    using namespace FbtStyle;
    const float w = titleWidth();
    CHECK (w > 60.0f && w <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", w, titleRight - titleLeft);
    for (int z = 0; z < FbtProcessor::kNumZooms; ++z)
    {
        FbtProcessor proc;
        proc.setZoom (z);
        auto ed = open (proc);
        const float s = FbtProcessor::kZooms[z];
        CHECK (ed != nullptr && ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s), "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        // in the drawn pixels: the title inside its area, nothing in the gaps between it and the ornament lines
        int spill = 0, inside = 0, first = 100000, final = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) { ++inside; first = juce::jmin (first, x); final = juce::jmax (final, x); }
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x) spill += img.getPixelAt (x, y).getBrightness() > 0.3f ? 1 : 0;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x) spill += img.getPixelAt (x, y).getBrightness() > 0.3f ? 1 : 0;
        }
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn inside its area (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
        std::printf ("title at zoom %.0f%%: from %.1f to %.1f, between the ornaments at %.0f and %.0f\n", s * 100.0f, first / s, final / s, ornamentLeftEnd, ornamentRightStart);
    }

    {   // the texts: first load, playing, everything live, and with the widest values
        FbtProcessor first; first.setZoom (1); testTexts (first, "first load");
        { Runner u; setReal (u.proc, clocking[0], 13.0f); u.playTo (2.1); testTexts (u.proc, "IN 1 faster"); setReal (u.proc, clocking[1], 13.0f); u.playTo (3.1); testTexts (u.proc, "matched"); }
        Runner r; r.playTo (4.0 * 999 + 2.1); testTexts (r.proc, "bar 1000");
        for (int wide = 0; wide < 3; ++wide)
        {
            Runner ww;
            for (int i = 0; i < 2; ++i) { setReal (ww.proc, source[i], (float) wide); setReal (ww.proc, clocking[i], 3.0f); setReal (ww.proc, fine[i], wide == 1 ? -999.0f : 888.0f); setReal (ww.proc, freeRate[i], wide == 0 ? 8.0f : 1388.0f); setReal (ww.proc, keys[i], 8.0f); }
            setReal (ww.proc, clocking[wide == 0 ? 1 : 0], 16.0f); setReal (ww.proc, late, 88.0f); setReal (ww.proc, restart, 6.0f); setReal (ww.proc, fastest, 4.0f); setReal (ww.proc, length, wide == 0 ? 7.0f : 0.0f);
            setReal (ww.proc, scale, wide == 0 ? 12.0f : 27.0f); setReal (ww.proc, key, 6.0f); setReal (ww.proc, lowest, wide == 1 ? 13.0f : 70.0f); setReal (ww.proc, range, 5.0f);
            for (int i = 0; i < 4; ++i) { setReal (ww.proc, octave[i], wide == 1 ? -3.0f : 3.0f); setReal (ww.proc, velocity[i], 127.0f); setReal (ww.proc, channel[i], 16.0f); }
            for (int i = 0; i < 16; ++i) setReal (ww.proc, gate[i], (float) (wide == 0 ? 49 : 2 + i));
            ww.beats = 12; ww.unit = 4;
            ww.ppq = 12.0 * 9998; ww.playTo (12.0 * 9999 - 0.2);
            testTexts (ww.proc, "widest values");
        }
    }

    FbtProcessor proc;
    auto ed = open (proc);
    auto& panel = ed->getPanel();

    // Every menu entry fits its menu, for every key.
    int menus = 0, tooWide = 0;
    for (int k = 0; k < 12; ++k)
    {
        setReal (proc, key, (float) k);
        panel.tick();
        for (auto* c : panel.getChildren())
            if (auto* m = dynamic_cast<juce::ComboBox*> (c))
            {
                ++menus;
                for (int i = 0; i < m->getNumItems(); ++i)
                    if (widthOf (FbtMenu::shortName (m->getItemText (i)), FbtDraw::labelFont()) > FbtMenu::textRoom ((float) m->getWidth()))
                    { if (k == 0) std::printf ("   too wide for its menu (%s): %s\n", m->getName().toRawUTF8(), m->getItemText (i).toRawUTF8()); ++tooWide; }
            }
    }
    setReal (proc, key, 0.0f);
    panel.tick();
    CHECK (tooWide == 0 && menus == 12 * 15, "every entry of the 15 menus fits (%d do not, %d menus)", tooWide, menus / 12);

    // No two controls overlap, and all are inside the panel.
    std::vector<juce::Component*> controls;
    for (auto* c : panel.getChildren())
        if (c->getComponentID().isNotEmpty() && ! c->getComponentID().startsWith ("word ") && c->getComponentID() != "text") controls.push_back (c);
    int overlaps = 0;
    for (size_t i = 0; i < controls.size(); ++i)
    {
        CHECK (panel.getLocalBounds().contains (controls[i]->getBounds()), "%s is inside the panel", controls[i]->getName().toRawUTF8());
        for (size_t k = i + 1; k < controls.size(); ++k)
        {
            auto a = controls[i]->getBounds(), b = controls[k]->getBounds();
            if (! a.intersects (b)) continue;
            ++overlaps; std::printf ("   overlap: %s / %s\n", controls[i]->getName().toRawUTF8(), controls[k]->getName().toRawUTF8());
        }
    }
    CHECK (overlaps == 0 && controls.size() == 15 + 4 + 4 + 12 + 1 + 16 + 16 + 4 + 1 + 1, "no controls overlap (%d of %d)", overlaps, (int) controls.size());

    // Every control on the panel moves its own parameter and no other.
    const auto params = allParams (proc);
    auto snapshot = [&] { std::vector<float> v; for (auto* p : params) v.push_back (p->getValue()); return v; };
    std::map<juce::String, int> moved;
    for (auto* c : controls)
    {
        const auto id = c->getComponentID().upToFirstOccurrenceOf (":", false, false);
        if (id == "zoom" || id.startsWith ("live ") || id.startsWith ("scope ")) continue;
        if (id == preset) { moved[id] = 1; continue; }                 // checked in testPresets and below
        for (int i = 0; i < 2; ++i) setReal (proc, source[i], id == freeRate[i] ? 1.0f : (id == keys[i] ? 2.0f : 0.0f));
        for (int i = 0; i < 4; ++i) setReal (proc, on[i], 1.0f);                               // all live
        panel.tick();
        CHECK (c->isEnabled(), "%s is live", id.toRawUTF8());
        const auto before = snapshot();
        std::vector<float> after;
        if (auto* m = dynamic_cast<FbtMenu*> (c)) { m->setSelectedItemIndex (m->getSelectedItemIndex() == 0 ? 1 : 0, juce::sendNotificationSync); after = snapshot(); }
        else if (auto* k = dynamic_cast<FbtKnob*> (c)) { k->setValue (k->getValue() > k->getMinimum() ? k->getMinimum() : k->getMaximum(), juce::sendNotificationSync); after = snapshot(); }
        else if (auto* n = dynamic_cast<FbtDrag*> (c))
        {
            const int was = juce::roundToInt (realOf (proc, id));
            n->mouseDown (mouse (*c, 9, 40, { 9, 40 })); n->mouseDrag (mouse (*c, 9, 40 - 5 * 2, { 9, 40 })); after = snapshot(); n->mouseUp (mouse (*c, 9, 30, { 9, 40 }));
            CHECK (juce::roundToInt (realOf (proc, id)) == was + 2, "%s: a drag of 10 up is 2 more", id.toRawUTF8());
        }
        else if (dynamic_cast<FbtLamp*> (c)) { const bool was = static_cast<FbtLamp*> (c)->isLit(); click (*c, 9.0f, 9.0f); after = snapshot(); CHECK (static_cast<FbtLamp*> (c)->isLit() != was, "%s changes over", c->getComponentID().toRawUTF8()); }
        else { CHECK (false, "unknown control %s", id.toRawUTF8()); continue; }
        int own = 0, others = 0;
        for (size_t i = 0; i < params.size(); ++i) if (! juce::approximatelyEqual (before[i], after[i])) (params[i]->paramID == id ? own : others)++;
        CHECK (own == 1 && others == 0, "%s moves its own parameter only (%d, %d others)", c->getComponentID().toRawUTF8(), own, others);
        moved[id] += own;
        if (auto* n = dynamic_cast<FbtDrag*> (c)) { n->mouseDoubleClick (mouse (*c, 9, 9, { 9, 9 })); CHECK (juce::approximatelyEqual (P (proc, id)->getValue(), P (proc, id)->getDefaultValue()), "%s: a double-click brings back its default", id.toRawUTF8()); }
    }
    int missing = 0;
    for (auto* p : params) if (moved[p->paramID] == 0) { ++missing; std::printf ("   not on the panel: %s\n", p->paramID.toRawUTF8()); }
    CHECK (missing == 0, "all 51 controls are on the panel (%d missing)", missing);

    // Dimming: a control is live exactly when it does something.
    auto live = [&] (const char* id) { panel.tick(); return findById (panel, id)->isEnabled(); };
    for (int i = 0; i < 2; ++i) for (int v = 0; v < 3; ++v)
    {
        setReal (proc, source[i], (float) v);
        CHECK (live (clocking[i]) == (v == 0) && live (freeRate[i]) == (v == 1) && live (fine[i]) == (v != 2) && live (keys[i]) == (v == 2), "IN %d %s: what is live", i + 1, sourceNames[v].toRawUTF8());
        CHECK (i == 0 || live (late) == (v != 2), "Starts late");
    }
    for (int r = 0; r < 4; ++r) for (int isOn = 0; isOn < 2; ++isOn)
    {
        setReal (proc, on[r], (float) isOn);
        CHECK (live (on[r]), "the switches are always live");
        for (const char* id : { octave[r], velocity[r], channel[r], gate[r * 4], gate[r * 4 + 3] }) CHECK (live (id) == (isOn == 1), "ring %d %s: %s", r + 1, isOn ? "on" : "off", id);
    }
    for (int i = 0; i < 2; ++i) setReal (proc, source[i], 0.0f);
    // The lights sit as on the module (page 4 of the build guide, seen from the front): gates 1 to 4 of each ring.
    const char* const corner[4] = { "BR TR TL BL", "TL BL BR TR", "BR TR TL BL", "BR TR TL BL" };
    for (int r = 0; r < 4; ++r) for (int l = 0; l < 4; ++l)
    {
        const auto want = juce::StringArray::fromTokens (corner[r], false)[l];
        const auto a = panel.getLight (r, l).getBounds().getCentre();
        auto* box = findById (panel, gate[r * 4 + l]);
        CHECK ((a.x > 450) == want.endsWith ("R") && (a.y > 126 + 124 * r) == want.startsWith ("B") && std::abs (a.y - box->getBounds().getCentreY()) <= 1 && (box->getX() > 450) == (a.x > 450), "ring %d gate %d sits %s, its note beside it", r + 1, l + 1, want.toRawUTF8());
    }
    {   // the Preset menu: another entry loads it, the same entry again brings it back
        auto* m = dynamic_cast<FbtPresetMenu*> (findById (panel, preset));
        CHECK (m != nullptr && m->isEnabled(), "the Preset menu is live");
        m->chosen (5);
        CHECK (! proc.getReader().read().on[2] && proc.getReader().read().velocity[0] == 104 && m->getSelectedItemIndex() == 5, "choosing Low Wheel loads it");
        setReal (proc, velocity[0], 3.0f); m->chosen (5);
        CHECK (proc.getReader().read().velocity[0] == 104, "choosing it again brings back what was changed");
        m->chosen (0);
        freaks::Settings d; const auto now = proc.getReader().read();
        CHECK (sameSettings (now, freaks::presets::apply (0, now)) && now.velocity[0] == d.velocity[0] && now.on[2], "Init brings back the defaults");
    }
    {   // no trace of the milestones on the panel
        std::vector<FbtDraw::Drawn> texts;
        panel.getBackdrop().setBufferedToImage (false);
        FbtDraw::recorder = &texts; ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f); FbtDraw::recorder = nullptr;
        panel.getBackdrop().setBufferedToImage (true);
        int left = 0; for (auto& t : texts) left += t.text.containsIgnoreCase ("milestone") || t.text == "M2" ? 1 : 0;
        CHECK (left == 0 && texts.size() > 100, "no milestone labels are left (%d)", left);
    }
    {   // and it shows: a dimmed knob's cap is much darker
        auto cap = [&] (float src) { setReal (proc, source[0], src); panel.tick(); auto* k = findById (panel, fine[0]); const auto c = k->createComponentSnapshot (k->getLocalBounds(), true, 1.0f).getPixelAt (16, 22); return c.getBrightness() * c.getFloatAlpha(); };
        const float dark = cap (2.0f), bright = cap (0.0f);
        CHECK (dark < 0.6f * bright && dark > 0.1f, "a dimmed knob is drawn darker (%.2f against %.2f)", dark, bright);
    }
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.getItemText (1) == "100%", "Zoom menu");
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());
}

// ------------------------------------------------------------------------------------------------ 7. the panel shows what happens

static void testLive()
{
    for (int kind = 0; kind < 4; ++kind)
    {
        Runner r;
        if (kind == 1) { setReal (r.proc, source[0], 1.0f); setReal (r.proc, source[1], 1.0f); setReal (r.proc, freeRate[0], (float) freaks::freeStepFor (440.0)); setReal (r.proc, freeRate[1], (float) freaks::freeStepFor (441.0)); setReal (r.proc, restart, 0.0f); }
        if (kind == 2) { setReal (r.proc, source[0], 2.0f); setReal (r.proc, source[1], 2.0f); setReal (r.proc, scale, 12.0f); setReal (r.proc, key, 5.0f); }
        if (kind == 3) { setReal (r.proc, clocking[0], 13.0f); setReal (r.proc, on[2], 0.0f); setReal (r.proc, restart, 1.0f); setReal (r.proc, length, 7.0f); }
        auto ed = open (r.proc);
        auto& panel = ed->getPanel();
        panel.tick();
        CHECK (panel.placeText() == "runs while Logic plays" && panel.countText().isEmpty() && panel.wayText().isEmpty(), "stopped: %s", panel.placeText().toRawUTF8());
        int wrong = 0, seen[4][4] = {}, dark = 0, played = 0, ways[4] = {};
        r.playing = true;
        for (int i = 0; r.ppq < 40.0; ++i)
        {
            juce::MidiBuffer in;
            if (i % 90 == 30) { in.addEvent (juce::MidiMessage::noteOn (9, 50 + i % 23, (juce::uint8) 80), 0); in.addEvent (juce::MidiMessage::noteOn (9, 57 + i % 23, (juce::uint8) 80), 0); }
            if (i % 90 == 75) { in.addEvent (juce::MidiMessage::noteOff (9, 50 + (i - 45) % 23), 0); in.addEvent (juce::MidiMessage::noteOff (9, 57 + (i - 45) % 23), 0); }
            r.block (in);
            panel.tick();
            const auto s = r.proc.getReader().read();
            const int count = panel.countText().getIntValue();
            // the four lamps under the count are its bits
            int bits = 0; for (int b = 0; b < 4; ++b) bits += panel.getBit (b).isLit() ? 1 << b : 0;
            wrong += bits != count || count < 0 || count > 15;
            // with clocks: the count the engine's formula gives here
            if (kind == 0 || kind == 3)
            {
                const auto at = (freaks::Tick) std::floor (r.ppq * 960000.0) - freaks::kSettle;
                const int a = freaks::Engine::countAt (s, 4 * freaks::kTicksPerQuarter, 120.0, at - 40), b = freaks::Engine::countAt (s, 4 * freaks::kTicksPerQuarter, 120.0, at + 40);
                wrong += at > 100 && count != a && count != b;
            }
            for (int k = 0; k < 4; ++k)
            {
                const int want = ((count >> k) & 1) != 0 ? -1 : ((count >> ((k + 1) & 3)) & 1) + 2 * ((count >> ((k + 2) & 3)) & 1);
                int lit = 0, sounding = 0;
                for (int l = 0; l < 4; ++l)
                {
                    const bool isLit = panel.getLight (k, l).isLit();
                    lit += isLit; seen[k][l] += isLit; wrong += isLit != (want == l);
                    const auto name = noteName (freaks::gatePitch (k, l, s));
                    wrong += panel.getGate (k, l).shown() != name;
                    if (panel.getGate (k, l).isLit()) { ++sounding; ++played; wrong += ! r.on[{ k + 1, freaks::gatePitch (k, l, s) }] || ! s.on[k]; }      // the instrument has it on
                }
                wrong += lit > 1 || sounding > 1; dark += lit == 0;
                int has = 0; for (auto& o : r.on) has += o.second && o.first.first == k + 1; wrong += kind != 2 && has != sounding;
            }
            const auto way = panel.wayText(); const float m = panel.getMeter().amount();
            const int w = way.startsWith ("IN 1") ? 1 : (way.startsWith ("IN 2") ? 2 : (way.startsWith ("matched") ? 0 : 3)); ++ways[w];
            wrong += (w == 1) != (m < 0.0f) || (w == 2) != (m > 0.0f);
        }
        CHECK (wrong == 0, "kind %d: lights, gates, the count and the meter show exactly what happens (%d wrong)", kind, wrong);
        for (int k = 0; k < 4; ++k) for (int l = 0; l < 4; ++l) CHECK (seen[k][l] > 0 || kind == 3 /* a stretch of one bar only */, "kind %d: light %d of ring %d comes on", kind, l + 1, k + 1);
        CHECK (dark > 0 && played > 0, "kind %d: they go dark too, and play", kind);
        CHECK (kind == 2 ? ways[2] > 0 && ways[3] > 0 : (kind == 3 ? ways[1] > 0 && ways[2] == 0 : ways[2] > 0 && ways[1] == 0), "kind %d: which is faster (%d, %d, %d, %d)", kind, ways[0], ways[1], ways[2], ways[3]);
        CHECK (panel.placeText() == (kind == 1 ? "Bar 11, no restart" : (kind == 3 ? "Bar 11, next restart: bar 12" : "Bar 11, next restart: bar 17")) || panel.placeText().startsWith ("Bar 10"), "the place: %s", panel.placeText().toRawUTF8());
        if (kind == 2) { unsigned want = 0; for (int n : { 0, 1, 4, 5, 7, 8, 11 }) want |= 1u << ((n + 5) % 12); CHECK (panel.getKeyboard().lit() == want, "the keyboard: Double Harmonic on F (%x)", panel.getKeyboard().lit()); }
        juce::MidiBuffer off;
        for (int n = 40; n < 90; ++n) off.addEvent (juce::MidiMessage::noteOff (9, n), 0);
        r.playing = false; r.block (off); panel.tick();
        int lit = 0; for (int k = 0; k < 4; ++k) for (int l = 0; l < 4; ++l) lit += panel.getLight (k, l).isLit() || panel.getGate (k, l).isLit();
        CHECK (panel.placeText() == "runs while Logic plays" && r.notesOn() == 0 && lit == 0, "stopped again");
        CHECK (panel.tick() == 0, "nothing is redrawn while nothing changes");
    }
    {   // direction, in the lights themselves: IN 2 faster turns the top ring clockwise, IN 1 faster anticlockwise
        for (int way = 1; way <= 2; ++way)
        {
            Runner r; setReal (r.proc, clocking[0], way == 1 ? 10.0f : 2.0f); setReal (r.proc, clocking[1], way == 1 ? 2.0f : 10.0f); setReal (r.proc, restart, 0.0f);
            auto ed = open (r.proc); auto& panel = ed->getPanel(); r.playing = true;
            int turned = 0, last = -1;
            while (r.ppq < 32.0)
            {
                r.block(); panel.tick();
                for (int l = 0; l < 4; ++l) if (panel.getLight (0, l).isLit())
                {
                    const auto c = panel.getLight (0, l).getBounds().getCentre(); const int quarter = c.x < 450 ? (c.y < 126 ? 0 : 3) : (c.y < 126 ? 1 : 2);       // clockwise from the top left
                    if (last >= 0 && quarter != last) turned += ((quarter - last) & 3) == 1 ? 1 : (((quarter - last) & 3) == 3 ? -1 : 0);
                    last = quarter;
                }
            }
            CHECK (way == 2 ? turned > 20 : turned < -20, "IN %d faster turns the top ring %s (%d quarter turns)", way, way == 2 ? "clockwise" : "anticlockwise", turned);
        }
    }
}

// ------------------------------------------------------------------------------------------------ 8. drawing cost

static void testDrawingCost()
{
    Runner r;
    r.playTo (6.2);
    for (int z : { 1, 4 })
    {
        r.proc.setZoom (z);
        auto ed = open (r.proc);
        const float s = FbtProcessor::kZooms[z];
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : ed->getPanel().liveAreas())
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                ed->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = ed->getPanel().getBackdrop();
        CHECK (backdrop.getCachedComponentImage() != nullptr, "the fixed artwork is stored as a picture");
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update with everything changed %.2f ms, whole panel %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.5 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 8.0, "zoom %.0f%%: the live update takes %.2f ms", s * 100.0f, tick);
    }
}

// ------------------------------------------------------------------------------------------------ pictures

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (FbtProcessor& proc, const juce::String& name)
    {
        auto ed = open (proc);
        ed->getPanel().tick();
        const auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        png.writeImageToStream (image, out);
    };
    { Runner r; shoot (r.proc, "panel-first-load-100.png"); }
    {
        Runner r;
        r.playTo (6.2);
        for (int z = 0; z < FbtProcessor::kNumZooms; ++z)
        {
            r.proc.setZoom (z);
            shoot (r.proc, "panel-playing-" + juce::String (juce::roundToInt (FbtProcessor::kZooms[z] * 100.0f)) + ".png");
        }
    }
    {   // the very moment of the approved draft: the count is 2
        Runner r; r.playTo (8.0);
        while (r.ppq < 31.0 && (r.proc.getDisplay().count.load() != 2 || r.proc.getDisplay().sounding[0].load() < 0)) r.block();
        r.proc.setZoom (4); shoot (r.proc, "panel-as-the-draft-200.png");
    }
    {
        Runner r;
        for (auto p : { std::pair<const char*, float> { source[0], 1.0f }, { fine[0], -123.0f }, { source[1], 2.0f }, { restart, 0.0f }, { fastest, 4.0f }, { length, 7.0f }, { scale, 12.0f }, { key, 6.0f }, { on[2], 0.0f }, { octave[1], -1.0f } })
            setReal (r.proc, p.first, p.second);
        r.proc.setZoom (4);
        r.playTo (7.1);
        shoot (r.proc, "panel-other-settings-200.png");
    }
    {
        Runner r;
        setReal (r.proc, source[0], 2.0f); setReal (r.proc, source[1], 2.0f);
        r.playTo (3.1); r.block (one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90))); r.block (one (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 90))); r.playTo (7.6);
        shoot (r.proc, "panel-keys-100.png");
    }
    for (int i = 0; i < freaks::presets::kNum; ++i)
    {
        Runner r;
        setReal (r.proc, preset, (float) i);
        r.playTo (22.2);
        shoot (r.proc, "preset-" + presetNames[i].replaceCharacter (' ', '-').toLowerCase() + "-100.png");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool writeGolden = false;
    const juce::File goldenDir (FBT_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1])); return 0; }
    }
    testControlList (goldenDir, writeGolden);
    if (writeGolden) return 0;
    testOldProjects (goldenDir);
    testFlags();
    testMidiPath();
    testPresets();
    testAutomation();
    testPanel();
    testLive();
    testDrawingCost();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
