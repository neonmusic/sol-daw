#include "CompressorEditor.h"

namespace
{
    using FxLook::violet, FxLook::violetLight, FxLook::paintWell, FxLook::smallText;
    constexpr float circleRange = 20.0f;                     // il cerchio va da 0 a -20 dB
    constexpr float curveLow = -60.0f;                       // la curva va da -60 a 0 dB

    juce::Point<float> onCircle (juce::Point<float> centre, float radius, float angle)
    {
        return { centre.x + radius * std::sin (angle), centre.y - radius * std::cos (angle) };
    }

    float circleAngle (float reductionDb) // 0 dB in alto, poi in senso antiorario fino a -20 dB
    {
        return -juce::jlimit (0.0f, circleRange, reductionDb) / circleRange * juce::degreesToRadians (300.0f);
    }

    juce::String filterName (int type)
    {
        static const std::array<const char*, 4> names { "High-pass", "Band-pass", "Low-pass", "Bell" };
        return names[(size_t) juce::jlimit (0, 3, type)];
    }
}

//==============================================================================
// Un pulsante del tipo di filtro: il disegno della curva del filtro

class CompressorEditor::TypeButton final : public juce::Button
{
public:
    explicit TypeButton (int filterType) : juce::Button (filterName (filterType)), type (filterType)
    {
        setWantsKeyboardFocus (false);
        setTooltip (filterName (filterType) + (filterType == 3 ? ": the compressor listens mostly to this band (+12 dB)"
                                                                : ": the compressor listens only to what passes this filter"));
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = FxLook::chamfered (area, 4.0f);
        const auto on = getToggleState();
        g.setColour (on ? FxLook::red.withAlpha (0.35f) : (highlighted ? juce::Colour (0xff1f2228) : FxLook::panel));
        g.fillPath (shape);
        g.setColour (on ? FxLook::red : FxLook::edge);
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto box = area.reduced (8.0f, 5.0f);
        const auto x = [&box] (float t) { return box.getX() + t * box.getWidth(); };
        const auto y = [&box] (float t) { return box.getY() + t * box.getHeight(); };
        juce::Path icon;

        switch (type)
        {
            case 0: icon.startNewSubPath (x (0.0f), y (1.0f)); icon.quadraticTo (x (0.3f), y (0.95f), x (0.45f), y (0.15f)); icon.lineTo (x (1.0f), y (0.15f)); break;
            case 1: icon.startNewSubPath (x (0.0f), y (1.0f)); icon.quadraticTo (x (0.5f), y (-0.5f), x (1.0f), y (1.0f)); break;
            case 2: icon.startNewSubPath (x (0.0f), y (0.15f)); icon.lineTo (x (0.55f), y (0.15f)); icon.quadraticTo (x (0.7f), y (0.95f), x (1.0f), y (1.0f)); break;
            default: icon.startNewSubPath (x (0.0f), y (0.7f)); icon.lineTo (x (0.25f), y (0.7f)); icon.quadraticTo (x (0.5f), y (-0.3f), x (0.75f), y (0.7f)); icon.lineTo (x (1.0f), y (0.7f)); break;
        }

        g.setColour (on ? juce::Colours::white : FxLook::text);
        g.strokePath (icon, juce::PathStrokeType (1.6f));
    }

private:
    const int type;
};

//==============================================================================

