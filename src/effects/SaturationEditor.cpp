#include "SaturationEditor.h"

namespace
{
    using Mode = SaturationProcessor::Mode;
}

SaturationEditor::SaturationEditor (SaturationProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), saturation (processorToShow),
      drive (processorToShow.parameters, "drive", "DRIVE"),
      bias (processorToShow.parameters, "bias", "BIAS"),
      color (processorToShow.parameters, "color", "Color"),
      tone (processorToShow.parameters, "tone", "Tone"),
      mix (processorToShow.parameters, "mix", "Mix"),
      output (processorToShow.parameters, "output", "Output"),
      lowCut (processorToShow.parameters, "lowCut", "Low cut"),
      highCut (processorToShow.parameters, "highCut", "High cut"),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain")
{
    for (auto* component : std::initializer_list<juce::Component*> { &drive, &bias, &color, &tone, &mix, &output, &autoGain, &drawerButton })
        addAndMakeVisible (*component);

    addChildComponent (lowCut);
    addChildComponent (highCut);

    drive.setTooltip ("How hard the sound goes into the saturation: from a little warmth to destruction");
    bias.setTooltip ("The asymmetry: up = more even harmonics (warmer, fuller), down = the other side bends first");
    color.setTooltip ("Which frequencies go into the saturation harder: Dark = the lows and mids, Bright = the highs");
    tone.setTooltip ("The balance after the saturation: down = darker, up = brighter");
    mix.setTooltip ("How much saturated sound: below 100 % part of the clean sound stays (parallel saturation)");
    output.setTooltip ("The volume after the saturation (also: drag the arrow on the OUT meter)");
    autoGain.setTooltip ("Auto gain: the volume stays the same while you turn up the Drive, so you compare by ear");
    lowCut.setTooltip ("Below this frequency the sound stays clean: the sub of a bass stays intact, only what's above gets dirty");
    highCut.setTooltip ("Tames the brightest harmonics");

    const std::array<const char*, SaturationProcessor::numModes> tips { "Tube: soft, mostly even harmonics, warm and dense; it breathes with the sound",
                                                                         "Tape: softens the attacks, rounds the highs, dense and analog",
                                                                         "Transistor: sharper, clear odd harmonics, aggressive; cleaner when you play softly",
                                                                         "Hard: a controlled clipper, many high harmonics: sound design, electronic" };

    for (int i = 0; i < SaturationProcessor::numModes; ++i)
    {
        auto& button = modeButtons[(size_t) i];
        button.setButtonText (SaturationProcessor::modeName ((Mode) i));
        button.setTooltip (tips[(size_t) i]);
        button.onClick = [this, i] { setValue ("mode", (float) i); };
        addAndMakeVisible (button);
    }

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &modeButtons[3], &drawerButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };
    updateButtons();
    setDrawerOpen (saturation.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

SaturationEditor::~SaturationEditor()
{
    stopTimer();

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &modeButtons[3], &drawerButton })
        button->setLookAndFeel (nullptr);
}

void SaturationEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    saturation.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: Low cut (clean lows) and High cut");
    lowCut.setVisible (drawerOpen);
    highCut.setVisible (drawerOpen);
    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void SaturationEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    outMeter = { 762, 8, 50, 220 };
    harmonicsArea = { 486, 8, 242, 112 };
    barArea = { 62, 206, 416, 22 };

    drive.setBounds (64, 24, 108, 128);
    bias.setBounds (360, 24, 108, 128);

    const std::array<int, 4> widths { 64, 64, 92, 64 };
    auto x = 98;

    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        modeButtons[i].setBounds (x, 172, widths[i], 22);
        x += widths[i] + 6;
    }

    color.setBounds (484, 124, 60, 80);
    tone.setBounds (546, 124, 60, 80);
    mix.setBounds (608, 124, 60, 80);
    output.setBounds (670, 124, 60, 80);

    autoGain.setBounds (barArea.getRight() - 156, barArea.getY() + 2, 74, 18);
    drawerButton.setBounds (barArea.getRight() - 78, barArea.getY() + 2, 76, 18);

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    lowCut.setBounds (drawerArea.getX() + 8, 40, 84, 100);
    highCut.setBounds (drawerArea.getX() + 100, 40, 84, 100);
}

