#include "ReverbEditor.h"

namespace
{
    using Mode = ReverbProcessor::Mode;

    juce::Point<float> onScreen (juce::Rectangle<float> area, float x, float y) // x, y da 0 a 1
    {
        return { area.getX() + x * area.getWidth(), area.getY() + y * area.getHeight() };
    }

    void addFrame (juce::Path& path, juce::Point<float> centre, float halfWidth, float halfHeight)
    {
        path.addRectangle (centre.x - halfWidth, centre.y - halfHeight, halfWidth * 2.0f, halfHeight * 2.0f);
    }

    // Gli angoli di un rettangolo, dall'alto a sinistra in senso orario
    std::array<juce::Point<float>, 4> corners (juce::Point<float> centre, float halfWidth, float halfHeight)
    {
        return { juce::Point<float> { centre.x - halfWidth, centre.y - halfHeight }, juce::Point<float> { centre.x + halfWidth, centre.y - halfHeight },
                 juce::Point<float> { centre.x + halfWidth, centre.y + halfHeight }, juce::Point<float> { centre.x - halfWidth, centre.y + halfHeight } };
    }

    void joinCorners (juce::Path& path, const std::array<juce::Point<float>, 4>& from, const std::array<juce::Point<float>, 4>& to)
    {
        for (size_t i = 0; i < 4; ++i)
        {
            path.startNewSubPath (from[i]);
            path.lineTo (to[i]);
        }
    }
}