CompressorEditor::CompressorEditor (CompressorProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), compressor (processorToShow),
      threshold (processorToShow.parameters, "threshold", "Threshold"),
      ratio (processorToShow.parameters, "ratio", "Ratio"),
      attack (processorToShow.parameters, "attack", "Attack"),
      release (processorToShow.parameters, "release", "Release"),
      knee (processorToShow.parameters, "knee", "Knee"),
      color (processorToShow.parameters, "color", "Color", juce::Colour (0xffffa040)),
      mix (processorToShow.parameters, "mix", "Mix"),
      output (processorToShow.parameters, "output", "Output"),
      sidechainGain (processorToShow.parameters, "scGain", "Gain"),
      sidechainMix (processorToShow.parameters, "scMix", "Mix"),
      eqFrequency (processorToShow.parameters, "eqFreq", "Freq", violet),
      eqQ (processorToShow.parameters, "eqQ", "Q", violet),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain"),
      autoRelease (processorToShow.parameters, "autoRelease", "Auto release"),
      sidechainOn (processorToShow.parameters, "scOn", "On"),
      listen (processorToShow.parameters, "scListen", "Listen"),
      eqOn (processorToShow.parameters, "eqOn", "On")
{
    for (auto* component : std::initializer_list<juce::Component*> { &threshold, &ratio, &attack, &release, &knee, &color, &mix, &output,
                                                                     &autoGain, &autoRelease, &peakButton, &rmsButton, &sidechainOn, &drawerButton,
                                                                     &presetButton })
        addAndMakeVisible (*component);

    threshold.setTooltip ("Above this level the compressor turns the sound down (also: drag the arrow on the IN meter)");
    ratio.setTooltip ("How much it turns down: 4 : 1 = for every 4 dB over the threshold, only 1 comes out");
    attack.setTooltip ("How quickly it grabs the sound: slow lets the start of each hit through, punchier");
    release.setTooltip ("How long it takes to come back up after the sound drops: it stays down a moment, then swells back (the pumping)");
    knee.setTooltip ("How gently it starts: 0 = all at once at the threshold, higher = softer");
    color.setTooltip ("Warm tube-like saturation: the harder it compresses, the more you hear it");
    mix.setTooltip ("Parallel compression: 100 % all compressed, less keeps some of the original punch");
    output.setTooltip ("The volume after the compressor (also: drag the arrow on the OUT meter)");
    autoGain.setTooltip ("Gives back the volume the compressor takes away, to compare fairly by ear");
    autoRelease.setTooltip ("Long notes held above the threshold don't pump; between one hit and the next the release stays free");
    peakButton.setTooltip ("Peak: reacts to every hit");
    rmsButton.setTooltip ("RMS: reacts to the average loudness, smoother");
    sidechainOn.setTooltip ("Sidechain: another channel controls the compressor (the kick that makes the bass pump)");

    for (auto* button : { &peakButton, &rmsButton, &drawerButton, &presetButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    presetButton.setTooltip ("Presets: ready-made ones (pumping, glue, drums...) and yours. \"Save preset...\" keeps the knobs of now");
    presetButton.onClick = [this]
    {
        const juce::Component::SafePointer<CompressorEditor> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
        EffectPresets::showMenu (presetButton, compressor.parameters, "Compressor", CompressorProcessor::factoryPresets(),
                                 [safeThis]
        {
            if (safeThis != nullptr)
            {
                safeThis->updatePresetButton();
                safeThis->updateButtons();
                safeThis->repaint();
            }
        });
    };
    updatePresetButton();

    const auto setDetector = [this] (bool rms)
    {
        if (auto* parameter = compressor.parameters.getParameter ("detector"))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (rms ? 1.0f : 0.0f));
    };

    peakButton.onClick = [setDetector] { setDetector (false); };
    rmsButton.onClick = [setDetector] { setDetector (true); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    // Il cassetto del sidechain
    for (auto* component : std::initializer_list<juce::Component*> { &sourceBox, &tapBox, &listen, &sidechainGain, &sidechainMix, &eqOn, &eqFrequency, &eqQ })
        addChildComponent (*component);

    for (int i = 0; i < 4; ++i)
    {
        typeButtons[(size_t) i] = std::make_unique<TypeButton> (i);
        typeButtons[(size_t) i]->onClick = [this, i]
        {
            if (auto* parameter = compressor.parameters.getParameter ("eqType"))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) i));
        };
        addChildComponent (*typeButtons[(size_t) i]);
    }

    for (auto* box : { &sourceBox, &tapBox })
    {
        box->setLookAndFeel (&FxLook::look());
        box->setColour (juce::ComboBox::backgroundColourId, FxLook::well);
        box->setColour (juce::ComboBox::outlineColourId, FxLook::edge);
        box->setColour (juce::ComboBox::textColourId, FxLook::text);
        box->setColour (juce::ComboBox::arrowColourId, FxLook::red);
        box->setWantsKeyboardFocus (false);
    }

    sourceBox.setTooltip ("Audio from: the channel that controls the compressor (a track, a group or a return)");
    tapBox.setTooltip ("Where its sound is taken: before its effects, after its effects or after its fader (a muted track still works before the fader)");
    listen.setTooltip ("Listen: hear only what controls the compressor, after the EQ (to find the right frequency)");
    sidechainGain.setTooltip ("Raises the controlling sound, if it's too quiet to trigger the compressor");
    sidechainMix.setTooltip ("Who controls: 0 % the track's own sound, 100 % only the source, in between a bit of both");
    eqOn.setTooltip ("Filters the controlling sound: the compressor listens only to the frequencies you choose");

    tapBox.addItemList ({ "Pre FX", "Post FX", "Post fader" }, 1);
    tapAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (compressor.parameters, "scTap", tapBox);
    sourceBox.onChange = [this]
    {
        const auto index = sourceBox.getSelectedId() - 2;

        if (juce::isPositiveAndBelow (index, (int) choices.size()))
            compressor.setSidechainSource (choices[(size_t) index].kind, choices[(size_t) index].index);
        else if (sourceBox.getSelectedId() == 1)
            compressor.setSidechainSource (Sidechain::Kind::none, -1);

        repaint();
    };

    refreshSources();
    updateButtons();
    setDrawerOpen (compressor.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

CompressorEditor::~CompressorEditor()
{
    stopTimer();

    for (auto* component : std::initializer_list<juce::Component*> { &peakButton, &rmsButton, &drawerButton, &presetButton, &sourceBox, &tapBox })
        component->setLookAndFeel (nullptr);
}

void CompressorEditor::updatePresetButton()
{
    const auto name = EffectPresets::currentName (compressor.parameters);
    presetButton.setButtonText ((name.isEmpty() ? juce::String ("Presets") : name) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
}

void CompressorEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    compressor.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Open \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the sidechain panel" : "Open the sidechain panel: source, EQ, listen");

    for (auto* component : std::initializer_list<juce::Component*> { &sourceBox, &tapBox, &listen, &sidechainGain, &sidechainMix, &eqOn, &eqFrequency, &eqQ })
        component->setVisible (drawerOpen);

    for (auto& button : typeButtons)
        button->setVisible (drawerOpen);

    setSize (mainWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void CompressorEditor::resized()
{
    inMeter = { 8, 8, 50, 190 };
    circleArea = { 62, 8, 162, 190 };
    historyArea = { 230, 8, 178, 90 };
    curveArea = { 230, 104, 178, 94 };
    outMeter = { 678, 8, 50, 190 };
    barArea = { 8, 204, 720, 24 };
    drawerArea = { mainWidth, 8, drawerWidth - 8, 220 };

    const std::array<FxLook::Knob*, 8> knobs { &threshold, &ratio, &attack, &release, &knee, &color, &mix, &output };

    for (size_t i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (416 + (int) (i % 4) * 65, i < 4 ? 8 : 92, 62, 80);

    autoGain.setBounds (416, 176, 68, 22);
    peakButton.setBounds (488, 176, 42, 22);
    rmsButton.setBounds (532, 176, 42, 22);
    autoRelease.setBounds (578, 176, 94, 22);

    sidechainOn.setBounds (barArea.getX() + 92, barArea.getY() + 2, 38, 20);
    drawerButton.setBounds (barArea.getRight() - 84, barArea.getY() + 2, 82, 20);
    presetButton.setBounds (barArea.getRight() - 84 - 150, barArea.getY() + 2, 146, 20);

    // Il cassetto: a sinistra da dove arriva il suono, a destra l'EQ
    const auto left = drawerArea.getX() + 10, right = drawerArea.getX() + 172;
    sourceBox.setBounds (left, 26, 150, 22);
    tapBox.setBounds (left, 66, 150, 22);
    listen.setBounds (left, 96, 150, 22);
    sidechainGain.setBounds (left, 128, 72, 92);
    sidechainMix.setBounds (left + 78, 128, 72, 92);

    eqOn.setBounds (right + 30, 10, 40, 20);

    for (int i = 0; i < 4; ++i)
        typeButtons[(size_t) i]->setBounds (right + i * 46, 36, 42, 22);

    eqGraph = { right, 64, 182, 74 };
    eqFrequency.setBounds (right, 142, 88, 80);
    eqQ.setBounds (right + 94, 142, 88, 80);
}

//==============================================================================
// Disegno

void CompressorEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (mainWidth).toFloat());

    const auto thresholdDb = compressor.parameters.getRawParameterValue ("threshold")->load();
    const auto outputDb = compressor.parameters.getRawParameterValue ("output")->load();
    FxLook::Meter::paint (g, inMeter, "IN", compressor.getInputLevel (0), compressor.getInputLevel (1), thresholdDb, true,
                          dragging == Arrow::threshold || hovered == Arrow::threshold);
    FxLook::Meter::paint (g, outMeter, "OUT", compressor.getOutputLevel (0), compressor.getOutputLevel (1), outputDb, false,
                          dragging == Arrow::output || hovered == Arrow::output);

    paintCircle (g);
    paintHistory (g);
    paintCurve (g);
    paintBar (g);

    if (drawerOpen)
        paintDrawer (g);

    // Mentre trascini una freccetta, il valore preciso accanto
    if (dragging != Arrow::none)
        if (auto* parameter = parameterFor (dragging))
            FxLook::Meter::paintDragLabel (g, dragging == Arrow::threshold ? inMeter : outMeter, dragging == Arrow::threshold,
                                           parameter->convertFrom0to1 (parameter->getValue()),
                                           parameter->getName (20) + " " + parameter->getCurrentValueAsText());
}

void CompressorEditor::paintCircle (juce::Graphics& g)
{
    const auto area = circleArea.toFloat();
    const auto centre = area.getCentre().translated (0.0f, -4.0f);
    const auto radius = std::min (area.getWidth(), area.getHeight()) / 2.0f - 26.0f;
    const auto reduction = compressor.getReduction();

    // La scala intorno: una tacca ogni mezzo dB, i numeri ogni 4
    for (int i = 0; i <= 40; ++i)
    {
        const auto big = i % 8 == 0;
        const auto angle = circleAngle ((float) i * 0.5f);
        g.setColour (big ? FxLook::dim : FxLook::edge);
        g.drawLine ({ onCircle (centre, radius + 4.0f, angle), onCircle (centre, radius + (big ? 11.0f : 8.0f), angle) }, big ? 1.4f : 1.0f);

        if (big)
        {
            const auto at = onCircle (centre, radius + 20.0f, angle);
            smallText (g, i == 0 ? "0" : "-" + juce::String (i / 2), juce::Rectangle<float> (24.0f, 12.0f).withCentre (at), juce::Justification::centred);
        }
    }

    // Dentro, un viola scuro; l'arco della riduzione si accende e brilla
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a2466), centre.x, centre.y, FxLook::background, centre.x + radius, centre.y, true));
    g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
    g.setColour (FxLook::edge);
    g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), 1.0f);

    if (reduction > 0.05f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius - 3.0f, radius - 3.0f, 0.0f, circleAngle (reduction), 0.0f, true);
        FxLook::strokeGlowing (g, arc, violetLight, 4.0f);
    }

    g.setColour (juce::Colour (0xfff0eaff));
    g.setFont (juce::FontOptions (24.0f));
    g.drawText (reduction > 0.05f ? "-" + juce::String (reduction, 1) : juce::String ("0.0"),
                juce::Rectangle<float> (radius * 2.0f, 28.0f).withCentre (centre.translated (0.0f, -6.0f)), juce::Justification::centred, false);
    smallText (g, "dB", juce::Rectangle<float> (radius * 2.0f, 12.0f).withCentre (centre.translated (0.0f, 14.0f)), juce::Justification::centred);
    smallText (g, "GAIN REDUCTION", juce::Rectangle<float> (area.getWidth(), 12.0f).withCentre ({ centre.x, area.getBottom() - 8.0f }),
               juce::Justification::centred);
}

