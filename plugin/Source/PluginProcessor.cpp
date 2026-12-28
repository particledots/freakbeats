#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <freaks/Presets.h>

FbtProcessor::FbtProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "FreaksBeat", FbtParams::createLayout())
{
    events.reserve (4096);
    messages.reserve (4096);
    out.ensureSize (65536);
    presetSeen = presetNow();
    apvts.addParameterListener (FbtParams::preset, this);
}

FbtProcessor::~FbtProcessor()
{
    apvts.removeParameterListener (FbtParams::preset, this);
    cancelPendingUpdate();
}

void FbtProcessor::parameterChanged (const juce::String&, float value)
{
    const int now = juce::roundToInt (value);
    if (opening.load() || presetSeen.exchange (now) == now) return;
    if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset();
    else triggerAsyncUpdate();                               // automation: the controls are moved from the message thread
}

void FbtProcessor::loadPreset() { FbtParams::write (apvts, freaks::presets::apply (presetNow(), reader.read())); }

bool FbtProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so the
// next block starts by ending every note the plugin has on.
void FbtProcessor::prepareToPlay (double sampleRate, int)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    engine.prepare (rate);
    out.ensureSize (65536);
}
void FbtProcessor::releaseResources() { pendingReset = true; }
void FbtProcessor::reset()            { pendingReset = true; }

void FbtProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples(), false); }
void FbtProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples(), false); }
void FbtProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { process (m, b.getNumSamples(), true); }
void FbtProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (m, b.getNumSamples(), true); }

namespace
{
    struct BufferSink final : freaks::Sink
    {
        juce::MidiBuffer& out;
        const std::vector<juce::MidiMessageMetadata>& messages;
        const std::vector<freaks::InputEvent>& events;
        const int last;
        BufferSink (juce::MidiBuffer& o, const std::vector<juce::MidiMessageMetadata>& m, const std::vector<freaks::InputEvent>& e, int l)
            : out (o), messages (m), events (e), last (l) {}
        void note (int offset, int channel, int number, int velocity) override
        {
            out.addEvent (velocity > 0 ? juce::MidiMessage::noteOn (channel, number, (juce::uint8) velocity)
                                       : juce::MidiMessage::noteOff (channel, number), juce::jlimit (0, last, offset));
        }
        void pass (int i) override { const auto& m = messages[(size_t) i]; out.addEvent (m.data, m.numBytes, events[(size_t) i].offset); }
    };
}

void FbtProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    const double now = clock();
    if (lastCall >= 0.0 && now - lastCall > kGapMs) pendingReset = true;
    lastCall = now;
    if (pendingReset.exchange (false)) engine.requestReset();

    out.clear();
    events.clear();
    messages.clear();
    const int last = juce::jmax (0, numSamples - 1);
    for (const auto meta : midi)
    {
        freaks::InputEvent e;
        e.offset = juce::jlimit (0, last, meta.samplePosition);
        messages.push_back (meta);                             // the bytes stay in `midi` until this block is done
        if (meta.numBytes > 3) { events.push_back (e); continue; }                 // sysex: only passes through
        const auto m = meta.getMessage();
        e.channel = (std::uint8_t) juce::jlimit (0, 15, m.getChannel() - 1);
        if (m.isNoteOn())                                   { e.type = freaks::InputEvent::noteOn;  e.note = (std::uint8_t) m.getNoteNumber(); }
        else if (m.isNoteOff())                             { e.type = freaks::InputEvent::noteOff; e.note = (std::uint8_t) m.getNoteNumber(); }   // includes velocity 0
        else if (m.isAllNotesOff() || m.isAllSoundOff())    e.type = freaks::InputEvent::allNotesOff;
        events.push_back (e);
    }

    BufferSink sink (out, messages, events, last);
    freaks::Block b;
    b.numSamples = numSamples;
    b.sampleRate = rate;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            b.playing = pos->getIsPlaying();
            if (auto bpm = pos->getBpm()) lastBpm = *bpm;
            if (auto ppq = pos->getPpqPosition()) { b.ppq = *ppq; b.havePosition = true; }
            if (auto sig = pos->getTimeSignature()) { b.beats = sig->numerator; b.beatUnit = sig->denominator; }
            if (auto loop = pos->getLoopPoints())
            {
                b.looping = pos->getIsLooping();
                b.loopStart = loop->ppqStart;
                b.loopEnd = loop->ppqEnd;
            }
        }
    b.bpm = lastBpm;

    const auto settings = reader.read();
    if (bypassed) engine.bypass (events.data(), (int) events.size(), sink);
    else          engine.process (settings, b, events.data(), (int) events.size(), sink);
    midi.swapWith (out);

    publish (freaks::barTicksFor (b.beats, b.beatUnit), settings);
}

void FbtProcessor::publish (freaks::Tick bar, const freaks::Settings& settings)
{
    const bool run = engine.running();
    if (run)
    {
        display.count.store (engine.count());
        const auto a = engine.rateNow (0), b = engine.rateNow (1);
        const double fa = a.moves() ? (double) a.num / (double) a.den : 0.0, fb = b.moves() ? (double) b.num / (double) b.den : 0.0;
        const bool same = std::abs (fa - fb) <= 1.0e-9 * (fa + fb);
        display.way.store (! a.moves() && ! b.moves() ? -1 : (same ? 0 : (fa > fb ? 1 : 2)));
        display.balance.store (same ? 0.0f : (float) ((fb - fa) / (fa + fb)));
        const auto now = engine.tickNow() + freaks::kSettle, every = freaks::restartTicks (settings.restart, bar);
        display.bar.store ((int) freaks::floorDiv (now, bar) + 1);
        display.nextRestart.store (every > 0 ? (int) freaks::floorDiv (engine.stretchStart() + every, bar) + 1 : 0);
    }
    for (int i = 0; i < freaks::kRings; ++i) display.sounding[i].store (run ? engine.soundingLight (i) : -1);
    display.running.store (run);
}

void FbtProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("zoom", zoom.load(), nullptr);
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void FbtProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
            cancelPendingUpdate();
            opening = true;                                  // the saved settings, not the preset they once came from
            apvts.replaceState (tree);
            presetSeen = presetNow();
            opening = false;
        }
}

juce::AudioProcessorEditor* FbtProcessor::createEditor() { return new FbtEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FbtProcessor(); }