ReverbEditor::ReverbEditor (ReverbProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), reverb (processorToShow),
      modAmount (processorToShow.parameters, "modAmount", "Amount"),
      modRate (processorToShow.parameters, "modRate", "Rate"),
      lowCut (processorToShow.parameters, "lowCut", "Low cut"),
      highCut (processorToShow.parameters, "highCut", "High cut"),
      preDelay (processorToShow.parameters, "preDelay", "Pre-delay"),
      preNote (processorToShow.parameters, "preNote", "Pre-delay"),
      diffusion (processorToShow.parameters, "diffusion", "Diffusion"),
      size (processorToShow.parameters, "size", "SIZE"),
      width (processorToShow.parameters, "width", "Width"),
      mix (processorToShow.parameters, "mix", "MIX"),
      early (processorToShow.parameters, "early", "Early"),
      decay (processorToShow.parameters, "decay", "DECAY"),
      lowMult (processorToShow.parameters, "lowMult", juce::String::fromUTF8 ("Low \xc3\x97")),
      highMult (processorToShow.parameters, "highMult", juce::String::fromUTF8 ("High \xc3\x97")),
      lowFreq (processorToShow.parameters, "lowFreq", "below "),
      highFreq (processorToShow.parameters, "highFreq", "above "),
      freeze (processorToShow.parameters, "freeze", "FREEZE"),
      preSync (processorToShow.parameters, "preSync", "Sync"),
      driveAmount (processorToShow.parameters, "drive", "Drive"),
      duckAmount (processorToShow.parameters, "duckAmount", "Amount"),
      duckRelease (processorToShow.parameters, "duckRelease", "Release"),
      gateThreshold (processorToShow.parameters, "gateThreshold", "Threshold"),
      gateHold (processorToShow.parameters, "gateHold", "Hold"),
      driveOn (processorToShow.parameters, "driveOn", "On"),
      duckOn (processorToShow.parameters, "duckOn", "On"),
      gateOn (processorToShow.parameters, "gateOn", "On")
{
    for (auto* component : std::initializer_list<juce::Component*> { &modAmount, &modRate, &lowCut, &highCut, &preDelay, &preNote, &diffusion, &size,
                                                                     &width, &mix, &early, &decay, &lowMult, &highMult, &lowFreq, &highFreq,
                                                                     &freeze, &preSync })
        addAndMakeVisible (*component);

    modAmount.setTooltip ("How much the tail moves: a little makes it soft and lush, a lot makes it chorus-like");
    modRate.setTooltip ("How fast the tail moves");
    freeze.setTooltip ("Freeze: the tail stays forever and new sound doesn't go in (over a chord it becomes a pad)");
    lowCut.setTooltip ("Removes the lows from the reverb only, so it doesn't muddy the mix");
    highCut.setTooltip ("Removes the highs from the reverb only: darker, further away");
    preDelay.setTooltip ("A pause before the reverb starts: the voice stays clear in front, the reverb comes after");
    preNote.setTooltip ("The pause before the reverb, in time with the song");
    preSync.setTooltip ("Sync: the pre-delay follows the song tempo (1/16, 1/8...)");
    diffusion.setTooltip ("Low: you hear the single echoes. High: a smooth, dense wash");
    size.setTooltip ("How big the space is");
    width.setTooltip ("How wide the reverb is: 0 % in the centre, 100 % as it is, 150 % wider");
    mix.setTooltip ("How much reverb: on a return channel keep it at 100 % and use the send");
    early.setTooltip ("The first reflections, the walls close by: more of them = you hear the room");
    decay.setTooltip ("How long the tail lasts");
    lowMult.setTooltip ("How long the lows last compared to the rest: above 1 longer (warm), below 1 shorter (tight)");
    highMult.setTooltip ("How long the highs last compared to the rest: low values sound darker and more real");
    lowFreq.setTooltip ("Where the lows start (drag up or down)");
    highFreq.setTooltip ("Where the highs start (drag up or down)");

    const std::array<const char*, 3> colors { "Now", "80s", "70s" };
    const std::array<const char*, 3> colorTips { "Now: clean and bright", "80s: darker, with a bit of digital grain",
                                                 "70s: darker still and more moving, like old studio machines" };

    for (int i = 0; i < 3; ++i)
    {
        auto& button = colorButtons[(size_t) i];
        button.setButtonText (colors[(size_t) i]);
        button.setTooltip (colorTips[(size_t) i]);
        button.setLookAndFeel (&FxLook::look());
        button.setWantsKeyboardFocus (false);
        button.onClick = [this, i] { setValue ("color", (float) i); };
        addAndMakeVisible (button);
    }

    // Il cassetto
    for (auto* component : std::initializer_list<juce::Component*> { &driveAmount, &duckAmount, &duckRelease, &gateThreshold, &gateHold,
                                                                     &driveOn, &duckOn, &gateOn })
        addChildComponent (*component);

    driveOn.setTooltip ("Drive: a bit of warm dirt on the reverb");
    driveAmount.setTooltip ("How much dirt: a little rounds the peaks, a lot is rough");
    duckOn.setTooltip ("Duck: the tail steps aside while the sound comes in (the voice) and comes back in the pauses");
    duckAmount.setTooltip ("How much the tail goes down while the sound comes in");
    duckRelease.setTooltip ("How quickly the tail comes back up in the pauses");
    gateOn.setTooltip ("Gate: the tail stops suddenly when the incoming sound drops (the 80s snare)");
    gateThreshold.setTooltip ("Above this level the gate is open (put it just below your hits)");
    gateHold.setTooltip ("How long the tail stays after the sound drops, then it's cut");

    const std::array<const char*, 3> drives { "Tape", "Tube", "Fuzz" };
    const std::array<const char*, 3> driveTips { "Tape: soft and round", "Tube: rich and warm (even harmonics)", "Fuzz: rough, a wall of dirt" };

    for (int i = 0; i < 3; ++i)
    {
        auto& button = driveTypeButtons[(size_t) i];
        button.setButtonText (drives[(size_t) i]);
        button.setTooltip (driveTips[(size_t) i]);
        button.onClick = [this, i] { setValue ("driveType", (float) i); };
    }

    const std::array<const char*, 2> places { "Pre", "Post" };
    const std::array<const char*, 2> placeTips { "Pre: the dirt goes in before the reverb (a dirty sound in a clean space)",
                                                 "Post: the dirt is on the tail" };

    for (int i = 0; i < 2; ++i)
    {
        auto& button = driveWhereButtons[(size_t) i];
        button.setButtonText (places[(size_t) i]);
        button.setTooltip (placeTips[(size_t) i]);
        button.onClick = [this, i] { setValue ("drivePost", (float) i); };
    }

    for (auto* button : { &driveTypeButtons[0], &driveTypeButtons[1], &driveTypeButtons[2], &driveWhereButtons[0], &driveWhereButtons[1], &drawerButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
        addChildComponent (*button);
    }

    drawerButton.setVisible (true);
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    juce::Random random (11);

    for (auto& particle : particles)
        particle = { random.nextFloat(), random.nextFloat(), 0.3f + random.nextFloat(), 0.6f + random.nextFloat() * 1.2f, random.nextFloat() };

    updateButtons();
    setDrawerOpen (reverb.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

ReverbEditor::~ReverbEditor()
{
    stopTimer();

    for (auto* button : { &colorButtons[0], &colorButtons[1], &colorButtons[2], &driveTypeButtons[0], &driveTypeButtons[1], &driveTypeButtons[2],
                          &driveWhereButtons[0], &driveWhereButtons[1], &drawerButton })
        button->setLookAndFeel (nullptr);
}

void ReverbEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    reverb.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Open \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Open the drawer: Drive, Duck, Gate");

    for (auto* component : std::initializer_list<juce::Component*> { &driveAmount, &duckAmount, &duckRelease, &gateThreshold, &gateHold, &driveOn,
                                                                     &duckOn, &gateOn, &driveTypeButtons[0], &driveTypeButtons[1], &driveTypeButtons[2],
                                                                     &driveWhereButtons[0], &driveWhereButtons[1] })
        component->setVisible (drawerOpen);

    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void ReverbEditor::resized()
{
    modWell = { 8, 8, 162, 84 };
    screenArea = { 272, 8, 254, 84 };
    eqWell = { 532, 8, 204, 84 };
    eqGraph = { 596, 24, 76, 52 };
    barArea = { 8, 206, 728, 22 };
    outMeter = { 762, 8, 50, 220 };

    modAmount.setBounds (36, 12, 62, 78);
    modRate.setBounds (102, 12, 62, 78);
    freeze.setBounds (178, 14, 86, 26);

    for (int i = 0; i < 3; ++i)
        colorButtons[(size_t) i].setBounds (178 + i * 29, 62, 28, 22);

    lowCut.setBounds (536, 12, 58, 78);
    highCut.setBounds (674, 12, 58, 78);

    // In mezzo: le piccole un po' più in basso, le grandi (Size, Mix, Decay) più alte
    const auto small = [] (FxLook::Knob& knob, int x) { knob.setBounds (x, 106, 62, 78); };
    const auto big = [] (FxLook::Knob& knob, int x) { knob.setBounds (x, 98, 80, 96); };
    small (preDelay, 8);
    small (preNote, 8);
    small (diffusion, 83);
    big (size, 159);
    small (width, 252);
    big (mix, 328);
    small (early, 421);
    big (decay, 497);
    lowMult.setBounds (590, 106, 66, 78);
    highMult.setBounds (670, 106, 66, 78);

    preSync.setBounds (14, 186, 50, 16);
    lowFreq.setBounds (586, 186, 74, 16);
    highFreq.setBounds (666, 186, 74, 16);
    drawerButton.setBounds (barArea.getRight() - 84, barArea.getY() + 2, 82, 18);

    // Il cassetto: Drive, poi Duck e Gate, poi la coda
    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    const auto x = drawerArea.getX();
    driveOn.setBounds (x + 52, 10, 34, 18);
    driveAmount.setBounds (x + 4, 32, 58, 80);
    driveTypeButtons[0].setBounds (x + 62, 40, 40, 20);
    driveTypeButtons[1].setBounds (x + 62, 63, 40, 20);
    driveTypeButtons[2].setBounds (x + 62, 86, 40, 20);
    driveWhereButtons[0].setBounds (x + 8, 124, 44, 20);
    driveWhereButtons[1].setBounds (x + 56, 124, 46, 20);

    duckOn.setBounds (x + 158, 10, 34, 18);
    duckAmount.setBounds (x + 112, 32, 52, 78);
    duckRelease.setBounds (x + 164, 32, 52, 78);
    gateOn.setBounds (x + 158, 120, 34, 18);
    gateThreshold.setBounds (x + 112, 142, 52, 78);
    gateHold.setBounds (x + 164, 142, 52, 78);

    tailArea = { x + 224, 10, drawerArea.getRight() - x - 228, 216 };
}

//==============================================================================
// Disegno

void ReverbEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    // MOD
    FxLook::paintWell (g, modWell.toFloat());
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

    for (int i = 0; i < 3; ++i)
        g.drawText (juce::String::charToString ("MOD"[i]), juce::Rectangle<float> (12.0f, 30.0f + (float) i * 14.0f, 20.0f, 14.0f), juce::Justification::centred, false);

    FxLook::smallText (g, "COLOR", { 178.0f, 48.0f, 86.0f, 12.0f }, juce::Justification::centred);

    paintScreen (g);
    FxLook::paintWell (g, eqWell.toFloat());
    paintEqGraph (g);

    g.setColour (FxLook::edge);
    g.drawHorizontalLine (96, 8.0f, 736.0f);
    paintBar (g);

    const auto outputDb = reverb.parameters.getRawParameterValue ("output")->load();
    FxLook::Meter::paint (g, outMeter, "OUT", reverb.getLevel (0), reverb.getLevel (1), outputDb, false,
                          dragging == Target::outputArrow || hovered == Target::outputArrow);

    if (dragging == Target::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + reverb.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
        paintDrawer (g);
}

void ReverbEditor::paintDrawer (juce::Graphics& g)
{
    FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
    const auto x = (float) drawerArea.getX();
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("DRIVE", juce::Rectangle<float> (x + 10.0f, 10.0f, 44.0f, 18.0f), juce::Justification::centredLeft, false);
    g.drawText ("DUCK", juce::Rectangle<float> (x + 116.0f, 10.0f, 44.0f, 18.0f), juce::Justification::centredLeft, false);
    g.drawText ("GATE", juce::Rectangle<float> (x + 116.0f, 120.0f, 44.0f, 18.0f), juce::Justification::centredLeft, false);

    g.setColour (FxLook::edge);
    g.drawVerticalLine ((int) x + 108, 16.0f, 222.0f);
    g.drawVerticalLine ((int) x + 220, 16.0f, 222.0f);
    g.drawHorizontalLine (114, x + 112.0f, x + 216.0f);

    paintTail (g);
}

// Gli ultimi 4 secondi: la coda che esce (violetta), com'era senza Duck e Gate (tratteggiata), il suono che entra
// (grigio) e, con il Gate, la sua soglia (rossa)
void ReverbEditor::paintTail (juce::Graphics& g)
{
    const auto area = tailArea.toFloat();
    FxLook::paintWell (g, area);
    FxLook::smallText (g, juce::String::fromUTF8 ("TAIL \xc2\xb7 4 s"), area.reduced (6.0f, 2.0f).withHeight (12.0f));

    const auto plot = area.reduced (3.0f).withTrimmedTop (14.0f);
    const auto y = [&plot] (float db) { return juce::jmap (juce::jlimit (-60.0f, 0.0f, db), -60.0f, 0.0f, plot.getBottom(), plot.getY()); };
    const auto x = [&plot] (int index) { return plot.getX() + plot.getWidth() * (float) index / (float) (ReverbProcessor::historySize - 1); };

    for (auto db : { -12.0f, -24.0f, -36.0f, -48.0f })
    {
        g.setColour (juce::Colour (0xff1a1d22));
        g.drawHorizontalLine ((int) y (db), plot.getX(), plot.getRight());
    }

    const auto line = [&] (ReverbProcessor::History which)
    {
        juce::Path path;

        for (int i = 0; i < ReverbProcessor::historySize; ++i)
        {
            const juce::Point<float> point { x (i), y (reverb.getHistory (which, i)) };

            if (i == 0)
                path.startNewSubPath (point);
            else
                path.lineTo (point);
        }

        return path;
    };

    using History = ReverbProcessor::History;
    g.setColour (FxLook::dim.withAlpha (0.45f));
    g.strokePath (line (History::input), juce::PathStrokeType (1.0f));

    const auto ducking = reverb.parameters.getRawParameterValue ("duckOn")->load() > 0.5f;
    const auto gating = reverb.parameters.getRawParameterValue ("gateOn")->load() > 0.5f;

    if (ducking || gating)
    {
        juce::Path dashed;
        const float dashes[] { 2.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, line (History::untouched), dashes, 2);
        g.setColour (FxLook::violetLight.withAlpha (0.45f));
        g.fillPath (dashed);
    }

    const auto tail = line (History::tail);
    juce::Path fill (tail);
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (FxLook::violet.withAlpha (0.5f), 0.0f, plot.getY(), FxLook::violet.withAlpha (0.03f), 0.0f, plot.getBottom(), false));
    g.fillPath (fill);
    FxLook::strokeGlowing (g, tail, FxLook::violetLight, 1.3f);

    if (gating)
    {
        const auto level = y (reverb.parameters.getRawParameterValue ("gateThreshold")->load());
        juce::Path threshold, dashed;
        threshold.startNewSubPath (plot.getX(), level);
        threshold.lineTo (plot.getRight(), level);
        const float dashes[] { 3.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, threshold, dashes, 2);
        g.setColour (FxLook::red.withAlpha (0.75f));
        g.fillPath (dashed);
        FxLook::smallText (g, "gate", { plot.getRight() - 40.0f, level - 13.0f, 38.0f, 12.0f }, juce::Justification::centredRight, FxLook::red);
    }
}

// Lo schermo: il disegno del modo nel violetto, che si accende con la coda; le particelle; le frecce e il nome
void ReverbEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screenArea.toFloat();
    FxLook::paintWell (g, area);

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

    const auto which = (Mode) juce::jlimit (0, ReverbProcessor::numModes - 1, (int) reverb.parameters.getRawParameterValue ("mode")->load());
    const auto frozen = reverb.parameters.getRawParameterValue ("freeze")->load() > 0.5f;
    const auto centre = onScreen (area, 0.5f, 0.42f);
    const auto light = frozen ? std::max (glow, 0.6f) : glow;

    // Il bagliore dietro, nel nostro violetto: acceso anche da fermo, più forte quando la coda suona
    juce::ColourGradient aura (FxLook::magenta.withAlpha (0.30f + 0.40f * light), centre.x, centre.y,
                               FxLook::background.withAlpha (0.0f), centre.x + area.getWidth() * 0.5f, centre.y, true);
    aura.addColour (0.25, FxLook::violet.withAlpha (0.26f + 0.34f * light));
    aura.addColour (0.6, FxLook::violetDark.withAlpha (0.10f + 0.16f * light));
    g.setGradientFill (aura);
    g.fillRect (area);

    // Il pavimento che brilla sotto il disegno
    const auto floor = juce::Rectangle<float> (area.getWidth() * 0.7f, 26.0f).withCentre ({ area.getCentreX(), area.getBottom() - 4.0f });
    g.setGradientFill (juce::ColourGradient (FxLook::violetLight.withAlpha (0.22f + 0.3f * light), floor.getCentreX(), floor.getCentreY(),
                                             FxLook::violet.withAlpha (0.0f), floor.getRight(), floor.getCentreY(), true));
    g.fillEllipse (floor);

    // Le particelle
    for (const auto& particle : particles)
    {
        const auto at = onScreen (area, particle.x, particle.y);
        const auto twinkle = 0.5f + 0.5f * std::sin (time * 2.0f * particle.speed + particle.phase * 6.28f);
        g.setColour (FxLook::violetLight.withAlpha ((0.15f + 0.5f * twinkle) * (0.4f + 0.6f * light)));
        g.fillEllipse (juce::Rectangle<float> (particle.size, particle.size).withCentre (at));
    }

    paintShape (g, which, centre, light);

    // Le frecce e il nome
    const auto arrowColour = [this] (Target target) { return hovered == target ? FxLook::violetLight : FxLook::text.withAlpha (0.7f); };
    g.setFont (juce::FontOptions (24.0f));
    g.setColour (arrowColour (Target::previousMode));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9"), juce::Rectangle<float> (area.getX() + 4.0f, area.getY() + 18.0f, 22.0f, 36.0f), juce::Justification::centred, false);
    g.setColour (arrowColour (Target::nextMode));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"), juce::Rectangle<float> (area.getRight() - 26.0f, area.getY() + 18.0f, 22.0f, 36.0f), juce::Justification::centred, false);

    g.setColour (hovered == Target::modeName ? FxLook::violetLight : FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (ReverbProcessor::modeName (which).toUpperCase(), juce::Rectangle<float> (area.getCentreX() - 60.0f, area.getBottom() - 18.0f, 120.0f, 14.0f),
                juce::Justification::centred, false);

    if (frozen)
        FxLook::smallText (g, "FROZEN", { area.getRight() - 58.0f, area.getY() + 4.0f, 52.0f, 12.0f }, juce::Justification::centredRight, FxLook::violetLight);
}

// Il disegno di ogni modo: linee violette che brillano
void ReverbEditor::paintShape (juce::Graphics& g, Mode which, juce::Point<float> centre, float light)
{
    juce::Path path;

    switch (which)
    {
        case Mode::room:
        {
            // Una stanza vista dalla porta: tre cornici una dentro l'altra
            const auto outer = corners (centre, 30.0f, 25.0f);
            const auto inner = corners (centre.translated (4.0f, -2.0f), 13.0f, 11.0f);
            addFrame (path, centre, 30.0f, 25.0f);
            addFrame (path, centre.translated (2.0f, -1.0f), 21.0f, 17.5f);
            addFrame (path, centre.translated (4.0f, -2.0f), 13.0f, 11.0f);
            joinCorners (path, outer, inner);
            break;
        }

        case Mode::chamber:
        {
            // Una camera con la volta
            const auto outer = corners (centre, 28.0f, 26.0f);
            const auto inner = corners (centre.translated (0.0f, 4.0f), 13.0f, 12.0f);
            addFrame (path, centre, 28.0f, 26.0f);
            path.startNewSubPath (inner[3]);
            path.lineTo (inner[0]);
            path.addCentredArc (centre.x, inner[0].y, 13.0f, 9.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
            path.lineTo (inner[2]);
            path.lineTo (inner[3]);
            joinCorners (path, outer, inner);
            break;
        }

        case Mode::hall:
        {
            // Una sala lunga che va lontano
            const auto first = corners (centre, 58.0f, 25.0f);
            auto last = first;

            for (int i = 0; i < 6; ++i)
            {
                const auto scale = 1.0f - (float) i * 0.16f;
                addFrame (path, centre.translated (0.0f, -(float) i * 0.8f), 58.0f * scale, 25.0f * scale);
                last = corners (centre.translated (0.0f, -(float) i * 0.8f), 58.0f * scale, 25.0f * scale);
            }

            joinCorners (path, first, last);
            break;
        }

        case Mode::plate:
        {
            // La lastra appesa, vista di sbieco, con la sua griglia
            const std::array<juce::Point<float>, 4> plate { centre.translated (-34.0f, -14.0f), centre.translated (40.0f, -20.0f),
                                                            centre.translated (34.0f, 18.0f), centre.translated (-40.0f, 22.0f) };
            path.startNewSubPath (plate[0]);

            for (int i = 1; i <= 4; ++i)
                path.lineTo (plate[(size_t) (i % 4)]);

            for (int i = 1; i < 4; ++i)
            {
                const auto t = (float) i / 4.0f;
                path.startNewSubPath (plate[0] + (plate[1] - plate[0]) * t);
                path.lineTo (plate[3] + (plate[2] - plate[3]) * t);
            }

            for (int i = 1; i < 3; ++i)
            {
                const auto t = (float) i / 3.0f;
                path.startNewSubPath (plate[0] + (plate[3] - plate[0]) * t);
                path.lineTo (plate[1] + (plate[2] - plate[1]) * t);
            }

            path.startNewSubPath (plate[0]);
            path.lineTo (plate[0].x, centre.y - 32.0f);
            path.startNewSubPath (plate[1]);
            path.lineTo (plate[1].x, centre.y - 32.0f);
            break;
        }

        case Mode::space:
        {
            // Un pianeta di linee, che gira piano
            const auto radius = 27.0f;
            path.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));

            for (auto latitude : { -0.55f, 0.0f, 0.55f })
            {
                const auto halfWidth = radius * std::sqrt (1.0f - latitude * latitude);
                path.addEllipse (juce::Rectangle<float> (halfWidth * 2.0f, halfWidth * 0.5f).withCentre (centre.translated (0.0f, latitude * radius)));
            }

            for (int i = 0; i < 3; ++i)
            {
                const auto turn = std::abs (std::sin (time * 0.3f + (float) i * 1.05f));
                path.addEllipse (juce::Rectangle<float> (radius * 2.0f * turn, radius * 2.0f).withCentre (centre));
            }

            break;
        }

        case Mode::shimmer:
        {
            // Un cristallo che punta in alto
            const auto top = centre.translated (0.0f, -30.0f), bottom = centre.translated (0.0f, 26.0f);
            const std::array<juce::Point<float>, 4> belt { centre.translated (-26.0f, 0.0f), centre.translated (-6.0f, 7.0f),
                                                           centre.translated (26.0f, 0.0f), centre.translated (8.0f, -6.0f) };
            path.startNewSubPath (belt[0]);

            for (int i = 1; i <= 4; ++i)
                path.lineTo (belt[(size_t) (i % 4)]);

            for (const auto& point : belt)
            {
                path.startNewSubPath (top);
                path.lineTo (point);
                path.lineTo (bottom);
            }

            break;
        }

        case Mode::bloom:
        {
            // Onde che si allargano dal centro
            for (int i = 0; i < 4; ++i)
            {
                const auto step = std::fmod (time * 0.35f + (float) i / 4.0f, 1.0f);
                const auto radius = 6.0f + step * 30.0f;
                juce::Path ring;
                ring.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 1.6f).withCentre (centre));
                FxLook::strokeGlowing (g, ring, FxLook::violetLight.withAlpha ((1.0f - step) * (0.4f + 0.6f * light)), 1.2f);
            }

            path.addEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (centre));
            break;
        }
    }

    FxLook::strokeGlowing (g, path, FxLook::violetLight.withAlpha (0.45f + 0.55f * light), 1.2f);
}