void CompressorEditor::paintHistory (juce::Graphics& g)
{
    const auto area = historyArea.toFloat();
    paintWell (g, area);
    const auto inside = area.reduced (4.0f, 14.0f).withTrimmedLeft (16.0f).withBottom (area.getBottom() - 4.0f);
    smallText (g, juce::String::fromUTF8 ("GAIN REDUCTION \xc2\xb7 4 s"), area.reduced (6.0f, 2.0f).withHeight (12.0f));

    for (auto db : { 0.0f, 6.0f, 12.0f, 18.0f, 24.0f })
    {
        const auto y = juce::jmap (db, 0.0f, 24.0f, inside.getY(), inside.getBottom());
        g.setColour (juce::Colour (0xff1a1d22));
        g.drawHorizontalLine ((int) y, inside.getX(), inside.getRight());

        if (db < 24.0f)
            smallText (g, db > 0.0f ? "-" + juce::String ((int) db) : juce::String ("0"), { area.getX() + 2.0f, y - 6.0f, 16.0f, 12.0f },
                       juce::Justification::centredRight);
    }

    juce::Path line, fill;
    const auto count = CompressorProcessor::historySize;

    for (int i = 0; i < count; ++i)
    {
        const auto x = juce::jmap ((float) i, 0.0f, (float) (count - 1), inside.getX(), inside.getRight());
        const auto y = juce::jmap (juce::jlimit (0.0f, 24.0f, compressor.getHistory (i)), 0.0f, 24.0f, inside.getY(), inside.getBottom());

        if (i == 0)
        {
            line.startNewSubPath (x, y);
            fill.startNewSubPath (x, inside.getY());
        }
        else
        {
            line.lineTo (x, y);
        }

        fill.lineTo (x, y);
    }

    fill.lineTo (inside.getRight(), inside.getY());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (violet.withAlpha (0.5f), 0.0f, inside.getY(), violet.withAlpha (0.04f), 0.0f, inside.getBottom(), false));
    g.fillPath (fill);
    FxLook::strokeGlowing (g, line, violetLight, 1.4f);
}

