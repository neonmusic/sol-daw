#include "DrumBusEditor.h"

namespace
{
    using Character = DrumBusProcessor::Character;

    constexpr float floorDb = -48.0f;      // i meter: da -48 dB a 0
    constexpr float reductionScale = 12.0f; // la riga della riduzione: da 0 a -12 dB

    float heightFor (float level) noexcept
    {
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -100.0f) - floorDb) / -floorDb);
    }

    // Lo schermo: quasi l'ampiezza vera (i colpi si vedono come colpi, il charleston piccolo), appena aperta in basso
    float waveFor (float level) noexcept
    {
        return std::pow (juce::jlimit (0.0f, 1.0f, level), 0.75f);
    }
}

DrumBusEditor::DrumBusEditor (DrumBusProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), drumBus (processorToShow),
      glue (processorToShow.parameters, "glue", "GLUE"),
      punch (processorToShow.parameters, "punch", "PUNCH"),
      body (processorToShow.parameters, "body", "BODY"),
      drive (processorToShow.parameters, "drive", "DRIVE"),
      boom (processorToShow.parameters, "boom", "BOOM"),
      air (processorToShow.parameters, "air", "AIR"),
      width (processorToShow.parameters, "width", "WIDTH"),
      mix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      ratio (processorToShow.parameters, "ratio", "RATIO"),
      attack (processorToShow.parameters, "attack", "ATTACK"),
      release (processorToShow.parameters, "release", "RELEASE"),
      knee (processorToShow.parameters, "knee", "KNEE"),
      makeup (processorToShow.parameters, "makeup", "MAKEUP"),
      keyHpf (processorToShow.parameters, "keyHpf", "KEY HPF"),
      boomTune (processorToShow.parameters, "boomTune", "Boom "),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain"),
      autoRelease (processorToShow.parameters, "autoRelease", "Auto rel.")
{
    for (auto* component : std::initializer_list<juce::Component*> { &glue, &punch, &body, &drive, &boom, &air, &width, &mix, &output,
                                                                     &autoGain, &pointsButton, &drawerButton })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &ratio, &attack, &release, &knee, &makeup, &keyHpf, &boomTune,
                                                                     &autoRelease, &peakButton, &rmsButton })
        addChildComponent (*component);

    glue.setTooltip ("Glue: how much the hits are tied together. One knob moves the threshold, the ratio and the knee of the compression together");
    punch.setTooltip ("Punch: the start of each hit. Up = more attack and impact, down = softer hits. It doesn't make the whole thing louder");
    body.setTooltip ("Body: the part of each hit that keeps sounding. Up = fuller and denser, down = shorter and tighter");
    drive.setTooltip ("Drive: harmonic saturation. Clean is smooth, Punch harder, Vintage warm");
    boom.setTooltip ("Boom: the low thump of the kick, on the note of Boom tune (in the Advanced drawer)");
    air.setTooltip ("Air: presence and shine on the cymbals and the top of the snare");
    width.setTooltip ("Width: 0 % = mono, 100 % = as it is, 200 % = wider. The lows (below 120 Hz) always stay in the centre");
    mix.setTooltip ("Mix: below 100 % part of the untouched sound stays (parallel processing)");
    output.setTooltip ("Output: the final level");
    autoGain.setTooltip ("Auto gain: the level stays the same as what comes in, so you compare by ear (louder always sounds better)");
    ratio.setTooltip ("Ratio: how hard Glue compresses at full Glue (at half Glue it's halfway there)");
    attack.setTooltip ("Attack: how quickly Glue grabs. Slower lets the start of each hit through");
    release.setTooltip ("Release: how quickly Glue lets go. Set it to breathe with the groove");
    autoRelease.setTooltip ("Auto release: short hits come back quickly, long sounds don't pump");
    knee.setTooltip ("Knee: 0 = the compression kicks in all at once, higher = softer");
    makeup.setTooltip ("Makeup: more level after Glue, before the Drive (hits the saturation harder). With Auto gain on the final level stays the same");
    keyHpf.setTooltip ("Key HPF: Glue doesn't listen below this frequency, so the kick doesn't make it pump");
    boomTune.setTooltip ("Boom tune: the note of the Boom. Tune it to your kick (drag up or down)");
    peakButton.setTooltip ("Peak: Glue reacts to every hit");
    rmsButton.setTooltip ("RMS: Glue reacts to the average loudness (smoother)");

    const std::array<const char*, DrumBusProcessor::numCharacters> tips {
        "Clean: cohesion and control, without a marked colour",
        "Punch: firmer attacks and harder saturation, for electronic and punchy drums",
        "Vintage: softer compression, warm saturation, rounded highs" };

    for (int i = 0; i < DrumBusProcessor::numCharacters; ++i)
    {
        auto& button = characterButtons[(size_t) i];
        button.setButtonText (DrumBusProcessor::characterName ((Character) i));
        button.setTooltip (tips[(size_t) i]);
        button.onClick = [this, i] { setValue ("character", (float) i); };
        addAndMakeVisible (button);
    }

    pointsButton.setButtonText (juce::String::fromUTF8 ("Starting points \xe2\x96\xbe"));
    pointsButton.setTooltip ("Ready-made starting points (also with a right-click)");
    pointsButton.onClick = [this] { showMenu(); };
    peakButton.setButtonText ("Peak");
    peakButton.onClick = [this] { setValue ("detector", 0.0f); };
    rmsButton.setButtonText ("RMS");
    rmsButton.onClick = [this] { setValue ("detector", 1.0f); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    for (auto* button : { &characterButtons[0], &characterButtons[1], &characterButtons[2], &pointsButton, &drawerButton, &peakButton, &rmsButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    seenHits = drumBus.getHitCount();
    updateButtons();
    setDrawerOpen (drumBus.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

DrumBusEditor::~DrumBusEditor()
{
    stopTimer();

    for (auto* button : { &characterButtons[0], &characterButtons[1], &characterButtons[2], &pointsButton, &drawerButton, &peakButton, &rmsButton })
        button->setLookAndFeel (nullptr);
}

void DrumBusEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    drumBus.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Adv. \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: the controls behind Glue, and Boom tune");

    for (auto* component : std::initializer_list<juce::Component*> { &ratio, &attack, &release, &knee, &makeup, &keyHpf, &boomTune,
                                                                     &autoRelease, &peakButton, &rmsButton })
        component->setVisible (drawerOpen);

    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void DrumBusEditor::resized()
{
    screenArea = { 12, 10, 372, 118 };
    metersArea = { 390, 10, 60, 118 };
    shapeArea = { 460, 10, 90, 118 };

    glue.setBounds (566, 4, 88, 136);

    for (int i = 0; i < DrumBusProcessor::numCharacters; ++i)
        characterButtons[(size_t) i].setBounds (672, 10 + i * 26, 136, 22);

    pointsButton.setBounds (672, 92, 136, 20);
    autoGain.setBounds (672, 118, 66, 20);
    drawerButton.setBounds (742, 118, 66, 20);

    auto x = 37;

    for (auto* knob : { &punch, &body, &drive, &boom, &air, &width, &mix, &output })
    {
        knob->setBounds (x, 150, 60, 80);
        x += 98;
    }

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    const auto left = drawerArea.getX() + 10;
    const std::array<FxLook::Knob*, 6> drawerKnobs { &ratio, &attack, &release, &knee, &makeup, &keyHpf };

    for (size_t i = 0; i < drawerKnobs.size(); ++i)
        drawerKnobs[i]->setBounds (left + (int) (i % 3) * 80, 30 + (int) (i / 3) * 84, 72, 82);

    peakButton.setBounds (left, 200, 40, 20);
    rmsButton.setBounds (left + 42, 200, 40, 20);
    autoRelease.setBounds (left + 88, 200, 66, 20);
    boomTune.setBounds (left + 160, 200, 74, 20);
}

//==============================================================================
// Disegno

void DrumBusEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    paintScreen (g);
    paintMeters (g);
    paintRing (g);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (146, 12.0f, (float) editorWidth - 12.0f);

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (juce::String::fromUTF8 ("GLUE \xc2\xb7 ADVANCED"), juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 10.0f, 200.0f, 18.0f),
                    juce::Justification::centredLeft, false);
    }
}

// Lo schermo: quello che entra (grigio), quello che esce (viola, più acceso verso destra: la scia), la riduzione
// (la riga magenta che scende dall'alto), una tacca lilla per ogni colpo
void DrumBusEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screenArea.toFloat();
    FxLook::paintWell (g, area);

    const auto plot = area.reduced (4.0f, 4.0f);
    const auto centreY = plot.getCentreY() + 6.0f;
    const auto half = plot.getBottom() - centreY - 8.0f;
    const auto count = (int) plot.getWidth();
    const auto first = DrumBusProcessor::historySize - count;

    g.setColour (juce::Colour (0xff1a1c22));
    g.drawHorizontalLine ((int) centreY, plot.getX(), plot.getRight());

    juce::Path input;
    input.startNewSubPath (plot.getX(), centreY);

    for (int i = 0; i < count; ++i)
        input.lineTo (plot.getX() + (float) i, centreY - half * waveFor (drumBus.getHistory (first + i).in));

    for (int i = count - 1; i >= 0; --i)
        input.lineTo (plot.getX() + (float) i, centreY + half * waveFor (drumBus.getHistory (first + i).in));

    input.closeSubPath();
    g.setColour (FxLook::dim.withAlpha (0.25f));
    g.fillPath (input);

    juce::Path reduction;

    for (int i = 0; i < count; ++i)
    {
        const auto point = drumBus.getHistory (first + i);
        const auto x = plot.getX() + (float) i;
        const auto height = half * waveFor (point.out);
        g.setColour (FxLook::violet.withAlpha (0.2f + 0.6f * (float) i / (float) count));
        g.fillRect (x, centreY - height, 1.0f, height * 2.0f);

        if (point.hit)
        {
            g.setColour (FxLook::violetLight);
            g.fillRect (x, plot.getBottom() - 6.0f, 1.5f, 6.0f);
        }

        const auto y = plot.getY() + 16.0f + std::min (point.reductionDb, reductionScale) / reductionScale * (half * 0.9f);

        if (i == 0)
            reduction.startNewSubPath (x, y);
        else
            reduction.lineTo (x, y);
    }

    FxLook::strokeGlowing (g, reduction, FxLook::magenta, 1.3f);

    const auto which = (Character) juce::jlimit (0, DrumBusProcessor::numCharacters - 1, (int) value ("character"));
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DRUM BUS", juce::Rectangle<float> (plot.getX() + 4.0f, plot.getY(), 70.0f, 14.0f), juce::Justification::centredLeft, false);
    FxLook::smallText (g, DrumBusProcessor::characterName (which).toUpperCase(), { plot.getX() + 70.0f, plot.getY(), 70.0f, 14.0f },
                       juce::Justification::centredLeft, FxLook::violet);
    FxLook::smallText (g, "GR " + juce::String (-drumBus.getReductionDb(), 1) + " dB", { plot.getRight() - 90.0f, plot.getY(), 86.0f, 14.0f },
                       juce::Justification::centredRight, FxLook::magenta);
}