// L'EQ del riverbero: la fascia che resta fra Low cut e High cut
void ReverbEditor::paintEqGraph (juce::Graphics& g)
{
    const auto area = eqGraph.toFloat();
    g.setColour (FxLook::background);
    g.fillRect (area);
    g.setColour (FxLook::edge);
    g.drawRect (area, 1.0f);

    const auto rate = reverb.getSampleRate() > 0.0 ? reverb.getSampleRate() : 48000.0;
    const auto low = EqFilters::highPass (rate, reverb.parameters.getRawParameterValue ("lowCut")->load(), 0.71);
    const auto high = EqFilters::lowPass (rate, reverb.parameters.getRawParameterValue ("highCut")->load(), 0.71);
    const auto plot = area.reduced (3.0f, 6.0f);
    juce::Path curve;

    for (int i = 0; i <= 60; ++i)
    {
        const auto hz = EqFilters::hzForPosition (i / 60.0);
        const auto db = (float) (20.0 * std::log10 (std::max (1.0e-6, low.magnitude (hz, rate) * high.magnitude (hz, rate))));
        const juce::Point<float> point { plot.getX() + plot.getWidth() * (float) i / 60.0f,
                                         juce::jmap (juce::jlimit (-24.0f, 0.0f, db), -24.0f, 0.0f, plot.getBottom(), plot.getY()) };

        if (i == 0)
            curve.startNewSubPath (point);
        else
            curve.lineTo (point);
    }

    FxLook::strokeGlowing (g, curve, FxLook::red, 1.4f);
    FxLook::smallText (g, "EQ", { area.getX(), area.getY() - 14.0f, area.getWidth(), 12.0f }, juce::Justification::centred, FxLook::text);
}