void CompressorEditor::paintCurve (juce::Graphics& g)
{
    const auto area = curveArea.toFloat();
    paintWell (g, area);
    smallText (g, "COMPRESSION CURVE", area.reduced (6.0f, 2.0f).withHeight (12.0f));

    const auto plot = area.reduced (6.0f).withTrimmedTop (10.0f).withTrimmedLeft (14.0f);
    const auto x = [&plot] (float db) { return juce::jmap (db, curveLow, 0.0f, plot.getX(), plot.getRight()); };
    const auto y = [&plot] (float db) { return juce::jmap (juce::jlimit (curveLow, 0.0f, db), curveLow, 0.0f, plot.getBottom(), plot.getY()); };

    for (auto db : { -48.0f, -36.0f, -24.0f, -12.0f })
    {
        g.setColour (juce::Colour (0xff1a1d22));
        g.drawVerticalLine ((int) x (db), plot.getY(), plot.getBottom());
        g.drawHorizontalLine ((int) y (db), plot.getX(), plot.getRight());
    }

    // La diagonale (niente compressione), la soglia e la curva vera
    juce::Path diagonal, curve;
    diagonal.startNewSubPath (x (curveLow), y (curveLow));
    diagonal.lineTo (x (0.0f), y (0.0f));
    const float dashes[] { 3.0f, 3.0f };
    juce::Path dashed;
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, diagonal, dashes, 2);
    g.setColour (FxLook::edge.brighter (0.3f));
    g.fillPath (dashed);

    const auto thresholdDb = compressor.parameters.getRawParameterValue ("threshold")->load();
    g.setColour (FxLook::red.withAlpha (0.35f));
    g.drawVerticalLine ((int) x (thresholdDb), plot.getY(), plot.getBottom());

    for (float db = curveLow; db <= 0.01f; db += 0.5f)
    {
        const juce::Point<float> point { x (db), y (db - compressor.reductionFor (db)) };

        if (db <= curveLow)
            curve.startNewSubPath (point);
        else
            curve.lineTo (point);
    }

    juce::Path under (curve);
    under.lineTo (plot.getRight(), plot.getBottom());
    under.lineTo (plot.getX(), plot.getBottom());
    under.closeSubPath();
    g.setColour (violet.withAlpha (0.1f));
    g.fillPath (under);
    g.setColour (FxLook::red);
    g.strokePath (curve, juce::PathStrokeType (2.0f));

    // Il suono di adesso: un punto che corre sulla curva
    const auto level = compressor.getDetectorDb();

    if (level > curveLow)
    {
        const juce::Point<float> dot { x (std::min (0.0f, level)), y (level - compressor.reductionFor (level)) };
        g.setColour (violet.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (dot));
        g.setColour (juce::Colour (0xffe9dcff));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (dot));
    }
}

