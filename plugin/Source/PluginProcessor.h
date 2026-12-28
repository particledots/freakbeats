// What Logic sees: a MIDI effect (AU type aumi) with no audio. The counter follows Logic's song position; the notes are added to
// the MIDI stream at their exact samples. Keys can drive an input; everything else passes through unchanged.
// Adapted from Quids Axonanon 0.1.0.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <freaks/Engine.h>
#include "Parameters.h"

#include <atomic>
#include <functional>
#include <vector>

// What the panel shows (written by the audio thread after every block, read by the panel).
struct FbtDisplay
{
    std::atomic<bool> running { false };
    std::atomic<int> count { 0 };                                    // 0 to 15: from it every light follows
    std::atomic<int> sounding[freaks::kRings] { -1, -1, -1, -1 };    // the light whose note a ring is playing, -1 = none
    std::atomic<int> way { 0 };                                      // 1: IN 1 is faster; 2: IN 2 is faster; 0: matched; -1: both stand still
    std::atomic<float> balance { 0.0f };                             // -1 (only IN 1 moves) to 1 (only IN 2 moves)
    std::atomic<int> bar { 1 }, nextRestart { 0 };                   // where the song is; 0 = no restart
};

class FbtProcessor final : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater
{
public:
    FbtProcessor();
    ~FbtProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    const FbtDisplay& getDisplay() const { return display; }
    const FbtParams::Reader& getReader() const { return reader; }

    // Loads the preset the Preset control names. Also happens by itself whenever that control changes (on the panel or by
    // automation), but never when a project is opened: then the saved settings count.
    void loadPreset();

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

    // If Logic stops calling the plugin for this long and then calls again, it starts afresh (a key released while the
    // plugin was not being run can never stay held). Replaceable for the checks.
    static constexpr double kGapMs = 1000.0;
    std::function<double()> clock = [] { return juce::Time::getMillisecondCounterHiRes(); };

private:
    void process (juce::MidiBuffer& midi, int numSamples, bool bypassed);
    void publish (freaks::Tick barTicks, const freaks::Settings&);
    void parameterChanged (const juce::String&, float) override;
    void handleAsyncUpdate() override { loadPreset(); }
    int presetNow() const { return juce::roundToInt (apvts.getRawParameterValue (FbtParams::preset)->load()); }

    juce::AudioProcessorValueTreeState apvts;
    FbtParams::Reader reader { apvts };
    freaks::Engine engine;            // used by the audio thread only
    std::vector<freaks::InputEvent> events;
    std::vector<juce::MidiMessageMetadata> messages;
    juce::MidiBuffer out;
    std::atomic<bool> pendingReset { false }, opening { false };
    std::atomic<int> presetSeen { 0 };     // the same value once more is not a change
    std::atomic<int> zoom { kDefaultZoom };
    double rate = 48000.0, lastBpm = 120.0, lastCall = -1.0;
    FbtDisplay display;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FbtProcessor)
};
