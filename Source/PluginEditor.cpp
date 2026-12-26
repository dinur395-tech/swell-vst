#include "PluginEditor.h"
#include <cmath>

// Ice White look (mockup C): light grey Apple-style panel, huge central knob
// with cyan/blue ring, blue swell display above, FX toggles at the bottom.
namespace
{
const juce::Colour bgTop      { 0xfff7f8fa };
const juce::Colour bgBottom   { 0xffe3e7ec };
const juce::Colour ink        { 0xff1c2430 };
const juce::Colour muted      { 0xff7a8794 };
const juce::Colour cyan       { 0xff00b7eb };
const juce::Colour blue       { 0xff0071e3 };
const juce::Colour card       { 0xffffffff };
const juce::Colour line       { 0xffd4dbe2 };

struct SwellLookAndFeel : juce::LookAndFeel_V4
{
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float startAngle, float endAngle,
                           juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
        auto centre = bounds.getCentre();
        float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        bool big = slider.getName() == "amount";

        // soft shadow + white knob body
        g.setColour (juce::Colours::black.withAlpha (0.10f));
        g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2)
                           .withCentre (centre.translated (0, radius * 0.06f)));
        juce::ColourGradient body (juce::Colours::white, centre.x, centre.y - radius,
                                   juce::Colour (0xffe8edf2), centre.x, centre.y + radius, false);
        g.setGradientFill (body);
        g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre (centre));
        g.setColour (line);
        g.drawEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre (centre), 1.2f);

        // cyan/blue value ring
        float ringR = radius - (big ? 10.0f : 5.0f);
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, endAngle, true);
        value.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle,
                             startAngle + pos * (endAngle - startAngle), true);
        g.setColour (juce::Colour (0xffdbe6f0));
        g.strokePath (track, juce::PathStrokeType (big ? 7.0f : 4.0f,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
        juce::ColourGradient ring (cyan, centre.x - ringR, centre.y + ringR,
                                   blue, centre.x + ringR, centre.y - ringR, false);
        g.setGradientFill (ring);
        g.strokePath (value, juce::PathStrokeType (big ? 7.0f : 4.0f,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        // pointer
        float angle = startAngle + pos * (endAngle - startAngle);
        auto p1 = centre.getPointOnCircumference (ringR - (big ? 16.0f : 9.0f), angle);
        auto p2 = centre.getPointOnCircumference (ringR - (big ? 30.0f : 15.0f), angle);
        g.setColour (ink);
        g.drawLine ({ p1, p2 }, big ? 4.0f : 2.5f);
    }
};
} // namespace

SwellAudioProcessorEditor::SwellAudioProcessorEditor (SwellAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    static SwellLookAndFeel lf;
    setLookAndFeel (&lf);

    auto setupKnob = [this] (juce::Slider& s, const juce::String& name)
    {
        s.setName (name);
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (s);
    };
    setupKnob (amountKnob, "amount");
    setupKnob (mixKnob, "mix");
    setupKnob (reverbKnob, "reverb");
    setupKnob (toneKnob, "tone");
    setupKnob (bpmKnob, "bpm");

    auto& apvts = processor.apvts;
    amountAtt = std::make_unique<SliderAtt> (apvts, "amount", amountKnob);
    mixAtt    = std::make_unique<SliderAtt> (apvts, "mix", mixKnob);
    reverbAtt = std::make_unique<SliderAtt> (apvts, "reverb", reverbKnob);
    toneAtt   = std::make_unique<SliderAtt> (apvts, "tone", toneKnob);
    bpmAtt    = std::make_unique<SliderAtt> (apvts, "bpm", bpmKnob);

    auto setupToggle = [this] (juce::TextButton& b)
    {
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonColourId, card);
        b.setColour (juce::TextButton::buttonOnColourId, blue);
        b.setColour (juce::TextButton::textColourOffId, ink);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (b);
    };
    for (auto* b : { &captureBtn, &loopBtn, &phoneBtn, &chorusBtn, &driveBtn, &tremoloBtn })
        setupToggle (*b);

    captureAtt = std::make_unique<ButtonAtt> (apvts, "capture", captureBtn);
    loopAtt    = std::make_unique<ButtonAtt> (apvts, "loop", loopBtn);
    phoneAtt   = std::make_unique<ButtonAtt> (apvts, "phone", phoneBtn);
    chorusAtt  = std::make_unique<ButtonAtt> (apvts, "chorus", chorusBtn);
    driveAtt   = std::make_unique<ButtonAtt> (apvts, "drive", driveBtn);
    tremoloAtt = std::make_unique<ButtonAtt> (apvts, "tremolo", tremoloBtn);

    for (auto* b : { &triggerBtn, &randomBtn })
    {
        b->setColour (juce::TextButton::buttonColourId, ink);
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        addAndMakeVisible (*b);
    }
    triggerBtn.onClick = [this] { processor.triggerRiser(); };
    randomBtn.onClick = [this]
    {
        auto& rng = juce::Random::getSystemRandom();
        auto set = [this] (const char* id, float v)
        {
            if (auto* param = processor.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        set ("amount", 45.0f + rng.nextFloat() * 55.0f);
        set ("reverb", 35.0f + rng.nextFloat() * 65.0f);
        set ("tone", rng.nextFloat() * 100.0f);
        set ("phone", rng.nextBool() ? 1.0f : 0.0f);
        set ("chorus", rng.nextBool() ? 1.0f : 0.0f);
        set ("drive", rng.nextBool() ? 1.0f : 0.0f);
        set ("tremolo", rng.nextBool() ? 1.0f : 0.0f);
        processor.triggerRiser();
    };

    lengthBox.addItemList ({ "1 BAR", "2 BARS", "4 BARS", "8 BARS" }, 1);
    modeBox.addItemList ({ "VOX", "INST" }, 1);
    for (auto* box : { &lengthBox, &modeBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, card);
        box->setColour (juce::ComboBox::textColourId, ink);
        box->setColour (juce::ComboBox::outlineColourId, line);
        box->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*box);
    }
    lengthAtt = std::make_unique<ComboAtt> (apvts, "length", lengthBox);
    modeAtt   = std::make_unique<ComboAtt> (apvts, "mode", modeBox);

    for (int i = 0; i < 6; ++i)
    {
        auto& b = presetBtns[(size_t) i];
        b.setButtonText (processor.getProgramName (i).toUpperCase());
        b.setColour (juce::TextButton::buttonColourId, card);
        b.setColour (juce::TextButton::textColourOffId, ink);
        b.onClick = [this, i] { processor.setCurrentProgram (i); };
        addAndMakeVisible (b);
    }

    setResizable (true, true);
    setResizeLimits (760, 560, 1400, 1030);
    getConstrainer()->setFixedAspectRatio (980.0 / 720.0);
    setSize (980, 720);
    startTimerHz (24);
}

void SwellAudioProcessorEditor::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    juce::ColourGradient bg (bgTop, 0, 0, bgBottom, 0, bounds.getHeight(), false);
    g.setGradientFill (bg);
    g.fillAll();

    float scale = bounds.getWidth() / 980.0f;

    g.setColour (ink);
    g.setFont (juce::Font (juce::FontOptions (44.0f * scale).withStyle ("Bold")));
    g.drawText ("S W E L L", (int) (36 * scale), (int) (22 * scale),
                (int) (420 * scale), (int) (56 * scale), juce::Justification::centredLeft);
    g.setColour (muted);
    g.setFont (juce::Font (juce::FontOptions (14.0f * scale)));
    g.drawText ("REVERSE REVERB RISER — MADE FROM YOUR LOOP",
                (int) (38 * scale), (int) (80 * scale), (int) (520 * scale),
                (int) (20 * scale), juce::Justification::centredLeft);

    // Swell display card
    auto display = juce::Rectangle<float> (36 * scale, 112 * scale,
                                           bounds.getWidth() - 72 * scale, 150 * scale);
    g.setColour (juce::Colours::black.withAlpha (0.06f));
    g.fillRoundedRectangle (display.translated (0, 3 * scale), 18 * scale);
    g.setColour (card);
    g.fillRoundedRectangle (display, 18 * scale);
    g.setColour (line);
    g.drawRoundedRectangle (display, 18 * scale, 1.0f);

    // Rising swell waveform (blue bars) + playhead
    auto inner = display.reduced (26 * scale, 22 * scale);
    const int bars = 72;
    float phase = processor.getPhase();
    for (int i = 0; i < bars; ++i)
    {
        float t = (float) i / (float) (bars - 1);
        float h = std::pow (t, 1.6f) * inner.getHeight() * 0.92f + 3.0f;
        float w = inner.getWidth() / bars;
        float x = inner.getX() + i * w;
        auto bar = juce::Rectangle<float> (x + w * 0.22f, inner.getBottom() - h,
                                           w * 0.56f, h);
        juce::Colour c = cyan.interpolatedWith (blue, t);
        g.setColour (t <= phase ? c : c.withAlpha (0.22f));
        g.fillRoundedRectangle (bar, w * 0.28f);
    }
    float px = inner.getX() + phase * inner.getWidth();
    g.setColour (ink.withAlpha (0.55f));
    g.drawLine (px, inner.getY(), px, inner.getBottom(), 1.5f);

    // Knob labels
    auto label = [&] (juce::Slider& s, const juce::String& text)
    {
        g.setColour (muted);
        g.setFont (juce::Font (juce::FontOptions (13.0f * scale).withStyle ("Bold")));
        g.drawText (text, s.getX() - 20, s.getBottom() + (int) (2 * scale),
                    s.getWidth() + 40, (int) (18 * scale), juce::Justification::centred);
    };
    label (amountKnob, "SWELL");
    label (mixKnob, "MIX");
    label (reverbKnob, "REVERB");
    label (toneKnob, "TONE");
    float hostBpm = processor.getHostBpm();
    label (bpmKnob, hostBpm > 0 ? "BPM " + juce::String (hostBpm, 0) + " SYNC" : "MANUAL BPM");
}

