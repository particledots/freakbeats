#include "PluginEditor.h"

using namespace FbtStyle;
using namespace FbtDraw;

// ------------------------------------------------------------------------------------------------ the layout (units)

namespace
{
    constexpr auto kLeft = juce::Justification::centredLeft, kMid = juce::Justification::centred, kRight = juce::Justification::centredRight;

    struct Frame { float x, y, w, h; const char* title; float titleX; };
    constexpr Frame kRingsFrame { 16, 62, 204, 508, "RINGS", 32 },   kGatesFrame { 232, 62, 436, 508, "GATES", 248 },
                    kNotesFrame { 680, 62, 204, 300, "NOTES", 696 }, kTiming { 680, 380, 204, 190, "TIMING", 696 },
                    kIn1 { 16, 614, 340, 160, "IN 1", 32 },          kCount { 374, 614, 152, 160, "COUNT", 390 }, kIn2 { 544, 614, 340, 160, "IN 2", 560 };

    constexpr int kMenuH = 20, kRingX = 450, kArm = 30, kGateW = 96, kGateH = 30;
    constexpr float kRingR = 42.4f;                                     // so that the lights, 30 units each way, sit on the circle
    constexpr int ringY (int r) { return 126 + 124 * r; }
    constexpr int inX (int i) { return i == 0 ? 16 : 544; }
    constexpr int bitX (int i) { return 483 - 22 * i; }

    void line (juce::Graphics& g, std::initializer_list<juce::Point<float>> pts, bool arrow, float width = 1.3f)
    {
        const std::vector<juce::Point<float>> v (pts);
        juce::Path p;
        p.startNewSubPath (v[0]);
        for (size_t i = 1; i < v.size(); ++i) p.lineTo (v[i]);
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (width));
        if (! arrow) return;
        const auto a = v[v.size() - 2], b = v.back();
        const float an = std::atan2 (b.y - a.y, b.x - a.x);
        juce::Path t;
        t.addTriangle (b, { b.x - 7.0f * std::cos (an - 0.45f), b.y - 7.0f * std::sin (an - 0.45f) }, { b.x - 7.0f * std::cos (an + 0.45f), b.y - 7.0f * std::sin (an + 0.45f) });
        g.fillPath (t);
    }

    juce::StringArray lowestNotes()
    {
        juce::StringArray a;
        for (int i = FbtParams::kLowestFrom; i <= FbtParams::kLowestTo; ++i) a.add (FbtParams::noteName (i));
        return a;
    }
    const juce::String minus = juce::String::fromUTF8 ("\xe2\x88\x92");
    juce::String signedText (int v) { return v > 0 ? "+" + juce::String (v) : (v < 0 ? minus + juce::String (-v) : juce::String ("0")); }
}

// ------------------------------------------------------------------------------------------------ building the panel

juce::RangedAudioParameter& FbtPanel::param (const juce::String& id)
{
    auto* p = proc.getValueTreeState().getParameter (id);
    jassert (p != nullptr);
    return *p;
}

template <typename T> T& FbtPanel::own (T* c, const juce::String& id, juce::Rectangle<int> r)
{
    parts.emplace_back (c);
    c->setBounds (r);
    c->setComponentID (id);
    c->setName (id);
    addAndMakeVisible (*c);
    if (auto* l = dynamic_cast<Live*> (c)) live.push_back (l);
    return *c;
}

FbtKnob& FbtPanel::knob (const juce::String& id, int cx, int cy, int skirt)
{
    return own (new FbtKnob (proc.getValueTreeState(), id), id, juce::Rectangle<int> (FbtKnob::sizeFor (skirt), FbtKnob::sizeFor (skirt)).withCentre ({ cx, cy }));
}
FbtMenu& FbtPanel::menu (const juce::String& id, const juce::StringArray& items, int x, int y, int w)
{
    return own (new FbtMenu (param (id), items), id, { x, y, w, kMenuH });
}
FbtLamp& FbtPanel::lampAt (const juce::String& id, int cx, int cy)
{
    return own (new FbtLamp (param (id), 4.0f), id, juce::Rectangle<int> (20, 20).withCentre ({ cx, cy }));
}
FbtNumber& FbtPanel::number (const juce::String& id, juce::Rectangle<int> r, juce::Justification j, std::function<juce::String (int)> asText)
{
    return own (new FbtNumber (param (id), j, std::move (asText)), id, r);
}
FbtWord& FbtPanel::word (const juce::String& s, float x, float baseline, const juce::Font& f, juce::Colour c, juce::Justification j)
{
    const int w = (int) std::ceil (widthOf (s, f)) + 4, ix = juce::roundToInt (x), b = juce::roundToInt (baseline);
    return own (new FbtWord (s, f, c, j), "word " + s, { j == kLeft ? ix : (j == kRight ? ix - w : ix - w / 2), b - 12, w, 16 });
}
// r: x, baseline, width, unused. The text stands on the baseline.
FbtText& FbtPanel::text (std::function<juce::String()> source, juce::Rectangle<int> r, const juce::Font& f, juce::Colour c, juce::Justification j)
{
    const int up = juce::jmax (14, juce::roundToInt (f.getHeight()));
    return own (new FbtText (std::move (source), f, c, j), "text", { r.getX(), r.getY() - up, r.getWidth(), up + 4 });
}