void CompressorEditor::paintBar (juce::Graphics& g)
{
    const auto area = barArea.toFloat();
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (area, 5.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (area, 5.0f), juce::PathStrokeType (1.0f));

    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("SIDECHAIN", area.withTrimmedLeft (10.0f).withWidth (80.0f), juce::Justification::centredLeft, false);

    g.setColour (compressor.request().kind != Sidechain::Kind::none ? violetLight : FxLook::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (summary(), area.withTrimmedLeft (140.0f).withTrimmedRight (240.0f), juce::Justification::centredLeft, true);
}

void CompressorEditor::paintDrawer (juce::Graphics& g)
{
    FxLook::paintPanel (g, drawerArea.toFloat(), violet);

    const auto left = (float) drawerArea.getX() + 10.0f, right = (float) drawerArea.getX() + 172.0f;
    smallText (g, "AUDIO FROM", { left, 12.0f, 150.0f, 12.0f });
    smallText (g, "TAP", { left, 52.0f, 150.0f, 12.0f });
    smallText (g, "EQ", { right, 14.0f, 24.0f, 12.0f });

    g.setColour (FxLook::edge);
    g.drawVerticalLine ((int) right - 8, (float) drawerArea.getY() + 8.0f, (float) drawerArea.getBottom() - 8.0f);

    paintEqGraph (g);
}

void CompressorEditor::paintEqGraph (juce::Graphics& g)
{
    const auto area = eqGraph.toFloat();
    paintWell (g, area);
    const auto plot = area.reduced (3.0f);
    const auto sampleRate = compressor.getSampleRate();
    const auto x = [&plot] (double hz) { return plot.getX() + (float) (std::log10 (hz / 20.0) / 3.0) * plot.getWidth(); };
    const auto y = [&plot] (float db) { return juce::jmap (juce::jlimit (-30.0f, 15.0f, db), -30.0f, 15.0f, plot.getBottom(), plot.getY()); };

    for (auto hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        g.setColour (juce::Colour (0xff1a1d22));
        g.drawVerticalLine ((int) x (hz), plot.getY(), plot.getBottom());
    }

    for (auto [hz, text] : { std::pair { 100.0, "100" }, std::pair { 1000.0, "1k" }, std::pair { 10000.0, "10k" } })
        smallText (g, text, { x (hz) - 14.0f, plot.getBottom() - 12.0f, 28.0f, 12.0f }, juce::Justification::centred);

    // Il suono della sorgente, grigio: dove sta la cassa
    if (compressor.isReceivingSidechain())
    {
        juce::Path sound;
        sound.startNewSubPath (plot.getX(), plot.getBottom());

        for (size_t i = 0; i < spectrum.size(); ++i)
            sound.lineTo (plot.getX() + (float) i / (float) (spectrum.size() - 1) * plot.getWidth(), y (spectrum[i]));

        sound.lineTo (plot.getRight(), plot.getBottom());
        sound.closeSubPath();
        g.setColour (FxLook::dim.withAlpha (0.25f));
        g.fillPath (sound);
    }
    else
    {
        smallText (g, "no source sound", plot.withTrimmedBottom (12.0f), juce::Justification::centred);
    }

    // La curva del filtro, violetta
    const auto on = compressor.parameters.getRawParameterValue ("eqOn")->load() > 0.5f;
    const auto type = (CompressorProcessor::Filter) juce::jlimit (0, 3, (int) compressor.parameters.getRawParameterValue ("eqType")->load());
    const auto coefficients = CompressorProcessor::filterFor (type, sampleRate,
                                                              compressor.parameters.getRawParameterValue ("eqFreq")->load(),
                                                              compressor.parameters.getRawParameterValue ("eqQ")->load());
    juce::Path curve;

    for (int i = 0; i <= 120; ++i)
    {
        const auto hz = 20.0 * std::pow (1000.0, i / 120.0);
        const auto db = on ? juce::Decibels::gainToDecibels ((float) coefficients->getMagnitudeForFrequency (std::min (hz, sampleRate * 0.49), sampleRate), -60.0f) : 0.0f;
        const juce::Point<float> point { x (hz), y (db) };

        if (i == 0)
            curve.startNewSubPath (point);
        else
            curve.lineTo (point);
    }

    if (on)
    {
        FxLook::strokeGlowing (g, curve, violetLight, 1.6f);
    }
    else
    {
        g.setColour (FxLook::dim);
        g.strokePath (curve, juce::PathStrokeType (1.0f));
    }
}

//==============================================================================

void CompressorEditor::updateSpectrum()
{
    constexpr int size = 2048;

    for (int i = 0; i < size; ++i)
    {
        const auto window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));
        fftData[(size_t) i] = compressor.getSourceSample (CompressorProcessor::sourceSize - size + i) * window;
    }

    std::fill (fftData.begin() + size, fftData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (fftData.data());

    const auto sampleRate = compressor.getSampleRate();

    for (size_t i = 0; i < spectrum.size(); ++i)
    {
        const auto hz = 20.0 * std::pow (1000.0, (double) i / (double) (spectrum.size() - 1));
        const auto bin = juce::jlimit (1, size / 2 - 1, (int) std::round (hz / sampleRate * size));
        const auto db = juce::Decibels::gainToDecibels (fftData[(size_t) bin] / (float) size * 4.0f, -100.0f);
        spectrum[i] = std::max (db, spectrum[i] - 1.5f); // sale subito, scende piano
    }
}