void SwellAudioProcessorEditor::resized()
{
    float scale = getWidth() / 980.0f;
    auto r = [scale] (float x, float y, float w, float h)
    {
        return juce::Rectangle<int> ((int) (x * scale), (int) (y * scale),
                                     (int) (w * scale), (int) (h * scale));
    };

    // Top-right controls
    modeBox.setBounds   (r (640, 30, 140, 40));
    lengthBox.setBounds (r (796, 30, 148, 40));
    captureBtn.setBounds (r (640, 80, 140, 34));
    loopBtn.setBounds    (r (796, 80, 148, 34));

    // Huge central knob, small knobs either side
    amountKnob.setBounds (r (365, 286, 250, 250));
    mixKnob.setBounds    (r (96, 330, 120, 120));
    reverbKnob.setBounds (r (230, 330, 120, 120));
    toneKnob.setBounds   (r (630, 330, 120, 120));
    bpmKnob.setBounds    (r (764, 330, 120, 120));

    triggerBtn.setBounds (r (365, 566, 160, 38));
    randomBtn.setBounds  (r (535, 566, 110, 38));

    // Presets row
    for (int i = 0; i < 6; ++i)
        presetBtns[(size_t) i].setBounds (r (36 + i * 154.0f, 622, 144, 34));

    // Bottom FX toggles
    phoneBtn.setBounds   (r (180, 668, 140, 36));
    chorusBtn.setBounds  (r (336, 668, 140, 36));
    driveBtn.setBounds   (r (492, 668, 140, 36));
    tremoloBtn.setBounds (r (648, 668, 140, 36));
}