// I meter IN, GR (dall'alto), OUT, e quello che fanno adesso Punch, Body (dal centro: su alza, giù abbassa) e Drive
void DrumBusEditor::paintMeters (juce::Graphics& g)
{
    const auto top = (float) metersArea.getY(), bottom = (float) metersArea.getBottom();
    const auto height = bottom - top;
    const auto label = [&g, bottom] (const juce::String& text, float centreX)
    {
        FxLook::smallText (g, text, { centreX - 22.0f, bottom + 2.0f, 44.0f, 12.0f }, juce::Justification::centred);
    };

    const auto levelBar = [&g, top, height] (float x, float level, juce::Colour colour)
    {
        g.setColour (FxLook::well);
        g.fillRect (x, top, 6.0f, height);
        const auto filled = height * heightFor (level);
        g.setColour (level > 0.98f ? FxLook::red : colour);
        g.fillRect (x, top + height - filled, 6.0f, filled);
    };

    const auto x = (float) metersArea.getX();
    levelBar (x, drumBus.getInputLevel (0), FxLook::dim);
    levelBar (x + 7.0f, drumBus.getInputLevel (1), FxLook::dim);
    label ("IN", x + 6.5f);

    g.setColour (FxLook::well);
    g.fillRect (x + 22.0f, top, 8.0f, height);
    g.setColour (FxLook::magenta);
    g.fillRect (x + 22.0f, top, 8.0f, height * std::min (drumBus.getReductionDb(), 18.0f) / 18.0f);
    label ("GR", x + 26.0f);

    levelBar (x + 40.0f, drumBus.getOutputLevel (0), FxLook::violet);
    levelBar (x + 47.0f, drumBus.getOutputLevel (1), FxLook::violet);
    label ("OUT", x + 46.5f);

    const auto shapeTop = (float) shapeArea.getY() + 14.0f;
    const auto shapeHeight = bottom - shapeTop;
    FxLook::smallText (g, "NOW", { (float) shapeArea.getX(), (float) shapeArea.getY(), (float) shapeArea.getWidth(), 12.0f }, juce::Justification::centred);

    const auto signedBar = [&g, shapeTop, shapeHeight] (float centreX, float db)
    {
        const auto bar = juce::Rectangle<float> (centreX - 6.0f, shapeTop, 12.0f, shapeHeight);
        g.setColour (FxLook::well);
        g.fillRect (bar);
        const auto middle = bar.getCentreY();
        const auto size = std::min (std::abs (db), 12.0f) / 12.0f * shapeHeight * 0.5f;
        g.setColour (db >= 0.0f ? FxLook::violetLight : FxLook::red.withAlpha (0.8f));
        g.fillRect (bar.getX(), db >= 0.0f ? middle - size : middle, bar.getWidth(), size);
        g.setColour (FxLook::edge);
        g.drawHorizontalLine ((int) middle, bar.getX(), bar.getRight());
    };

    const auto sx = (float) shapeArea.getX();
    signedBar (sx + 12.0f, drumBus.getPunchDb());
    label ("PUNCH", sx + 12.0f);
    signedBar (sx + 48.0f, drumBus.getBodyDb());
    label ("BODY", sx + 48.0f);

    const auto driveBar = juce::Rectangle<float> (sx + 72.0f, shapeTop, 12.0f, shapeHeight);
    g.setColour (FxLook::well);
    g.fillRect (driveBar);
    const auto filled = shapeHeight * drumBus.getSaturation();
    g.setColour (FxLook::magenta);
    g.fillRect (driveBar.getX(), driveBar.getBottom() - filled, driveBar.getWidth(), filled);
    label ("DRIVE", sx + 78.0f);
}

