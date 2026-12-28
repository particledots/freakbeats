#include "Controls.h"
#include <FbtFontData.h>

using namespace FbtStyle;

// ------------------------------------------------------------------------------------------------ fonts (as Anamnesis)

namespace
{
    juce::Typeface::Ptr load (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }
    struct Faces
    {
        juce::Typeface::Ptr regular = load (FbtFontData::SpaceGroteskRegular_ttf, FbtFontData::SpaceGroteskRegular_ttfSize);
        juce::Typeface::Ptr medium  = load (FbtFontData::SpaceGroteskMedium_ttf, FbtFontData::SpaceGroteskMedium_ttfSize);
        juce::Typeface::Ptr title   = load (FbtFontData::MarcellusRegular_ttf, FbtFontData::MarcellusRegular_ttfSize);
    };
    Faces& faces() { static Faces f; return f; }

    juce::Font make (juce::Typeface::Ptr face, float size, float spacing)
    {
        // If a font could not be read for any reason, fall back to the system font rather than draw nothing.
        juce::FontOptions o = face != nullptr ? juce::FontOptions (face) : juce::FontOptions();
        juce::Font f (o.withPointHeight (size));
        if (spacing > 0.0f)
            f = f.withExtraKerningFactor (spacing / f.getHeight());
        return f;
    }
}

juce::Font FbtStyle::font (float size, bool medium, float spacing) { return make (medium ? faces().medium : faces().regular, size, spacing); }
juce::Font FbtStyle::titleFont() { return make (faces().title, titleSize, 3.0f); }

namespace FbtDraw
{
    std::vector<Drawn>* recorder = nullptr;

    void put (const juce::Component& c, juce::Graphics& g, const juce::String& s, const juce::Font& f, float x, float y, juce::Colour colour,
              juce::Justification just)
    {
        textIn (g, s, f, x, y, colour, just);
        if (recorder == nullptr || s.isEmpty()) return;
        juce::GlyphArrangement ga;
        ga.addLineOfText (f, s, 0.0f, 0.0f);
        const auto ink = ga.getBoundingBox (0, -1, true);
        const float w = ink.getWidth();
        const float left = just == juce::Justification::centredLeft ? x : (just == juce::Justification::centredRight ? x - w : x - w * 0.5f);
        const float cap = f.getHeight() * 0.56f;                  // the height of the capitals
        juce::Rectangle<float> r (left, y - cap, w, cap + 1.0f);
        if (c.getParentComponent() != nullptr) r = r.translated ((float) c.getX(), (float) c.getY());
        recorder->push_back ({ s, r, c.getName() });
    }

    void lampFor (const juce::Component& c, juce::Graphics& g, float cx, float cy, bool lit, float r)
    {
        if (c.isEnabled()) { drawLamp (g, cx, cy, lit, r); return; }
        if (lit)
        {
            g.setColour (shade (c, lamp().withAlpha (0.22f)));
            g.fillEllipse (cx - r * 2.2f, cy - r * 2.2f, r * 4.4f, r * 4.4f);
            g.setColour (shade (c, lamp()));
            g.fillEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
        }
        else
        {
            g.setColour (shade (c, muted()));
            g.drawEllipse (cx - r + 0.3f, cy - r + 0.3f, r * 2.0f - 0.6f, r * 2.0f - 0.6f, 0.9f);
        }
    }

    const juce::Font& sectionFont() { static const juce::Font f = font (11.0f, false, 1.5f); return f; }
    const juce::Font& labelFont()   { static const juce::Font f = font (10.5f); return f; }
    const juce::Font& smallFont()   { static const juce::Font f = font (10.0f); return f; }
    const juce::Font& nameFont()    { static const juce::Font f = font (11.5f); return f; }
    const juce::Font& valueFont()   { static const juce::Font f = font (12.0f); return f; }
    const juce::Font& noteFont()    { static const juce::Font f = font (14.0f); return f; }
    const juce::Font& countFont()   { static const juce::Font f = font (24.0f); return f; }
}

// ------------------------------------------------------------------------------------------------ look

FbtLookAndFeel::FbtLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, menu());
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lampFill());
    setColour (juce::PopupMenu::highlightedTextColourId, text());
    setColour (juce::ComboBox::textColourId, text());
    setColour (juce::ComboBox::backgroundColourId, panel());
    setColour (juce::ComboBox::outlineColourId, gold());
    setColour (juce::ComboBox::arrowColourId, gold());
    setColour (juce::BubbleComponent::backgroundColourId, menu());
    setColour (juce::BubbleComponent::outlineColourId, gold());
    setColour (juce::TooltipWindow::textColourId, text());
    setColour (juce::Label::textColourId, text());
}

void FbtLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& slider)
{
    const auto c = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float ring = (float) juce::jmin (w, h) * 0.5f - (float) FbtKnob::kRim - 0.5f, r = ring - FbtKnob::kGap;
    juce::Path arc;
    arc.addCentredArc (c.x, c.y, ring, ring, 0.0f, start, end, true);
    g.setColour (FbtDraw::shade (slider, gold()));
    g.strokePath (arc, juce::PathStrokeType (1.4f));
    auto disc = [&] (float radius, juce::Colour fill, juce::Colour line, float lw)
    {
        g.setColour (FbtDraw::shade (slider, fill));
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (FbtDraw::shade (slider, line));
        g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, lw);
    };
    disc (r, skirt(), skirtLine(), 1.0f);
    disc (r * 0.68f, cap(), capLine(), 0.8f);

    const float a = start + pos * (end - start), sx = std::sin (a), sy = -std::cos (a);
    juce::Path p;
    p.startNewSubPath (c.x + 0.15f * r * sx, c.y + 0.15f * r * sy);
    p.lineTo (c.x + 0.62f * r * sx, c.y + 0.62f * r * sy);
    g.setColour (FbtDraw::shade (slider, pointer()));
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void FbtLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setColour (FbtDraw::shade (box, menu()));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (FbtDraw::shade (box, skirtLine()));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    juce::Path chevron;
    const float cx = (float) w - 10.0f, cy = (float) h * 0.5f;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
    chevron.lineTo (cx, cy + 2.0f);
    chevron.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (FbtDraw::shade (box, gold()));
    g.strokePath (chevron, juce::PathStrokeType (1.2f));
}

void FbtLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize (juce::BorderSize<int> (0));
    label.setBounds (0, 0, box.getWidth() - 14, box.getHeight());
    label.setFont (FbtDraw::labelFont());
}

// The text of a menu, on the same baseline as every other text of the panel.
void FbtLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    auto* box = dynamic_cast<juce::ComboBox*> (label.getParentComponent());
    if (box == nullptr) { LookAndFeel_V4::drawLabel (g, label); return; }
    FbtDraw::put (*box, g, FbtMenu::shortName (label.getText()), FbtDraw::labelFont(), 8.0f, (float) label.getHeight() * 0.5f + 4.0f,
                  FbtDraw::shade (*box, text()));
}

// ------------------------------------------------------------------------------------------------ knob, menu

FbtKnob::FbtKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, double middle)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
{
    setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
    setPopupDisplayEnabled (true, true, nullptr);
    setVelocityModeParameters (0.6, 1, 0.0, true, juce::ModifierKeys::shiftModifier);   // hold Shift for fine moves
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, *this);
    if (middle > 0.0)                                                                    // the attachment has set the ordinary range by now
    {
        juce::NormalisableRange<double> feel (getMinimum(), getMaximum(), getInterval());
        feel.setSkewForCentre (middle);
        setNormalisableRange (feel);
    }
    if (auto* p = state.getParameter (paramId))
        setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));     // double-click: back to default
}

FbtMenu::FbtMenu (juce::RangedAudioParameter& p, const juce::StringArray& items)
    : param (p), lowest (p.getNormalisableRange().start),
      attachment (p, [this] (float v) { setSelectedItemIndex (juce::roundToInt (v - lowest), juce::dontSendNotification); }, nullptr)
{
    addItemList (items, 1);
    onChange = [this] { if (getSelectedItemIndex() >= 0) attachment.setValueAsCompleteGesture (lowest + (float) getSelectedItemIndex()); };
    attachment.sendInitialUpdate();
}

juce::String FbtMenu::shortName (const juce::String& s)
{
    if (s.startsWith ("Octatonic")) return s.contains ("Whole-Half") ? "Octatonic W-H" : "Octatonic H-W";
    return s.upToFirstOccurrenceOf (" (", false, false);
}

void FbtMenu::rename (const juce::StringArray& items)
{
    const int now = getSelectedItemIndex();
    for (int i = 0; i < items.size(); ++i) changeItemText (i + 1, items[i]);
    setSelectedItemIndex (-1, juce::dontSendNotification);
    setSelectedItemIndex (now, juce::dontSendNotification);
}