void ReverbEditor::paintBar (juce::Graphics& g)
{
    const auto area = barArea.toFloat();
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (area, 5.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (area, 5.0f), juce::PathStrokeType (1.0f));

    g.setColour (FxLook::violetLight);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (summary(), area.withTrimmedLeft (10.0f).withTrimmedRight (92.0f), juce::Justification::centredLeft, true);
}

juce::String ReverbEditor::summary() const
{
    const auto value = [this] (const char* id) { return reverb.parameters.getParameter (id)->getCurrentValueAsText(); };
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto synced = reverb.parameters.getRawParameterValue ("preSync")->load() > 0.5f;
    juce::String text;
    text << value ("mode") << dot << value ("color") << dot << value ("decay") << dot << "Size " << value ("size") << dot
         << "Pre " << value (synced ? "preNote" : "preDelay") << dot << "Mix " << value ("mix");

    if (reverb.parameters.getRawParameterValue ("freeze")->load() > 0.5f)
        text << dot << "FROZEN";

    const auto on = [this] (const char* id) { return reverb.parameters.getRawParameterValue (id)->load() > 0.5f; };

    if (on ("driveOn"))
        text << dot << "Drive " << value ("driveType") << " " << value ("drive");

    if (on ("duckOn"))
        text << dot << "Duck " << value ("duckAmount");

    if (on ("gateOn"))
        text << dot << "Gate " << value ("gateThreshold");

    return text;
}