void CompressorEditor::updateButtons()
{
    const auto rms = compressor.parameters.getRawParameterValue ("detector")->load() > 0.5f;
    peakButton.setToggleState (! rms, juce::dontSendNotification);
    rmsButton.setToggleState (rms, juce::dontSendNotification);

    const auto type = juce::jlimit (0, 3, (int) compressor.parameters.getRawParameterValue ("eqType")->load());

    for (int i = 0; i < 4; ++i)
        typeButtons[(size_t) i]->setToggleState (i == type, juce::dontSendNotification);
}

void CompressorEditor::timerCallback()
{
    updateButtons();

    // Le tracce cambiano nome o arrivano: la tendina si rifà ogni tanto (e solo se è chiusa)
    if (++ticks % 30 == 0 && ! sourceBox.isPopupActive())
        refreshSources();

    if (drawerOpen && compressor.isReceivingSidechain())
        updateSpectrum();

    repaint();
}

void CompressorEditor::refreshSources()
{
    auto fresh = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&compressor) : std::vector<Sidechain::Choice>();
    const auto [kind, index] = compressor.getSidechainSource();

    const auto same = fresh.size() == choices.size()
                   && std::equal (fresh.begin(), fresh.end(), choices.begin(), [] (const auto& a, const auto& b)
                                  { return a.kind == b.kind && a.index == b.index && a.name == b.name; });

    if (! same || sourceBox.getNumItems() == 0)
    {
        choices = std::move (fresh);
        sourceBox.clear (juce::dontSendNotification);
        sourceBox.addItem ("None", 1);

        for (size_t i = 0; i < choices.size(); ++i)
            sourceBox.addItem (choices[i].name, (int) i + 2);
    }

    auto selected = 1;

    for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i].kind == kind && choices[i].index == index)
            selected = (int) i + 2;

    if (kind != Sidechain::Kind::none && selected == 1)
        sourceBox.setText ("(gone)", juce::dontSendNotification); // il canale non c'è più
    else
        sourceBox.setSelectedId (selected, juce::dontSendNotification);
}