void FbtPresetMenu::showPopup()
{
    juce::PopupMenu m;
    for (int i = 0; i < getNumItems(); ++i) m.addItem (i + 1, getItemText (i), true, i == getSelectedItemIndex());
    m.setLookAndFeel (&getLookAndFeel());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withItemThatMustBeVisible (getSelectedId())
                         .withInitiallySelectedItem (getSelectedId()).withMinimumWidth (getWidth()).withMaximumNumColumns (1),
                     [safe = juce::Component::SafePointer<FbtPresetMenu> (this)] (int result)
                     {
                         if (safe == nullptr) return;
                         safe->hidePopup();
                         if (result > 0) safe->chosen (result - 1);
                     });
}

void FbtPresetMenu::chosen (int i)
{
    if (i != getSelectedItemIndex()) setSelectedItemIndex (i, juce::sendNotificationSync);
    else if (onSameAgain) onSameAgain();
}

// ------------------------------------------------------------------------------------------------ lamps

FbtLamp::FbtLamp (juce::RangedAudioParameter& p, float r)
    : radius (r), attachment (p, [this] (float x) { if ((x >= 0.5f) != lit) { lit = x >= 0.5f; repaint(); } }, nullptr)
{
    attachment.sendInitialUpdate();
}
void FbtLamp::paint (juce::Graphics& g) { FbtDraw::lampFor (*this, g, (float) getWidth() * 0.5f, (float) getHeight() * 0.5f, lit, radius); }
void FbtLamp::mouseDown (const juce::MouseEvent&) { if (isEnabled()) attachment.setValueAsCompleteGesture (lit ? 0.0f : 1.0f); }

FbtIndicator::FbtIndicator (std::function<bool()> s, float r) : source (std::move (s)), radius (r)
{
    setInterceptsMouseClicks (false, false);
    look();
}
bool FbtIndicator::look()
{
    const bool now = source();
    if (now == lit) return false;
    lit = now;
    repaint();
    return true;
}
void FbtIndicator::paint (juce::Graphics& g) { drawLamp (g, (float) getWidth() * 0.5f, (float) getHeight() * 0.5f, lit, radius); }

// ------------------------------------------------------------------------------------------------ number

namespace
{
    float anchor (const juce::Component& c, juce::Justification j)
    {
        return j == juce::Justification::centredLeft ? 0.0f : (j == juce::Justification::centredRight ? (float) c.getWidth() : (float) c.getWidth() * 0.5f);
    }
}

FbtDrag::FbtDrag (juce::RangedAudioParameter& p)
    : param (p), attachment (p, [this] (float v) { value = juce::roundToInt (v); repaint(); }, nullptr)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    attachment.sendInitialUpdate();
}
void FbtDrag::mouseDown (const juce::MouseEvent&)
{
    if (! isEnabled()) return;
    dragging = true;
    dragFrom = value;
    attachment.beginGesture();
}
void FbtDrag::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const auto& r = param.getNormalisableRange();
    const float to = juce::jlimit (r.start, r.end, (float) (dragFrom + juce::roundToInt ((e.mouseDownPosition.y - e.position.y) / pixelsPerStep)));
    if (juce::roundToInt (to) != value) attachment.setValueAsPartOfGesture (to);
}
void FbtDrag::mouseUp (const juce::MouseEvent&)
{
    if (! dragging) return;
    dragging = false;
    attachment.endGesture();
}
void FbtDrag::mouseDoubleClick (const juce::MouseEvent&)
{
    if (isEnabled()) attachment.setValueAsCompleteGesture (param.convertFrom0to1 (param.getDefaultValue()));
}

FbtNumber::FbtNumber (juce::RangedAudioParameter& p, juce::Justification j, std::function<juce::String (int)> t) : FbtDrag (p), just (j), toText (std::move (t)) {}
void FbtNumber::paint (juce::Graphics& g)
{
    FbtDraw::put (*this, g, toText ? toText (value) : juce::String (value), FbtDraw::valueFont(), anchor (*this, just), (float) getHeight() * 0.5f + 4.0f,
                  FbtDraw::shade (*this, text()), just);
}