// L'anello intorno a GLUE: i segmenti fino al valore di Glue accesi, e tutto l'anello che pulsa a ogni colpo
void DrumBusEditor::paintRing (juce::Graphics& g)
{
    constexpr int segments = 28;
    const auto start = juce::MathConstants<float>::pi * 1.2f, end = juce::MathConstants<float>::pi * 2.8f;
    const auto amount = value ("glue");

    for (int i = 0; i < segments; ++i)
    {
        const auto position = (float) i / (float) (segments - 1);
        const auto angle = start + position * (end - start);
        const auto direction = juce::Point<float> (std::sin (angle), -std::cos (angle));
        const juce::Line<float> line (ringCentre + direction * ringInner, ringCentre + direction * ringOuter);
        const auto lit = position <= amount + 0.001f;
        const auto colour = lit ? FxLook::violet.interpolatedWith (FxLook::magenta, pulse * 0.6f) : FxLook::violetDark;
        const auto alpha = lit ? 0.35f + 0.65f * pulse : 0.12f + 0.3f * pulse;

        g.setColour (colour.withAlpha (alpha * 0.25f));
        g.drawLine (line, 7.0f);
        g.setColour (colour.withAlpha (alpha));
        g.drawLine (line, 3.0f);
    }
}

//==============================================================================