juce::String CompressorEditor::summary() const
{
    if (compressor.parameters.getRawParameterValue ("scOn")->load() < 0.5f)
        return "Off: the compressor listens to its own sound";

    const auto [kind, index] = compressor.getSidechainSource();

    if (kind == Sidechain::Kind::none)
        return "Choose the source: Open, then Audio from";

    juce::String name ("(gone)");

    for (const auto& choice : choices)
        if (choice.kind == kind && choice.index == index)
            name = choice.name;

    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    auto text = name + dot + tapBox.getText();
    const auto value = [this] (const char* id) { return compressor.parameters.getParameter (id)->getCurrentValueAsText(); };

    if (compressor.parameters.getRawParameterValue ("eqOn")->load() > 0.5f)
        text << dot << "EQ " << filterName ((int) compressor.parameters.getRawParameterValue ("eqType")->load()) << " " << value ("eqFreq");

    if (std::abs (compressor.parameters.getRawParameterValue ("scGain")->load()) > 0.05f)
        text << dot << "Gain " << value ("scGain");

    if (compressor.parameters.getRawParameterValue ("scListen")->load() > 0.5f)
        text << dot << "LISTENING";

    return text;
}

//==============================================================================
// Le freccette sui meter

juce::RangedAudioParameter* CompressorEditor::parameterFor (Arrow arrow) const
{
    return arrow == Arrow::threshold ? compressor.parameters.getParameter ("threshold")
         : arrow == Arrow::output    ? compressor.parameters.getParameter ("output") : nullptr;
}

