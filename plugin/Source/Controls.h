// The panel's own controls: knobs, menus, lamps, number fields, the lights and gates, live texts, and the look of menus and
// pop-ups. Built on Quids Axonanon's (themselves Anamnesis 0.3.1's), drawn as in the draft approved on 2026-12-27.

#pragma once

#include "PluginProcessor.h"
#include "Style.h"

#include <functional>
#include <vector>

namespace FbtDraw
{
    // Every text on the panel is drawn through here, so the check program can list them and prove that each fits and none
    // touches another. x, y are inside `c`; the list holds panel units.
    struct Drawn { juce::String text; juce::Rectangle<float> area; juce::String where; };
    extern std::vector<Drawn>* recorder;                    // null except in the check program
    void put (const juce::Component& c, juce::Graphics&, const juce::String&, const juce::Font&, float x, float y, juce::Colour,
              juce::Justification = juce::Justification::centredLeft);

    // A disabled control is drawn in dimmed colours (not through a transparency layer, which costs far more to draw).
    inline juce::Colour shade (const juce::Component& c, juce::Colour colour) { return c.isEnabled() ? colour : colour.withMultipliedAlpha (FbtStyle::dimAlpha); }
    void lampFor (const juce::Component& c, juce::Graphics&, float cx, float cy, bool lit, float r);

    const juce::Font& sectionFont();    // section titles
    const juce::Font& labelFont();      // control labels and menus (10.5)
    const juce::Font& smallFont();      // values and notes (10)
    const juce::Font& nameFont();       // the rings' names (11.5)
    const juce::Font& valueFont();      // octave, velocity, channel (12)
    const juce::Font& noteFont();       // a gate's note (14)
    const juce::Font& countFont();      // the count (24)
}

class FbtLookAndFeel : public juce::LookAndFeel_V4
{
public:
    FbtLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return FbtDraw::labelFont(); }
    juce::Font getPopupMenuFont() override { return FbtStyle::font (13.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override { return FbtStyle::font (13.0f); }
    juce::Font getLabelFont (juce::Label&) override { return FbtDraw::labelFont(); }
    void drawLabel (juce::Graphics&, juce::Label&) override;
};

// Anything that looks at the plugin 30 times a second and redraws itself only when what it shows has changed.
struct Live
{
    virtual ~Live() = default;
    virtual bool look() = 0;            // true: something changed (and it has asked to be redrawn)
};

// A knob bound to one parameter: a cream cap on a black skirt inside its gold range arc. The arc ends kRim units from the
// component's edge; the skirt's radius is (width / 2 - kRim - kGap).
class FbtKnob : public juce::Slider
{
public:
    // middle: the value at the middle of the knob's travel (0 = the ordinary middle). Only the knob's feel, not the control.
    FbtKnob (juce::AudioProcessorValueTreeState&, const juce::String& paramId, double middle = 0.0);
    static constexpr int kRim = 1;
    static constexpr float kGap = 4.5f;
    static int sizeFor (int skirt) { return 2 * (skirt + 6); }
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A menu bound to one parameter: item i is the parameter's lowest value + i.
class FbtMenu : public juce::ComboBox
{
public:
    FbtMenu (juce::RangedAudioParameter&, const juce::StringArray& items);
    void rename (const juce::StringArray& items);           // the same entries under other names
    static constexpr float textRoom (float width) { return width - 26.0f; }
    // What the closed menu shows: the long scale names in short ("Double Harmonic"); the open menu has them in full.
    static juce::String shortName (const juce::String&);
private:
    juce::RangedAudioParameter& param;
    const float lowest;
    juce::ParameterAttachment attachment;
};

// The Preset menu: choosing the entry already shown loads it again (to undo changes).
class FbtPresetMenu : public FbtMenu
{
public:
    FbtPresetMenu (juce::RangedAudioParameter& p, const juce::StringArray& items) : FbtMenu (p, items) {}
    std::function<void()> onSameAgain;
    void showPopup() override;
    void chosen (int itemIndex);                            // what picking an entry does
};

// An on / off lamp bound to a switch.
class FbtLamp : public juce::Component
{
public:
    FbtLamp (juce::RangedAudioParameter&, float radius);
    void paint (juce::Graphics&) override;
    void enablementChanged() override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    bool isLit() const { return lit; }
private:
    const float radius;
    bool lit = false;
    juce::ParameterAttachment attachment;
};

// Something to drag up or down (double-click: its default): 5 units a step.
class FbtDrag : public juce::Component
{
public:
    explicit FbtDrag (juce::RangedAudioParameter&);
    void enablementChanged() override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    static constexpr float pixelsPerStep = 5.0f;
protected:
    juce::RangedAudioParameter& param;
    int value = 0;
private:
    int dragFrom = 0;
    bool dragging = false;
    juce::ParameterAttachment attachment;
};

// A number: octave, velocity, MIDI channel, Starts late.
class FbtNumber : public FbtDrag
{
public:
    FbtNumber (juce::RangedAudioParameter&, juce::Justification, std::function<juce::String (int)> asText);
    void paint (juce::Graphics&) override;
private:
    const juce::Justification just;
    const std::function<juce::String (int)> toText;
};

// One of the sixteen gates: its note, lit while the ring plays it.
class FbtGate : public FbtDrag, public Live
{
public:
    FbtGate (FbtProcessor&, juce::RangedAudioParameter&, int ring, int light);
    void paint (juce::Graphics&) override;
    bool look() override;
    bool isLit() const { return lit; }
    const juce::String& shown() const { return note; }
private:
    FbtProcessor& proc;
    const int ring, light;
    bool lit = false;
    juce::String note;
};

// A lamp that shows something of the plugin: a light of a ring, a bit of the count.
class FbtIndicator : public juce::Component, public Live
{
public:
    FbtIndicator (std::function<bool()>, float radius);
    void paint (juce::Graphics&) override;
    bool look() override;
    bool isLit() const { return lit; }
private:
    std::function<bool()> source;
    const float radius;
    bool lit = false;
};

// Which input is faster, and by how much: a bar from the middle, to the left for IN 1 and to the right for IN 2.
class FbtMeter : public juce::Component, public Live
{
public:
    explicit FbtMeter (FbtProcessor&);
    void paint (juce::Graphics&) override;
    bool look() override;
    float amount() const { return shown; }
private:
    FbtProcessor& proc;
    float shown = 0.0f;
};

// One octave of keys: a blue lamp on every note the gates may play.
class FbtKeyboard : public juce::Component, public Live
{
public:
    explicit FbtKeyboard (FbtProcessor&);
    void paint (juce::Graphics&) override;
    bool look() override;
    unsigned lit() const { return shown; }                  // one bit per note, C = bit 0
private:
    FbtProcessor& proc;
    unsigned shown = 0;
};

// A fixed word that dims together with its control.
class FbtWord : public juce::Component
{
public:
    FbtWord (juce::String, const juce::Font&, juce::Colour, juce::Justification);
    void paint (juce::Graphics&) override;
    void enablementChanged() override { repaint(); }
private:
    const juce::String text;
    const juce::Font font;
    const juce::Colour colour;
    const juce::Justification just;
};

// A text that follows the plugin (knob values, note names, the place in the song).
class FbtText : public juce::Component, public Live
{
public:
    FbtText (std::function<juce::String()>, const juce::Font&, juce::Colour, juce::Justification);
    void paint (juce::Graphics&) override;
    void enablementChanged() override { repaint(); }
    bool look() override;
    const juce::String& shown() const { return text; }
private:
    std::function<juce::String()> source;
    const juce::Font font;
    juce::Colour colour;
    juce::Justification just;
    juce::String text;
};