juce::Point<int> FbtPanel::lightAt (int ring, int light)
{
    const int at = freaks::placeOf (ring, light);
    const bool right = at == freaks::topRight || at == freaks::bottomRight, low = at == freaks::bottomLeft || at == freaks::bottomRight;
    return { kRingX + (right ? kArm : -kArm), ringY (ring) + (low ? kArm : -kArm) };
}

FbtPanel::FbtPanel (FbtProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);
    using namespace FbtParams;
    const auto& d = proc.getDisplay();
    const auto cream = FbtStyle::text();

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // ---- header
    for (int i = 0; i < FbtProcessor::kNumZooms; ++i)
        zoomMenu.addItem (juce::String (juce::roundToInt (FbtProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (808, 17, 76, kMenuH);
    zoomMenu.setName ("zoom");
    zoomMenu.setComponentID ("zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);
    own (new FbtPresetMenu (param (preset), presetNames), preset, { 58, 17, 130, kMenuH }).onSameAgain = [this] { proc.loadPreset(); };

    // ---- the rings: their voices at the left, the lights and gates in the middle. A ring that is off is dimmed; its lights go on.
    for (int r = 0; r < 4; ++r)
    {
        const int cy = ringY (r);
        lampAt (on[r], 36, cy - 34);
        auto& group = ringParts[r];
        const char* names[3] = { "Octave", "Velocity", "Channel" };
        const char* ids[3] = { octave[r], velocity[r], channel[r] };
        for (int k = 0; k < 3; ++k)
        {
            group.push_back (&word (names[k], (float) (52 + 66 * k), (float) (cy + 12), smallFont(), cream, kMid));
            group.push_back (&number (ids[k], { 52 + 66 * k - 18, cy + 17, 36, 20 }, kMid, k == 0 ? std::function<juce::String (int)> (signedText) : nullptr));
        }
        for (int l = 0; l < 4; ++l)
        {
            const auto at = lightAt (r, l);
            lights.push_back (&own (new FbtIndicator ([&d, r, l] { return d.running.load() && freaks::lightAt (r, d.count.load()) == l; }, 5.6f),
                                    "live light " + juce::String (r + 1) + " " + juce::String (l + 1), juce::Rectangle<int> (28, 28).withCentre (at)));
            const char* id = gate[r * 4 + l];
            gates.push_back (&own (new FbtGate (proc, param (id), r, l), id, { at.x < kRingX ? 254 : 550, at.y - kGateH / 2, kGateW, kGateH }));
            group.push_back (gates.back());
        }
    }

    // ---- notes
    menu (scale, scaleNames(), 740, 80, 132);
    menu (key, keyNames, 740, 110, 60);
    menu (lowest, lowestNotes(), 740, 140, 74);
    menu (range, rangeNames, 740, 170, 100);
    keyboard = &own (new FbtKeyboard (proc), "scope notes", { 699, 233, 166, 73 });

    // ---- timing
    menu (restart, restartNames, 768, 398, 104);
    menu (fastest, fastestNames, 768, 428, 104);
    menu (length, lengthNames, 768, 458, 104);
    place = &text ([&d]() -> juce::String
    {
        if (! d.running.load()) return "runs while Logic plays";
        const int n = d.nextRestart.load();
        return "Bar " + juce::String (d.bar.load()) + (n != 0 ? ", next restart: bar " + juce::String (n) : juce::String (", no restart"));
    }, { 686, 508, 192, 0 }, smallFont(), muted());

    // ---- the two inputs. What the source does not use is dimmed.
    for (int i = 0; i < 2; ++i)
    {
        const int x = inX (i);
        const float fx = (float) x;
        menu (source[i], sourceNames, x + 66, 632, 116);
        clockParts[i].push_back (&word ("Clock", fx + 16.0f, 674.0f, labelFont(), cream));
        clockParts[i].push_back (&menu (clocking[i], clockNames, x + 66, 660, 116));
        keysParts[i].push_back (&word ("Keys", fx + 16.0f, 702.0f, labelFont(), cream));
        keysParts[i].push_back (&menu (keys[i], keysNames, x + 66, 688, 116));
        fineParts[i].push_back (&knob (fine[i], x + 226, 672, 16));
        fineParts[i].push_back (&word ("Fine", fx + 226.0f, 712.0f, labelFont(), cream, kMid));
        auto* f = &param (fine[i]);
        fineParts[i].push_back (&text ([f] { return fineText (juce::roundToInt (f->convertFrom0to1 (f->getValue()))).replace ("-", minus); }, { x + 196, 727, 60, 0 }, smallFont(), muted()));
        freeParts[i].push_back (&knob (freeRate[i], x + 296, 672, 16));
        freeParts[i].push_back (&word ("Free rate", fx + 296.0f, 712.0f, labelFont(), cream, kMid));
        auto* h = &param (freeRate[i]);
        freeParts[i].push_back (&text ([h] { return freeText (juce::roundToInt (h->convertFrom0to1 (h->getValue()))); }, { x + 262, 727, 68, 0 }, smallFont(), muted()));
    }
    lateParts.push_back (&word ("Starts late", 560.0f, 744.0f, labelFont(), cream));
    lateParts.push_back (&number (late, { 624, 730, 40, 20 }, kLeft, [] (int v) { return juce::String (v) + "%"; }));

    // ---- the count
    countShown = &text ([&d] { return d.running.load() ? juce::String (d.count.load()) : juce::String(); }, { 420, 664, 60, 0 }, countFont(), cream);
    for (int i = 0; i < 4; ++i)
        bits.push_back (&own (new FbtIndicator ([&d, i] { return d.running.load() && ((d.count.load() >> i) & 1) != 0; }, 4.0f),
                              "live bit " + juce::String (1 << i), juce::Rectangle<int> (20, 20).withCentre ({ bitX (i), 682 })));
    meter = &own (new FbtMeter (proc), "live meter", { 396, 718, 108, 8 });
    way = &text ([&d]() -> juce::String
    {
        if (! d.running.load()) return {};
        const int w = d.way.load();
        return w < 0 ? "both stand still" : (w == 0 ? "matched: no turning" : (w == 1 ? "IN 1 faster: anticlockwise" : "IN 2 faster: clockwise"));
    }, { 377, 759, 146, 0 }, smallFont(), muted());

    updateDims();
    startTimerHz (30);
}

FbtPanel::~FbtPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

// A control that does nothing at the moment is dimmed.
void FbtPanel::updateDims()
{
    const auto s = proc.getReader().read();
    auto set = [] (Group& group, bool live_) { for (auto* c : group) c->setEnabled (live_); };              // a disabled control draws itself dimmed
    for (int i = 0; i < 2; ++i)
    {
        set (clockParts[i], s.source[i] == freaks::sourceClock);
        set (freeParts[i], s.source[i] == freaks::sourceFree);
        set (fineParts[i], s.source[i] != freaks::sourceKeys);
        set (keysParts[i], s.source[i] == freaks::sourceKeys);
    }
    set (lateParts, s.source[1] != freaks::sourceKeys);
    for (int i = 0; i < 4; ++i) set (ringParts[i], s.on[i]);
}

int FbtPanel::tick()
{
    updateDims();
    int n = 0;
    for (auto* l : live) n += l->look() ? 1 : 0;
    return n;
}

juce::Array<juce::Rectangle<int>> FbtPanel::liveAreas() const
{
    juce::Array<juce::Rectangle<int>> a;
    for (auto* l : live) a.add (dynamic_cast<juce::Component*> (l)->getBounds());
    return a;
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void FbtPanel::paintBackdrop (juce::Graphics& g)
{
    const auto& c = backdrop;
    const auto cream = FbtStyle::text();
    auto label = [&] (const juce::String& s, float x, float y, juce::Justification j = kLeft) { put (c, g, s, labelFont(), x, y, cream, j); };
    auto small = [&] (const juce::String& s, float x, float y, juce::Justification j = kMid) { put (c, g, s, smallFont(), x, y, muted(), j); };

    g.setColour (panel());
    g.fillRoundedRectangle (backdrop.getLocalBounds().toFloat(), 12.0f);

    // ---- header
    put (c, g, juce::String (JucePlugin_Name).toUpperCase(), titleFont(), 450.0f, titleBaseline, goldText(), kMid);
    g.setColour (gold());
    g.fillRect (205.0f, 26.55f, ornamentLeftEnd - 205.0f, 0.9f);
    g.fillRect (ornamentRightStart, 26.55f, 760.0f - ornamentRightStart, 0.9f);
    label ("Preset", 18.0f, 31.0f);
    label ("Zoom", 772.0f, 31.0f);

    // ---- section frames, each with its title set into the top line
    for (const auto& f : { kRingsFrame, kGatesFrame, kNotesFrame, kTiming, kIn1, kCount, kIn2 })
    {
        g.setColour (gold());
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 6.0f, 0.9f);
        g.setColour (panel());
        g.fillRect (f.titleX - 6.0f, f.y - 6.0f, widthOf (f.title, sectionFont()) + 12.0f, 12.0f);
        put (c, g, f.title, sectionFont(), f.titleX, f.y + 4.0f, goldText());
    }

    // ---- flow lines: the inputs count, the count moves the rings, the scale gives the gates their notes
    line (g, { { 356, 694 }, { 374, 694 } }, true);
    line (g, { { 544, 694 }, { 526, 694 } }, true);
    line (g, { { 450, 614 }, { 450, 570 } }, true);
    line (g, { { 680, 212 }, { 668, 212 } }, true);

    // ---- the rings
    static const char* const names[4] = { "Main", "Half speed", "Diagonal", "Bursts" };
    static const char* const what[4] = { "one light on every second count", "the same turn at half the speed", "jumps across, then the other pair", "runs for 8 counts, rests for 8" };
    for (int r = 0; r < 4; ++r)
    {
        const float cx = (float) kRingX, cy = (float) ringY (r), a = (float) kArm;
        if (r > 0)
        {
            g.setColour (skirtLine());
            g.fillRect (30.0f, cy - 62.5f, 176.0f, 1.0f);
            g.fillRect (246.0f, cy - 62.5f, 408.0f, 1.0f);
        }
        put (c, g, names[r], nameFont(), 50.0f, cy - 30.0f, cream);
        small (what[r], 32.0f, cy - 12.0f, kLeft);
        g.setColour (gold());
        g.drawEllipse (cx - kRingR, cy - kRingR, 2.0f * kRingR, 2.0f * kRingR, 1.6f);
        g.drawLine (cx - a, cy - a, cx + a, cy + a, 1.3f);
        g.drawLine (cx + a, cy - a, cx - a, cy + a, 1.3f);
        for (int l = 0; l < 4; ++l)
        {
            const auto at = lightAt (r, l).toFloat();
            line (g, { at, { at.x < cx ? 350.0f : 550.0f, at.y } }, false, 1.1f);
            g.setColour (panel());
            g.fillEllipse (at.x - 8.5f, at.y - 8.5f, 17.0f, 17.0f);
            g.setColour (gold());
            g.drawEllipse (at.x - 8.5f, at.y - 8.5f, 17.0f, 17.0f, 1.0f);
        }
    }

    // ---- notes, timing
    label ("Scale", 696, 94);
    label ("Key", 696, 124);
    label ("Lowest", 696, 154);
    label ("Range", 696, 184);
    label ("Notes the gates may play", 782, 222, kMid);
    small ("Drag a gate to give it another", 782, 326);
    small ("note of the scale.", 782, 340);
    label ("Restart", 696, 412);
    label ("Fastest", 696, 442);
    label ("Length", 696, 472);
    small ("Fastest: no ring plays more", 782, 532);
    small ("than one note in this time.", 782, 546);

    // ---- the inputs, the count
    label ("Source", 32, 646);
    label ("Source", 560, 646);
    small ("each cycle counts up twice", 32, 761, kLeft);
    small ("each cycle counts down twice", 560, 761, kLeft);
    for (int i = 0; i < 4; ++i) small (juce::String (1 << i), (float) bitX (i), 702);
    small ("IN 1", 396, 740, kLeft);
    small ("IN 2", 504, 740, kRight);
}

// ================================================================================================ editor

FbtEditor::FbtEditor (FbtProcessor& p) : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void FbtEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = FbtProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void FbtEditor::paint (juce::Graphics& g) { g.fillAll (window()); }

void FbtEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) panelW));
}