//==============================================================================

void ReverbEditor::timerCallback()
{
    const auto frozen = reverb.parameters.getRawParameterValue ("freeze")->load() > 0.5f;
    const auto which = (Mode) juce::jlimit (0, ReverbProcessor::numModes - 1, (int) reverb.parameters.getRawParameterValue ("mode")->load());
    glow += (std::min (1.0f, reverb.getTailLevel()) - glow) * 0.15f;

    // Le particelle: ferme con il Freeze, salgono nello Shimmer, si allargano nel Bloom, altrimenti vagano piano
    if (! frozen)
    {
        time += 1.0f / 30.0f;

        for (auto& particle : particles)
        {
            const auto step = particle.speed * (0.002f + 0.004f * glow);

            if (which == Mode::shimmer)
            {
                particle.y -= step * 3.0f;
            }
            else if (which == Mode::bloom)
            {
                const auto dx = particle.x - 0.5f, dy = particle.y - 0.45f;
                const auto distance = std::max (0.02f, std::sqrt (dx * dx + dy * dy));
                particle.x += dx / distance * step * 1.5f;
                particle.y += dy / distance * step * 1.5f;

                if (distance > 0.7f)
                    particle.x = particle.y = 0.47f + 0.06f * particle.phase;
            }
            else
            {
                particle.x += std::sin (time * 0.5f + particle.phase * 6.28f) * step * 0.5f;
                particle.y += std::cos (time * 0.4f + particle.phase * 6.28f) * step * 0.3f;
            }

            particle.x -= std::floor (particle.x);
            particle.y -= std::floor (particle.y);
        }
    }

    updateButtons();
    repaint();
}