void DrumBusEditor::timerCallback()
{
    const auto hits = drumBus.getHitCount();

    if (hits != seenHits)
    {
        seenHits = hits;
        pulse = std::max (pulse, 0.4f + 0.6f * drumBus.getLastHit());
    }
    else
    {
        pulse *= 0.82f;
    }

    updateButtons();
    repaint();
}

void DrumBusEditor::updateButtons()
{
    const auto which = juce::jlimit (0, DrumBusProcessor::numCharacters - 1, (int) value ("character"));

    for (int i = 0; i < DrumBusProcessor::numCharacters; ++i)
        characterButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);

    const auto rms = value ("detector") > 0.5f;
    peakButton.setToggleState (! rms, juce::dontSendNotification);
    rmsButton.setToggleState (rms, juce::dontSendNotification);
}

void DrumBusEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = drumBus.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void DrumBusEditor::showMenu()
{
    juce::Component::SafePointer<DrumBusEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : DrumBusProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : DrumBusProcessor::startingPoints())
                    if (each.name == name)
                        safe->drumBus.applyStartingPoint (each);
        });

    menu.addSectionHeader ("Character");
    const auto which = (int) value ("character");

    for (int i = 0; i < DrumBusProcessor::numCharacters; ++i)
        menu.addItem (DrumBusProcessor::characterName ((Character) i), true, i == which, [safe, i] { if (safe) safe->setValue ("character", (float) i); });

    menu.addSeparator();
    const auto automatic = value ("autoGain") > 0.5f;
    const auto rms = value ("detector") > 0.5f;
    const auto autoRel = value ("autoRelease") > 0.5f;
    menu.addItem ("Auto gain", true, automatic, [safe, automatic] { if (safe) safe->setValue ("autoGain", automatic ? 0.0f : 1.0f); });
    menu.addItem ("Glue listens to: Peak", true, ! rms, [safe] { if (safe) safe->setValue ("detector", 0.0f); });
    menu.addItem ("Glue listens to: RMS", true, rms, [safe] { if (safe) safe->setValue ("detector", 1.0f); });
    menu.addItem ("Auto release", true, autoRel, [safe, autoRel] { if (safe) safe->setValue ("autoRelease", autoRel ? 0.0f : 1.0f); });
    menu.addSeparator();
    menu.addItem ("Punch and Body back to 0", [safe] { if (safe) { safe->setValue ("punch", 0.0f); safe->setValue ("body", 0.0f); } });
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (Ratio, Attack, Release, Knee, Makeup, Key HPF, Boom tune)",
                  [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void DrumBusEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto at = event.getPosition();
    const auto ring = juce::Rectangle<float> (ringOuter * 2.0f, ringOuter * 2.0f).withCentre (ringCentre);
    setTooltip (screenArea.contains (at) ? "The last seconds: what comes in (grey), what comes out (violet), how much Glue turns down (magenta line). "
                                           "A lilac mark for every hit"
              : metersArea.contains (at) ? "IN, GR (how much Glue turns down) and OUT"
              : shapeArea.contains (at)  ? "What Punch and Body are doing right now (up = louder, down = softer) and how much the Drive is saturating"
              : ring.contains (event.position) ? "The ring lights up on every hit: the groove. The lit part is how much Glue"
                                               : juce::String());
}

void DrumBusEditor::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        showMenu();
}
