// The Freaks Beat panel. Laid out at 900 x 790 units like the approved draft (2026-12-27) and scaled to the window by the Zoom
// menu (75% to 200%). Built like Quids Axonanon's.
//
// Drawing is split so the panel stays light to draw:
//   - the fixed artwork (frames, titles, labels, rings, flow lines) is a child component drawn once into a stored picture
//     (redrawn only when the window opens or the zoom changes);
//   - 30 times a second the live parts (lights, gates, the count, values, the place in the song) look at the plugin, and each
//     redraws itself only if what it shows has changed.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"

class FbtPanel : public juce::Component, private juce::Timer
{
public:
    explicit FbtPanel (FbtProcessor&);
    ~FbtPanel() override;

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }

    // For the check program.
    juce::Component& getBackdrop() { return backdrop; }
    FbtIndicator& getLight (int ring, int light) { return *lights[(size_t) (ring * 4 + light)]; }
    FbtGate& getGate (int ring, int light) { return *gates[(size_t) (ring * 4 + light)]; }
    FbtIndicator& getBit (int i) { return *bits[(size_t) i]; }
    FbtKeyboard& getKeyboard() { return *keyboard; }
    FbtMeter& getMeter() { return *meter; }
    juce::String placeText() const { return place->shown(); }
    juce::String countText() const { return countShown->shown(); }
    juce::String wayText() const { return way->shown(); }
    static juce::Point<int> lightAt (int ring, int light);     // the middle of a light
    juce::Array<juce::Rectangle<int>> liveAreas() const;       // everything that can change by itself
    int tick();                                                // what the timer does; returns how many parts were redrawn

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (FbtPanel& p) : owner (p) { setName ("artwork"); }
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        FbtPanel& owner;
    };
    using Group = std::vector<juce::Component*>;

    void timerCallback() override { tick(); }
    juce::RangedAudioParameter& param (const juce::String& id);
    template <typename T> T& own (T* c, const juce::String& id, juce::Rectangle<int> r);
    FbtKnob& knob (const juce::String& id, int cx, int cy, int skirt);
    FbtMenu& menu (const juce::String& id, const juce::StringArray& items, int x, int y, int w);
    FbtLamp& lampAt (const juce::String& id, int cx, int cy);
    FbtNumber& number (const juce::String& id, juce::Rectangle<int> r, juce::Justification, std::function<juce::String (int)> = {});
    FbtWord& word (const juce::String&, float x, float baseline, const juce::Font&, juce::Colour, juce::Justification = juce::Justification::centredLeft);
    FbtText& text (std::function<juce::String()>, juce::Rectangle<int> r, const juce::Font&, juce::Colour, juce::Justification = juce::Justification::centred);
    void updateDims();
    void paintBackdrop (juce::Graphics&);

    FbtProcessor& proc;
    FbtLookAndFeel lnf;
    Backdrop backdrop { *this };
    std::vector<std::unique_ptr<juce::Component>> parts;
    std::vector<Live*> live;
    juce::ComboBox zoomMenu;
    std::vector<FbtIndicator*> lights, bits;
    std::vector<FbtGate*> gates;
    FbtKeyboard* keyboard = nullptr;
    FbtMeter* meter = nullptr;
    FbtText *place = nullptr, *countShown = nullptr, *way = nullptr;
    Group clockParts[2], fineParts[2], freeParts[2], keysParts[2], lateParts, ringParts[4];
};

class FbtEditor : public juce::AudioProcessorEditor
{
public:
    explicit FbtEditor (FbtProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    FbtPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);

private:
    FbtProcessor& proc;
    FbtPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FbtEditor)
};