void ReverbEditor::updateButtons()
{
    const auto which = juce::jlimit (0, 2, (int) reverb.parameters.getRawParameterValue ("color")->load());

    for (int i = 0; i < 3; ++i)
        colorButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);

    const auto synced = reverb.parameters.getRawParameterValue ("preSync")->load() > 0.5f;
    preDelay.setVisible (! synced);
    preNote.setVisible (synced);

    const auto driveKind = juce::jlimit (0, 2, (int) reverb.parameters.getRawParameterValue ("driveType")->load());
    const auto after = reverb.parameters.getRawParameterValue ("drivePost")->load() > 0.5f;

    for (int i = 0; i < 3; ++i)
        driveTypeButtons[(size_t) i].setToggleState (i == driveKind, juce::dontSendNotification);

    driveWhereButtons[0].setToggleState (! after, juce::dontSendNotification);
    driveWhereButtons[1].setToggleState (after, juce::dontSendNotification);
}

void ReverbEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = reverb.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void ReverbEditor::stepMode (int direction)
{
    const auto now = (int) reverb.parameters.getRawParameterValue ("mode")->load();
    setValue ("mode", (float) ((now + direction + ReverbProcessor::numModes) % ReverbProcessor::numModes));
}

void ReverbEditor::showModeMenu()
{
    juce::Component::SafePointer<ReverbEditor> safe (this);
    juce::PopupMenu menu;
    const auto now = (int) reverb.parameters.getRawParameterValue ("mode")->load();

    for (int i = 0; i < ReverbProcessor::numModes; ++i)
        menu.addItem (ReverbProcessor::modeName ((Mode) i), true, i == now, [safe, i] { if (safe) safe->setValue ("mode", (float) i); });

    menu.showMenuAsync (juce::PopupMenu::Options());
}