//==============================================================================
// Disegno

void SaturationEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", saturation.getInputLevel (0), saturation.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = saturation.parameters.getRawParameterValue ("output")->load();
    FxLook::Meter::paint (g, outMeter, "OUT", saturation.getOutputLevel (0), saturation.getOutputLevel (1), outputDb, false,
                          dragging == Target::outputArrow || hovered == Target::outputArrow);

    paintPorthole (g);
    paintHarmonics (g);
    paintBar (g);

    if (dragging == Target::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + saturation.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("ADVANCED", juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);
        const auto notes = juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 150.0f, (float) drawerArea.getWidth() - 20.0f, 70.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText ("Below Low cut the sound stays clean: the sub stays intact, only what's above gets dirty. High cut tames the brightest harmonics.",
                          notes.toNearestInt(), juce::Justification::topLeft, 5);
    }
}

// L'oblò: il bagliore violetto, il disegno del carattere, le piccole onde che girano, le frecce e il nome
void SaturationEditor::paintPorthole (juce::Graphics& g)
{
    const auto centre = portholeCentre;
    const auto radius = portholeRadius;
    const auto ring = juce::Rectangle<float> ((radius + 8.0f) * 2.0f, (radius + 8.0f) * 2.0f).withCentre (centre);
    const auto window = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre);

    g.setGradientFill (juce::ColourGradient (FxLook::edge, centre.x, ring.getY(), FxLook::background, centre.x, ring.getBottom(), false));
    g.fillEllipse (ring);
    g.setColour (FxLook::well);
    g.fillEllipse (window);

    const auto which = (Mode) juce::jlimit (0, SaturationProcessor::numModes - 1, (int) saturation.parameters.getRawParameterValue ("mode")->load());
    const auto light = glow;

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (window);
        g.reduceClipRegion (clip);

        juce::ColourGradient aura (FxLook::magenta.withAlpha (0.25f + 0.45f * light), centre.x, centre.y,
                                   FxLook::background.withAlpha (0.0f), centre.x + radius, centre.y, true);
        aura.addColour (0.4, FxLook::violet.withAlpha (0.15f + 0.3f * light));
        aura.addColour (0.8, FxLook::violetDark.withAlpha (0.05f + 0.1f * light));
        g.setGradientFill (aura);
        g.fillEllipse (window);

        // Le piccole onde (le armoniche) che girano piano intorno
        for (int i = 0; i < 5; ++i)
        {
            const auto angle = time * 0.35f + (float) i * juce::MathConstants<float>::twoPi / 5.0f;
            const auto at = centre + juce::Point<float> (std::cos (angle), std::sin (angle) * 0.8f) * (radius * 0.72f);
            juce::Path wave;
            wave.startNewSubPath (at.translated (-8.0f, 0.0f));
            wave.quadraticTo (at.translated (-4.0f, -5.0f), at);
            wave.quadraticTo (at.translated (4.0f, 5.0f), at.translated (8.0f, 0.0f));
            g.setColour (FxLook::violetLight.withAlpha (0.25f + 0.45f * light));
            g.strokePath (wave, juce::PathStrokeType (1.0f));
        }

        paintCharacter (g, which, centre.translated (0.0f, -6.0f), light);
    }

    g.setColour (FxLook::red.withAlpha (0.35f + 0.3f * light));
    g.drawEllipse (window, 1.2f);

    // Le frecce e il nome, in basso dentro l'oblò
    g.setFont (juce::FontOptions (20.0f));
    g.setColour (hovered == Target::previousMode ? FxLook::violetLight : FxLook::text.withAlpha (0.7f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9"), juce::Rectangle<float> (centre.x - 58.0f, centre.y + 40.0f, 18.0f, 22.0f), juce::Justification::centred, false);
    g.setColour (hovered == Target::nextMode ? FxLook::violetLight : FxLook::text.withAlpha (0.7f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"), juce::Rectangle<float> (centre.x + 40.0f, centre.y + 40.0f, 18.0f, 22.0f), juce::Justification::centred, false);
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (SaturationProcessor::modeName (which).toUpperCase(), juce::Rectangle<float> (centre.x - 40.0f, centre.y + 44.0f, 80.0f, 14.0f),
                juce::Justification::centred, false);
}

void SaturationEditor::paintCharacter (juce::Graphics& g, Mode which, juce::Point<float> c, float light)
{
    juce::Path path;
    const auto lineColour = FxLook::violetLight.withAlpha (0.5f + 0.5f * light);

    switch (which)
    {
        case Mode::tube:
        {
            // La valvola: il vetro, il cuore acceso, i piedini
            path.startNewSubPath (c.x - 18.0f, c.y + 30.0f);
            path.lineTo (c.x - 18.0f, c.y - 18.0f);
            path.quadraticTo (c.x - 18.0f, c.y - 38.0f, c.x, c.y - 42.0f);
            path.quadraticTo (c.x + 18.0f, c.y - 38.0f, c.x + 18.0f, c.y - 18.0f);
            path.lineTo (c.x + 18.0f, c.y + 30.0f);
            path.closeSubPath();
            path.startNewSubPath (c.x - 4.0f, c.y - 42.0f);
            path.lineTo (c.x, c.y - 49.0f);
            path.lineTo (c.x + 4.0f, c.y - 42.0f);
            path.addRectangle (c.x - 11.0f, c.y - 16.0f, 22.0f, 32.0f);

            for (int i = 0; i < 5; ++i)
            {
                path.startNewSubPath (c.x - 12.0f + (float) i * 6.0f, c.y + 30.0f);
                path.lineTo (c.x - 12.0f + (float) i * 6.0f, c.y + 38.0f);
            }

            g.setColour (FxLook::magenta.withAlpha (0.2f + 0.5f * light));
            g.fillEllipse (juce::Rectangle<float> (30.0f, 30.0f).withCentre (c));
            g.setColour (FxLook::magenta.withAlpha (0.35f + 0.5f * light));
            g.fillRect (juce::Rectangle<float> (c.x - 5.0f, c.y - 10.0f, 10.0f, 20.0f));
            juce::Path filament;
            filament.startNewSubPath (c.x - 2.5f, c.y - 9.0f);
            filament.lineTo (c.x - 2.5f, c.y + 10.0f);
            filament.startNewSubPath (c.x + 2.5f, c.y - 9.0f);
            filament.lineTo (c.x + 2.5f, c.y + 10.0f);
            FxLook::strokeGlowing (g, filament, juce::Colour (0xfff3d9ff), 1.2f);
            break;
        }

        case Mode::tape:
        {
            // La bobina con i suoi buchi, il nastro e la testina
            const auto reel = c.translated (-6.0f, -6.0f);
            path.addEllipse (juce::Rectangle<float> (60.0f, 60.0f).withCentre (reel));
            path.addEllipse (juce::Rectangle<float> (40.0f, 40.0f).withCentre (reel));
            path.addEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (reel));

            for (int i = 0; i < 3; ++i)
            {
                const auto angle = time * 0.8f + (float) i * juce::MathConstants<float>::twoPi / 3.0f;
                path.addEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (reel + juce::Point<float> (std::cos (angle), std::sin (angle)) * 13.0f));
            }

            path.startNewSubPath (reel.translated (0.0f, 30.0f));
            path.lineTo (c.x + 30.0f, c.y + 26.0f);
            path.lineTo (c.x + 34.0f, c.y - 10.0f);
            g.setColour (FxLook::red);
            g.drawRect (juce::Rectangle<float> (12.0f, 8.0f).withCentre ({ c.x + 31.0f, c.y + 8.0f }), 1.2f);
            break;
        }

        case Mode::transistor:
        {
            // Il transistor: la testa mezza tonda e tre piedini
            path.startNewSubPath (c.x - 20.0f, c.y + 6.0f);
            path.lineTo (c.x - 20.0f, c.y - 18.0f);
            path.addCentredArc (c.x, c.y - 18.0f, 20.0f, 20.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
            path.lineTo (c.x + 20.0f, c.y + 6.0f);
            path.closeSubPath();

            for (auto offset : { -10.0f, 0.0f, 10.0f })
            {
                path.startNewSubPath (c.x + offset, c.y + 6.0f);
                path.lineTo (c.x + offset * 1.4f, c.y + 36.0f);
            }

            path.startNewSubPath (c.x - 12.0f, c.y - 8.0f);
            path.lineTo (c.x + 12.0f, c.y - 8.0f);
            g.setColour (FxLook::magenta.withAlpha (0.2f + 0.45f * light));
            g.fillEllipse (juce::Rectangle<float> (22.0f, 22.0f).withCentre (c.translated (0.0f, -12.0f)));
            break;
        }

        case Mode::hard:
        {
            // Un'onda tagliata di netto sopra e sotto, con le due righe del tetto
            const auto width = 92.0f, height = 26.0f;

            for (int i = 0; i <= 80; ++i)
            {
                const auto t = (float) i / 80.0f;
                const auto value = juce::jlimit (-0.6f, 0.6f, 1.6f * std::sin (t * juce::MathConstants<float>::twoPi * 2.0f + time));
                const juce::Point<float> point { c.x - width / 2.0f + t * width, c.y - value * height / 0.6f * 0.8f };

                if (i == 0)
                    path.startNewSubPath (point);
                else
                    path.lineTo (point);
            }

            g.setColour (FxLook::red.withAlpha (0.6f));
            g.drawHorizontalLine ((int) (c.y - height * 0.8f) - 1, c.x - width / 2.0f, c.x + width / 2.0f);
            g.drawHorizontalLine ((int) (c.y + height * 0.8f) + 1, c.x - width / 2.0f, c.x + width / 2.0f);
            break;
        }
    }

    FxLook::strokeGlowing (g, path, lineColour, 1.3f);
}

// Le armoniche: la fondamentale grigia, le pari in magenta, le dispari in lilla
void SaturationEditor::paintHarmonics (juce::Graphics& g)
{
    const auto area = harmonicsArea.toFloat();
    FxLook::paintWell (g, area);
    FxLook::smallText (g, "HARMONICS", { area.getX() + 8.0f, area.getY() + 3.0f, 100.0f, 12.0f });
    FxLook::smallText (g, "even", { area.getRight() - 60.0f, area.getY() + 3.0f, 26.0f, 12.0f }, juce::Justification::centredRight, FxLook::magenta);
    FxLook::smallText (g, "odd", { area.getRight() - 30.0f, area.getY() + 3.0f, 22.0f, 12.0f }, juce::Justification::centredRight, FxLook::violetLight);

    const auto plot = area.reduced (10.0f, 4.0f).withTrimmedTop (14.0f).withTrimmedBottom (12.0f);
    const auto step = plot.getWidth() / 10.0f;

    for (int h = 0; h < 10; ++h)
    {
        const auto db = shownHarmonics[(size_t) h];
        const auto height = plot.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f);
        const auto bar = juce::Rectangle<float> (plot.getX() + (float) h * step + step * 0.3f, plot.getBottom() - height, step * 0.4f, height);
        const auto colour = h == 0 ? FxLook::dim : ((h + 1) % 2 == 0 ? FxLook::magenta : FxLook::violetLight);
        g.setColour (colour.withAlpha (0.15f));
        g.fillRect (bar.expanded (3.0f, 1.0f));
        g.setColour (colour);
        g.fillRect (bar);
        FxLook::smallText (g, h == 0 ? "F" : juce::String (h + 1), { bar.getCentreX() - 8.0f, plot.getBottom() + 1.0f, 16.0f, 11.0f }, juce::Justification::centred);
    }
}

void SaturationEditor::paintBar (juce::Graphics& g)
{
    const auto area = barArea.toFloat();
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (area, 5.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (area, 5.0f), juce::PathStrokeType (1.0f));

    const auto text = [this] (const char* id) { return saturation.parameters.getParameter (id)->getCurrentValueAsText(); };
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    g.setColour (FxLook::violetLight);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (text ("mode") + dot + "Drive " + text ("drive") + dot + "Bias " + text ("bias") + dot + "Right-click: starting points",
                area.withTrimmedLeft (10.0f).withTrimmedRight (164.0f), juce::Justification::centredLeft, true);
}

//==============================================================================

void SaturationEditor::timerCallback()
{
    const auto level = std::max (saturation.getInputLevel (0), saturation.getInputLevel (1));
    const auto amount = saturation.parameters.getRawParameterValue ("drive")->load();
    glow += (juce::jlimit (0.0f, 1.0f, 0.2f + 0.5f * amount + 0.6f * level * amount) - glow) * 0.15f;
    time += 1.0f / 30.0f;

    // Le armoniche di adesso: con il suono che entra, o (in silenzio) con un seno a metà volume
    const auto fresh = saturation.harmonics (level > 0.01f ? std::min (level, 1.0f) : 0.5f);

    for (size_t h = 0; h < fresh.size(); ++h)
        shownHarmonics[h] += (fresh[h] - shownHarmonics[h]) * 0.3f;

    updateButtons();
    repaint();
}

void SaturationEditor::updateButtons()
{
    const auto which = juce::jlimit (0, SaturationProcessor::numModes - 1, (int) saturation.parameters.getRawParameterValue ("mode")->load());

    for (int i = 0; i < SaturationProcessor::numModes; ++i)
        modeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);
}

void SaturationEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = saturation.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void SaturationEditor::stepMode (int direction)
{
    const auto now = (int) saturation.parameters.getRawParameterValue ("mode")->load();
    setValue ("mode", (float) ((now + direction + SaturationProcessor::numModes) % SaturationProcessor::numModes));
}

void SaturationEditor::showMenu()
{
    juce::Component::SafePointer<SaturationEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : SaturationProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : SaturationProcessor::startingPoints())
                    if (each.name == name)
                        safe->saturation.applyStartingPoint (each);
        });

    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (Low cut, High cut)", [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

SaturationEditor::Target SaturationEditor::targetAt (juce::Point<float> point) const
{
    const auto c = portholeCentre;

    if (juce::Rectangle<float> (c.x - 62.0f, c.y + 36.0f, 26.0f, 30.0f).contains (point))
        return Target::previousMode;

    if (juce::Rectangle<float> (c.x + 36.0f, c.y + 36.0f, 26.0f, 30.0f).contains (point))
        return Target::nextMode;

    if (FxLook::Meter::grip (outMeter, false, saturation.parameters.getRawParameterValue ("output")->load()).contains (point))
        return Target::outputArrow;

    return Target::none;
}

void SaturationEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now == Target::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (now == Target::previousMode ? "The previous character"
              : now == Target::nextMode     ? "The next character"
              : now == Target::outputArrow  ? "Output: drag up or down (double-click: back to 0 dB)"
              : harmonicsArea.contains (event.getPosition()) ? "The harmonics it adds right now: even (magenta) are warm, odd (lilac) are aggressive"
                                                             : juce::String());
    repaint();
}

void SaturationEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SaturationEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = Target::none;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    switch (targetAt (event.position))
    {
        case Target::previousMode: stepMode (-1); break;
        case Target::nextMode:     stepMode (1); break;

        case Target::outputArrow:
            dragging = Target::outputArrow;
            saturation.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Target::none:
            break;
    }
}

void SaturationEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging != Target::outputArrow)
        return;

    auto* parameter = saturation.parameters.getParameter ("output");
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
    repaint();
}

void SaturationEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::outputArrow)
        saturation.parameters.getParameter ("output")->endChangeGesture();

    dragging = Target::none;
    repaint();
}

void SaturationEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position) == Target::outputArrow)
        setValue ("output", 0.0f);
}