CompressorEditor::Arrow CompressorEditor::arrowAt (juce::Point<float> point) const
{
    for (auto arrow : { Arrow::threshold, Arrow::output })
    {
        const auto isThreshold = arrow == Arrow::threshold;
        const auto* parameter = parameterFor (arrow);

        if (FxLook::Meter::grip (isThreshold ? inMeter : outMeter, isThreshold, parameter->convertFrom0to1 (parameter->getValue())).contains (point))
            return arrow;
    }

    return Arrow::none;
}

void CompressorEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = arrowAt (event.position);

    if (now != hovered)
    {
        hovered = now;
        setMouseCursor (now != Arrow::none ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        setTooltip (now == Arrow::threshold ? "Threshold: drag up or down (double-click: back to -18 dB)"
                  : now == Arrow::output    ? "Output: drag up or down (double-click: back to 0 dB)" : juce::String());
        repaint();
    }
}

void CompressorEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Arrow::none && hovered != Arrow::none)
    {
        hovered = Arrow::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void CompressorEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = arrowAt (event.position);

    if (auto* parameter = parameterFor (dragging))
        parameter->beginChangeGesture();
}

void CompressorEditor::mouseDrag (const juce::MouseEvent& event)
{
    auto* parameter = parameterFor (dragging);

    if (parameter == nullptr)
        return;

    const auto bars = FxLook::Meter::bars (dragging == Arrow::threshold ? inMeter : outMeter, dragging == Arrow::threshold);
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (bars, event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f)); // a mezzi dB
    repaint();
}

void CompressorEditor::mouseUp (const juce::MouseEvent&)
{
    if (auto* parameter = parameterFor (dragging))
        parameter->endChangeGesture();

    dragging = Arrow::none;
    repaint();
}

void CompressorEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (auto* parameter = parameterFor (arrowAt (event.position)))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->getDefaultValue());
        parameter->endChangeGesture();
    }
}