FbtGate::FbtGate (FbtProcessor& p, juce::RangedAudioParameter& q, int r, int l) : FbtDrag (q), proc (p), ring (r), light (l) { look(); }
bool FbtGate::look()
{
    const auto now = FbtParams::noteName (freaks::gatePitch (ring, light, proc.getReader().read()));
    const bool on = proc.getDisplay().sounding[ring].load() == light;
    if (now == note && on == lit) return false;
    note = now;
    lit = on;
    repaint();
    return true;
}
void FbtGate::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.6f);
    const float base = (float) getHeight() * 0.5f;
    g.setColour (FbtDraw::shade (*this, lit ? lampFill() : panel()));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (FbtDraw::shade (*this, lit ? lamp() : gold()));
    g.drawRoundedRectangle (r, 6.0f, 1.1f);
    FbtDraw::put (*this, g, "gate " + juce::String (light + 1), FbtDraw::smallFont(), 10.0f, base + 3.6f, FbtDraw::shade (*this, lit ? text() : muted()));
    FbtDraw::put (*this, g, note, FbtDraw::noteFont(), (float) getWidth() - 10.0f, base + 5.0f, FbtDraw::shade (*this, text()), juce::Justification::centredRight);
}

// ------------------------------------------------------------------------------------------------ pictures

FbtMeter::FbtMeter (FbtProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); look(); }
bool FbtMeter::look()
{
    const auto& d = proc.getDisplay();
    const float now = d.running.load() ? d.balance.load() : 0.0f;
    if (juce::approximatelyEqual (now, shown)) return false;
    shown = now;
    repaint();
    return true;
}
void FbtMeter::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), mid = w * 0.5f, cy = (float) getHeight() * 0.5f;
    g.setColour (skirtLine());
    g.fillRoundedRectangle (0.0f, cy - 1.5f, w, 3.0f, 1.5f);
    if (std::abs (shown) < 1.0e-9f) return;
    // Even the smallest difference shows a little.
    const float x = mid + (shown > 0.0f ? 1.0f : -1.0f) * juce::jmax (3.0f, std::sqrt (std::abs (shown)) * (mid - 1.0f));
    g.setColour (lamp());
    g.fillRoundedRectangle (juce::jmin (mid, x), cy - 1.5f, std::abs (x - mid), 3.0f, 1.5f);
}

FbtKeyboard::FbtKeyboard (FbtProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); look(); }
bool FbtKeyboard::look()
{
    const auto s = proc.getReader().read();
    const unsigned fromKey = freaks::allowedNotes (s.scale);
    unsigned now = 0;
    for (int i = 0; i < 12; ++i) if ((fromKey >> i) & 1u) now |= 1u << ((i + s.key) % 12);
    if (now == shown) return false;
    shown = now;
    repaint();
    return true;
}
void FbtKeyboard::paint (juce::Graphics& g)
{
    static constexpr int white[7] = { 0, 2, 4, 5, 7, 9, 11 }, black[5] = { 1, 3, 6, 8, 10 }, after[5] = { 0, 1, 3, 4, 5 };
    auto key = [&] (juce::Rectangle<float> r, juce::Colour fill, float lampY, int note)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (gold());
        g.drawRoundedRectangle (r, 2.0f, 0.8f);
        if (((shown >> note) & 1u) != 0) drawLamp (g, r.getCentreX(), lampY, true, 3.0f);
    };
    constexpr float w = 23.4f;
    for (int i = 0; i < 7; ++i) key ({ 1.0f + w * (float) i, 1.0f, w - 1.5f, 70.0f }, panel(), 59.0f, white[i]);
    for (int i = 0; i < 5; ++i) key ({ 1.0f + w * (float) (after[i] + 1) - 7.5f, 1.0f, 14.0f, 42.0f }, skirt(), 32.0f, black[i]);
}

// ------------------------------------------------------------------------------------------------ texts

FbtWord::FbtWord (juce::String s, const juce::Font& f, juce::Colour c, juce::Justification j) : text (std::move (s)), font (f), colour (c), just (j)
{
    setInterceptsMouseClicks (false, false);
}
void FbtWord::paint (juce::Graphics& g) { FbtDraw::put (*this, g, text, font, anchor (*this, just), (float) getHeight() - 4.0f, FbtDraw::shade (*this, colour), just); }

FbtText::FbtText (std::function<juce::String()> s, const juce::Font& f, juce::Colour c, juce::Justification j)
    : source (std::move (s)), font (f), colour (c), just (j)
{
    setInterceptsMouseClicks (false, false);
    look();
}
bool FbtText::look()
{
    const auto now = source();
    if (now == text) return false;
    text = now;
    repaint();
    return true;
}
void FbtText::paint (juce::Graphics& g) { FbtDraw::put (*this, g, text, font, anchor (*this, just), (float) getHeight() - 4.0f, FbtDraw::shade (*this, colour), just); }