void ReverbEditor::showMenu()
{
    juce::Component::SafePointer<ReverbEditor> safe (this);
    juce::PopupMenu menu, points, modes;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : ReverbProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : ReverbProcessor::startingPoints())
                    if (each.name == name)
                        safe->reverb.applyStartingPoint (each);
        });

    menu.addSeparator();
    const auto now = (int) reverb.parameters.getRawParameterValue ("mode")->load();

    for (int i = 0; i < ReverbProcessor::numModes; ++i)
        modes.addItem (ReverbProcessor::modeName ((Mode) i), true, i == now, [safe, i] { if (safe) safe->setValue ("mode", (float) i); });

    menu.addSubMenu ("Mode", modes);

    const auto frozen = reverb.parameters.getRawParameterValue ("freeze")->load() > 0.5f;
    const auto synced = reverb.parameters.getRawParameterValue ("preSync")->load() > 0.5f;
    menu.addItem ("Freeze", true, frozen, [safe, frozen] { if (safe) safe->setValue ("freeze", frozen ? 0.0f : 1.0f); });
    menu.addItem ("Pre-delay in time with the song", true, synced, [safe, synced] { if (safe) safe->setValue ("preSync", synced ? 0.0f : 1.0f); });
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

ReverbEditor::Target ReverbEditor::targetAt (juce::Point<float> point) const
{
    const auto area = screenArea.toFloat();

    if (juce::Rectangle<float> (area.getX(), area.getY() + 12.0f, 30.0f, 44.0f).contains (point))
        return Target::previousMode;

    if (juce::Rectangle<float> (area.getRight() - 30.0f, area.getY() + 12.0f, 30.0f, 44.0f).contains (point))
        return Target::nextMode;

    if (juce::Rectangle<float> (area.getCentreX() - 60.0f, area.getBottom() - 20.0f, 120.0f, 18.0f).contains (point))
        return Target::modeName;

    const auto outputDb = reverb.parameters.getRawParameterValue ("output")->load();

    if (FxLook::Meter::grip (outMeter, false, outputDb).contains (point))
        return Target::outputArrow;

    return Target::none;
}

void ReverbEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now == Target::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (now == Target::previousMode ? "The previous mode"
              : now == Target::nextMode     ? "The next mode"
              : now == Target::modeName     ? "Click: all the modes"
              : now == Target::outputArrow  ? "Output: drag up or down (double-click: back to 0 dB)"
              : screenArea.contains (event.getPosition()) ? "The space: it lights up with the tail. Right-click: starting points" : juce::String());
    repaint();
}

void ReverbEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ReverbEditor::mouseDown (const juce::MouseEvent& event)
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
        case Target::modeName:     showModeMenu(); break;

        case Target::outputArrow:
            dragging = Target::outputArrow;
            reverb.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Target::none:
            break;
    }
}

void ReverbEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging != Target::outputArrow)
        return;

    auto* output = reverb.parameters.getParameter ("output");
    const auto& range = output->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    output->setValueNotifyingHost (output->convertTo0to1 (std::round (db * 2.0f) / 2.0f)); // a mezzi dB
    repaint();
}

void ReverbEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::outputArrow)
        reverb.parameters.getParameter ("output")->endChangeGesture();

    dragging = Target::none;
    repaint();
}

void ReverbEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position) == Target::outputArrow)
        setValue ("output", 0.0f);
}
