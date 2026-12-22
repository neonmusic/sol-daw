#include "AutoFilterEditor.h"
#include "EqFilters.h"

namespace
{
    using Type = AutoFilterProcessor::Type;

    constexpr float topDb = 24.0f, bottomDb = -54.0f;
    constexpr int tabHeight = 26;
    const std::array<const char*, 3> sourceNames { "LFO", "ENVELOPE", "RHYTHM" };
    const std::array<const char*, 3> sourceParameters { "lfoOn", "envOn", "rhythmOn" };

    juce::Rectangle<float> shapeBox (int shape) { return { 508.0f + (float) shape * 30.0f, 86.0f, 27.0f, 22.0f }; }
}

AutoFilterEditor::AutoFilterEditor (AutoFilterProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), filter (processorToShow),
      cutoff (processorToShow.parameters, "cutoff", "CUTOFF"),
      resonance (processorToShow.parameters, "resonance", "RES"),
      drive (processorToShow.parameters, "drive", "DRIVE"),
      lfoNote (processorToShow.parameters, "lfoNote", "RATE"),
      lfoHz (processorToShow.parameters, "lfoHz", "RATE"),
      lfoAmount (processorToShow.parameters, "lfoAmount", "AMOUNT"),
      lfoSpread (processorToShow.parameters, "lfoSpread", "SPREAD"),
      lfoSmooth (processorToShow.parameters, "lfoSmooth", "SMOOTH"),
      envAmount (processorToShow.parameters, "envAmount", "AMOUNT"),
      envAttack (processorToShow.parameters, "envAttack", "ATTACK"),
      envRelease (processorToShow.parameters, "envRelease", "RELEASE"),
      envSense (processorToShow.parameters, "envSense", "SENSE"),
      rhythmNote (processorToShow.parameters, "rhythmNote", "RATE"),
      rhythmGlide (processorToShow.parameters, "rhythmGlide", "GLIDE"),
      rhythmAmount (processorToShow.parameters, "rhythmAmount", "AMOUNT"),
      rhythmSwing (processorToShow.parameters, "rhythmSwing", "SWING"),
      rangeFrom (processorToShow.parameters, "rangeFrom", "FROM"),
      rangeTo (processorToShow.parameters, "rangeTo", "TO"),
      mix (processorToShow.parameters, "mix", "Mix "),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain"),
      lfoSync (processorToShow.parameters, "lfoSync", "Sync"),
      restart (processorToShow.parameters, "restart", "Restart on play")
{
    for (auto* component : std::initializer_list<juce::Component*> { &cutoff, &resonance, &drive, &mix, &autoGain, &drawerButton })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &lfoNote, &lfoHz, &lfoAmount, &lfoSpread, &lfoSmooth, &lfoSync,
                                                                      &envAmount, &envAttack, &envRelease, &envSense, &sourceButton,
                                                                      &rhythmNote, &rhythmGlide, &rhythmAmount, &rhythmSwing,
                                                                      &rangeFrom, &rangeTo, &restart })
        addChildComponent (*component);

    cutoff.setTooltip ("Where the filter cuts (also: drag the dot on the screen left and right)");
    resonance.setTooltip ("The peak at the cutoff: higher = the filter sings (also: drag the dot up and down, or the mouse wheel on the screen)");
    drive.setTooltip ("Character before the filter: small sounds come up, the peaks bend");
    mix.setTooltip ("How much filtered sound: below 100 % part of the clean sound stays (drag up or down)");
    autoGain.setTooltip ("Auto gain: the volume stays about the same while the filter closes or opens (slowly: it doesn't undo the rhythm)");
    lfoNote.setTooltip ("How fast the LFO turns, in time with the song");
    lfoHz.setTooltip ("How fast the LFO turns, in Hz (Sync off)");
    lfoSync.setTooltip ("Sync: the LFO follows the tempo of the song (notes) instead of Hz");
    lfoAmount.setTooltip ("How far the LFO moves the filter (up to 4 octaves each way); negative = the other way round");
    lfoSpread.setTooltip ("Left and right move apart: at 180 ° one opens while the other closes (the sound gets wide)");
    lfoSmooth.setTooltip ("Softens the steps of Square and Random (and rounds the others)");
    envAmount.setTooltip ("How far the sound opens the filter when it plays loud; negative = it closes it");
    envAttack.setTooltip ("How fast the filter follows when the sound gets louder");
    envRelease.setTooltip ("How fast the filter goes back when the sound gets quieter");
    envSense.setTooltip ("Sensitivity: up = quiet sounds move the filter too");
    sourceButton.setTooltip ("Which sound the Envelope listens to: this track, or another channel (the kick that opens the bass filter)");
    rhythmNote.setTooltip ("How long each step lasts, in time with the song");
    rhythmGlide.setTooltip ("How the filter slides from one step to the next: 0 = it jumps");
    rhythmAmount.setTooltip ("How far the short steps close the filter (tall step = the Cutoff); negative = short steps open it");
    rhythmSwing.setTooltip ("Swing: every second step comes a little later");
    rangeFrom.setTooltip ("The movement never goes below this frequency (off = no limit)");
    rangeTo.setTooltip ("The movement never goes above this frequency (off = no limit)");
    restart.setTooltip ("When you press Play, the LFO and the Rhythm start again from the bar (always in the same place in the song)");

    const std::array<const char*, AutoFilterProcessor::numTypes> typeTips { "Low pass: lets the lows through, cuts the highs",
                                                                             "High pass: lets the highs through, cuts the lows",
                                                                             "Band pass: only a band around the cutoff",
                                                                             "Notch: removes a band around the cutoff" };

    for (int i = 0; i < AutoFilterProcessor::numTypes; ++i)
    {
        auto& button = typeButtons[(size_t) i];
        button.setButtonText (AutoFilterProcessor::typeName ((Type) i));
        button.setTooltip (typeTips[(size_t) i]);
        button.onClick = [this, i] { setValue ("type", (float) i); };
        buttons.push_back (&button);
    }

    for (int i = 0; i < AutoFilterProcessor::numSlopes; ++i)
    {
        auto& button = slopeButtons[(size_t) i];
        button.setButtonText (juce::String ((i + 1) * 12));
        button.setTooltip ("Slope: " + juce::String ((i + 1) * 12) + " dB per octave (higher = steeper)");
        button.onClick = [this, i] { setValue ("slope", (float) i); };
        buttons.push_back (&button);
    }

    characterButtons[0].setButtonText ("Clean");
    characterButtons[0].setTooltip ("Clean: a precise, clean filter");
    characterButtons[1].setButtonText ("Warm");
    characterButtons[1].setTooltip ("Warm: like an analog filter, the sound bends inside it and the resonance sings");

    for (int i = 0; i < 2; ++i)
    {
        characterButtons[(size_t) i].onClick = [this, i] { setValue ("character", (float) i); };
        buttons.push_back (&characterButtons[(size_t) i]);
    }

    buttons.push_back (&drawerButton);
    buttons.push_back (&sourceButton);

    for (auto* button : buttons)
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);

        if (button != &sourceButton)
            addAndMakeVisible (*button);
    }

    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };
    sourceButton.onClick = [this] { showSourceMenu(); };

    updateButtons();
    showTab (filter.parameters.state.getProperty ("tab", 0));
    setDrawerOpen (filter.parameters.state.getProperty ("drawerOpen", false));
    trail.fill (filter.getCurrentCutoff (0));
    startTimerHz (30);
}

AutoFilterEditor::~AutoFilterEditor()
{
    stopTimer();

    for (auto* button : buttons)
        button->setLookAndFeel (nullptr);
}

void AutoFilterEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    filter.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: Movement range and Restart on play");

    for (auto* component : std::initializer_list<juce::Component*> { &rangeFrom, &rangeTo, &restart })
        component->setVisible (drawerOpen);

    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

void AutoFilterEditor::showTab (int which)
{
    tab = juce::jlimit (0, 2, which);
    filter.parameters.state.setProperty ("tab", tab, nullptr);
    const auto synced = value ("lfoSync") > 0.5f;

    lfoNote.setVisible (tab == 0 && synced);
    lfoHz.setVisible (tab == 0 && ! synced);

    for (auto* component : std::initializer_list<juce::Component*> { &lfoAmount, &lfoSpread, &lfoSmooth, &lfoSync })
        component->setVisible (tab == 0);

    for (auto* component : std::initializer_list<juce::Component*> { &envAmount, &envAttack, &envRelease, &envSense, &sourceButton })
        component->setVisible (tab == 1);

    for (auto* component : std::initializer_list<juce::Component*> { &rhythmNote, &rhythmGlide, &rhythmAmount, &rhythmSwing })
        component->setVisible (tab == 2);

    repaint();
}

//==============================================================================
// Disposizione

void AutoFilterEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    screen = { 60, 10, 328, 144 };
    sourcesArea = { 500, 8, 258, 220 };
    movementArea = { 508, 38, 242, 40 };
    stepsArea = { 508, 84, 242, 54 };
    outMeter = { 762, 8, 50, 220 };

    for (size_t i = 0; i < typeButtons.size(); ++i)
        typeButtons[i].setBounds (60 + (int) i * 58, 162, 55, 22);

    for (size_t i = 0; i < slopeButtons.size(); ++i)
        slopeButtons[i].setBounds (296 + (int) i * 23, 162, 21, 22);

    autoGain.setBounds (60, 198, 76, 22);
    mix.setBounds (142, 198, 92, 22);
    drawerButton.setBounds (240, 198, 86, 22);

    cutoff.setBounds (396, 6, 92, 112);
    resonance.setBounds (392, 118, 52, 74);
    drive.setBounds (444, 118, 52, 74);
    characterButtons[0].setBounds (396, 198, 45, 22);
    characterButtons[1].setBounds (444, 198, 45, 22);

    // LFO
    lfoSync.setBounds (690, 86, 60, 22);
    lfoNote.setBounds (508, 118, 60, 80);
    lfoHz.setBounds (508, 118, 60, 80);
    lfoAmount.setBounds (569, 118, 60, 80);
    lfoSpread.setBounds (630, 118, 60, 80);
    lfoSmooth.setBounds (691, 118, 60, 80);

    // Envelope
    sourceButton.setBounds (580, 86, 170, 22);
    envAmount.setBounds (508, 118, 60, 80);
    envAttack.setBounds (569, 118, 60, 80);
    envRelease.setBounds (630, 118, 60, 80);
    envSense.setBounds (691, 118, 60, 80);

    // Rhythm
    rhythmNote.setBounds (508, 142, 60, 80);
    rhythmGlide.setBounds (569, 142, 60, 80);
    rhythmAmount.setBounds (630, 142, 60, 80);
    rhythmSwing.setBounds (691, 142, 60, 80);

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    rangeFrom.setBounds (drawerArea.getX() + 8, 50, 84, 96);
    rangeTo.setBounds (drawerArea.getX() + 100, 50, 84, 96);
    restart.setBounds (drawerArea.getX() + 10, 156, drawerArea.getWidth() - 20, 22);
}

//==============================================================================
// Lo schermo

float AutoFilterEditor::xForHz (double hz) const
{
    return (float) screen.getX() + 2.0f + (float) EqFilters::positionForHz (hz) * ((float) screen.getWidth() - 4.0f);
}

double AutoFilterEditor::hzForX (float x) const
{
    return EqFilters::hzForPosition (juce::jlimit (0.0, 1.0, (double) ((x - (float) screen.getX() - 2.0f) / ((float) screen.getWidth() - 4.0f))));
}

float AutoFilterEditor::yForDb (float db) const
{
    return juce::jmap (juce::jlimit (bottomDb, topDb, db), bottomDb, topDb, (float) screen.getBottom() - 4.0f, (float) screen.getY() + 18.0f);
}

juce::Point<float> AutoFilterEditor::dotPosition() const
{
    const auto which = (Type) juce::jlimit (0, AutoFilterProcessor::numTypes - 1, (int) value ("type"));
    const auto hz = (double) value ("cutoff");
    const auto db = which == Type::notch ? 0.0f : AutoFilterProcessor::magnitudeDb (which, (int) value ("slope"), value ("resonance"), hz, hz);
    return { xForHz (hz), yForDb (db) };
}

void AutoFilterEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", filter.getInputLevel (0), filter.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = value ("output");
    FxLook::Meter::paint (g, outMeter, "OUT", filter.getOutputLevel (0), filter.getOutputLevel (1), outputDb, false,
                          dragging.kind == Kind::outputArrow || hovered.kind == Kind::outputArrow);

    paintScreen (g);
    paintSources (g);

    if (dragging.kind == Kind::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + filter.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("ADVANCED", juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);
        FxLook::smallText (g, "Movement range", { (float) drawerArea.getX() + 10.0f, 32.0f, 160.0f, 14.0f }, juce::Justification::centredLeft, FxLook::text);
        const auto notes = juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 184.0f, (float) drawerArea.getWidth() - 20.0f, 40.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText ("The movement stays between From and To. Restart: LFO and Rhythm start from the bar on Play.",
                          notes.toNearestInt(), juce::Justification::topLeft, 3);
    }
}

void AutoFilterEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screen.toFloat();
    FxLook::paintWell (g, area);
    const auto which = (Type) juce::jlimit (0, AutoFilterProcessor::numTypes - 1, (int) value ("type"));
    const auto slopeIndex = juce::jlimit (0, AutoFilterProcessor::numSlopes - 1, (int) value ("slope"));
    const auto res = value ("resonance");

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));
        spectrum.paint (g, area.reduced (2.0f));

        g.setColour (juce::Colour (0xff17191f));

        for (auto hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
            g.drawVerticalLine ((int) xForHz (hz), area.getY() + 1.0f, area.getBottom() - 1.0f);

        for (auto db : { -24.0f, -48.0f })
            g.drawHorizontalLine ((int) yForDb (db), area.getX() + 1.0f, area.getRight() - 1.0f);

        g.setColour (juce::Colour (0xff23262d));
        g.drawHorizontalLine ((int) yForDb (0.0f), area.getX() + 1.0f, area.getRight() - 1.0f);

        const auto curveAt = [&] (float hz)
        {
            juce::Path path;
            path.startNewSubPath (area.getX() + 2.0f, yForDb (AutoFilterProcessor::magnitudeDb (which, slopeIndex, res, hz, hzForX (area.getX() + 2.0f))));

            for (float x = area.getX() + 4.0f; x <= area.getRight() - 2.0f; x += 2.0f)
                path.lineTo (x, yForDb (AutoFilterProcessor::magnitudeDb (which, slopeIndex, res, hz, hzForX (x))));

            return path;
        };

        // La scia: dove è passata la curva negli ultimi giri (la più vecchia la più trasparente)
        for (size_t i = 0; i + 1 < trail.size(); ++i)
        {
            g.setColour (FxLook::violet.withAlpha (0.04f + 0.2f * (float) i / (float) trail.size()));
            g.strokePath (curveAt (trail[i]), juce::PathStrokeType (1.0f));
        }

        const auto now = filter.getCurrentCutoff (0);
        FxLook::strokeGlowing (g, curveAt (now), FxLook::violetLight, 1.6f);

        // Fin dove si muove (gli ultimi 2 secondi), in basso
        auto low = now, high = now;

        for (size_t i = movementPoints.size() - 240; i < movementPoints.size(); ++i)
        {
            low = std::min (low, movementPoints[i]);
            high = std::max (high, movementPoints[i]);
        }

        const auto rangeY = area.getBottom() - 8.0f;
        g.setColour (FxLook::magenta.withAlpha (0.2f));
        g.fillRect (juce::Rectangle<float> (xForHz (low), rangeY, std::max (2.0f, xForHz (high) - xForHz (low)), 4.0f));
        g.setColour (FxLook::magenta);
        g.fillRect (juce::Rectangle<float> (xForHz (now) - 1.5f, rangeY - 1.0f, 3.0f, 6.0f));

        // Il pallino che corre sulla curva
        const auto movingDb = which == Type::notch ? 0.0f : AutoFilterProcessor::magnitudeDb (which, slopeIndex, res, now, now);
        const juce::Point<float> moving { xForHz (now), yForDb (movingDb) };
        g.setColour (FxLook::magenta.withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (moving));
        g.setColour (FxLook::magenta);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (moving));

        // Il pallino da trascinare (il Cutoff e la Resonance di adesso)
        const auto dot = dotPosition();
        const auto active = hovered.kind == Kind::dot || dragging.kind == Kind::dot;
        g.setColour (active ? FxLook::violetLight : juce::Colours::white);
        g.drawEllipse (juce::Rectangle<float> (active ? 17.0f : 14.0f, active ? 17.0f : 14.0f).withCentre (dot), 1.5f);
        g.setColour (FxLook::red);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (dot));

        for (auto [hz, label] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
            FxLook::smallText (g, label, { xForHz (hz) + 3.0f, area.getBottom() - 22.0f, 30.0f, 12.0f }, juce::Justification::centredLeft,
                               juce::Colour (0xff4b4f57));

        if (dragging.kind == Kind::dot)
        {
            const auto text = filter.parameters.getParameter ("cutoff")->getCurrentValueAsText() + juce::String::fromUTF8 (" \xc2\xb7 Res ")
                            + filter.parameters.getParameter ("resonance")->getCurrentValueAsText();
            auto label = juce::Rectangle<float> (110.0f, 16.0f).withCentre (dot.translated (0.0f, dot.y > area.getCentreY() ? -20.0f : 20.0f));
            label = label.constrainedWithin (area.reduced (3.0f));
            g.setColour (FxLook::well.withAlpha (0.85f));
            g.fillRect (label);
            FxLook::smallText (g, text, label, juce::Justification::centred, FxLook::text);
        }
    }

    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    FxLook::smallText (g, AutoFilterProcessor::typeName (which).toUpperCase() + dot + juce::String ((slopeIndex + 1) * 12) + " dB" + dot
                              + (value ("character") > 0.5f ? "WARM" : "CLEAN"),
                       { area.getX() + 9.0f, area.getY() + 4.0f, 220.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);

    juce::StringArray active;

    for (size_t i = 0; i < 3; ++i)
        if (value (sourceParameters[i]) > 0.5f)
            active.add (i == 1 ? "ENV" : sourceNames[i]);

    FxLook::smallText (g, active.isEmpty() ? juce::String ("MANUAL") : active.joinIntoString (" + "),
                       { area.getRight() - 129.0f, area.getY() + 4.0f, 120.0f, 12.0f }, juce::Justification::centredRight);
}

void AutoFilterEditor::paintSources (juce::Graphics& g)
{
    const auto box = sourcesArea.toFloat();
    g.setColour (juce::Colour (0xff101216));
    g.fillPath (FxLook::chamfered (box, 6.0f));
    g.setColour (FxLook::edge);
    g.strokePath (FxLook::chamfered (box, 6.0f), juce::PathStrokeType (1.0f));

    // Le linguette, ognuna con la sua lucina
    const auto width = box.getWidth() / 3.0f;

    for (int i = 0; i < 3; ++i)
    {
        const auto x = box.getX() + (float) i * width;
        const auto on = value (sourceParameters[(size_t) i]) > 0.5f;
        const auto selected = tab == i;
        const juce::Point<float> led { x + 15.0f, box.getY() + 13.0f };

        if (on)
        {
            g.setColour (FxLook::red.withAlpha (hovered == Target { Kind::led, i } ? 0.45f : 0.25f));
            g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (led));
        }

        g.setColour (on ? FxLook::red : (hovered == Target { Kind::led, i } ? FxLook::dim : FxLook::edge));
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (led));

        g.setColour (selected ? juce::Colours::white : (hovered == Target { Kind::tab, i } ? FxLook::text : FxLook::dim));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (sourceNames[(size_t) i], juce::Rectangle<float> (x + 25.0f, box.getY() + 4.0f, width - 27.0f, 18.0f), juce::Justification::centredLeft, false);

        if (selected)
        {
            g.setColour (FxLook::red);
            g.fillRect (juce::Rectangle<float> (x + 6.0f, box.getY() + (float) tabHeight - 3.0f, width - 12.0f, 2.0f));
        }
    }

    paintMovement (g, movementArea.toFloat());

    if (tab == 0)
        paintShapes (g);
    else if (tab == 1)
        FxLook::smallText (g, "Listens to", { 508.0f, 86.0f, 70.0f, 22.0f }, juce::Justification::centredLeft, FxLook::text);
    else
        paintSteps (g);
}

void AutoFilterEditor::paintMovement (juce::Graphics& g, juce::Rectangle<float> area)
{
    FxLook::paintWell (g, area);
    const auto inside = area.reduced (3.0f, 4.0f);
    const auto yFor = [inside] (float hz) { return inside.getBottom() - (float) EqFilters::positionForHz (hz) * inside.getHeight(); };

    // Il Cutoff di adesso, tratteggiato
    const auto manual = yFor (value ("cutoff"));
    for (auto x = inside.getX(); x < inside.getRight(); x += 6.0f)
    {
        g.setColour (FxLook::red.withAlpha (0.35f));
        g.drawHorizontalLine ((int) manual, x, std::min (x + 3.0f, inside.getRight()));
    }

    juce::Path path;

    for (size_t i = 0; i < movementPoints.size(); ++i)
    {
        const auto x = inside.getX() + inside.getWidth() * (float) i / (float) (movementPoints.size() - 1);
        const auto y = yFor (movementPoints[i]);

        if (i == 0)
            path.startNewSubPath (x, y);
        else
            path.lineTo (x, y);
    }

    FxLook::strokeGlowing (g, path, FxLook::violet, 1.2f);
    FxLook::smallText (g, "MOVEMENT", { area.getX() + 6.0f, area.getY() + 2.0f, 70.0f, 11.0f }, juce::Justification::centredLeft, juce::Colour (0xff4b4f57));
    FxLook::smallText (g, EqFilters::hzText (filter.getCurrentCutoff (0)), { area.getRight() - 66.0f, area.getY() + 2.0f, 60.0f, 11.0f },
                       juce::Justification::centredRight, FxLook::violetLight);
}

void AutoFilterEditor::paintShapes (juce::Graphics& g)
{
    const auto current = (int) value ("lfoShape");

    for (int i = 0; i < AutoFilterProcessor::numShapes; ++i)
    {
        const auto box = shapeBox (i);
        const auto selected = current == i;
        g.setColour (selected ? FxLook::red : FxLook::panel);
        g.fillPath (FxLook::chamfered (box, 3.0f));
        g.setColour (selected ? FxLook::red.brighter (0.3f) : (hovered == Target { Kind::shape, i } ? FxLook::red.withAlpha (0.7f) : FxLook::edge));
        g.strokePath (FxLook::chamfered (box, 3.0f), juce::PathStrokeType (1.0f));

        juce::Path wave;

        for (int n = 0; n <= 20; ++n)
        {
            const auto t = (double) n / 20.0;
            const auto v = AutoFilterProcessor::shapeValue (i, i == AutoFilterProcessor::numShapes - 1 ? std::floor (t * 4.0) + 7.0 : t);
            const juce::Point<float> point { box.getX() + 4.0f + (float) t * (box.getWidth() - 8.0f), box.getCentreY() - v * 6.0f };

            if (n == 0)
                wave.startNewSubPath (point);
            else
                wave.lineTo (point);
        }

        g.setColour (selected ? juce::Colours::white : FxLook::text);
        g.strokePath (wave, juce::PathStrokeType (1.3f));
    }
}

void AutoFilterEditor::paintSteps (juce::Graphics& g)
{
    const auto area = stepsArea.toFloat();
    FxLook::paintWell (g, area);
    const auto inside = area.reduced (3.0f);
    const auto width = inside.getWidth() / (float) AutoFilterProcessor::numSteps;
    const auto playing = value ("rhythmOn") > 0.5f;
    const auto now = filter.getCurrentStep();

    for (int i = 0; i < AutoFilterProcessor::numSteps; ++i)
    {
        const auto height = juce::jmax (2.0f, value (("step" + juce::String (i + 1)).toRawUTF8()) * inside.getHeight());
        const auto bar = juce::Rectangle<float> (inside.getX() + (float) i * width + 1.5f, inside.getBottom() - height, width - 3.0f, height);
        const auto current = playing && now == i;
        auto colour = current ? FxLook::magenta : (i % 4 == 0 ? FxLook::violet : FxLook::violetDark);

        if (! playing)
            colour = colour.withMultipliedSaturation (0.5f).withMultipliedBrightness (0.7f);

        if (current)
        {
            g.setColour (FxLook::magenta.withAlpha (0.25f));
            g.fillRect (bar.expanded (3.0f, 2.0f));
        }

        g.setColour (colour);
        g.fillRect (bar);
    }
}

//==============================================================================

void AutoFilterEditor::timerCallback()
{
    spectrum.update (filter.getSpectrum(), filter.getSampleRate());

    std::rotate (trail.begin(), trail.begin() + 1, trail.end());
    trail.back() = filter.getCurrentCutoff (0);

    const auto count = (int) movementPoints.size();

    for (int i = 0; i < count; ++i)
        movementPoints[(size_t) i] = filter.getMovement (AutoFilterProcessor::movementSize - count + i);

    updateButtons();
    repaint();
}

void AutoFilterEditor::updateButtons()
{
    const auto which = (int) value ("type");
    const auto slopeIndex = (int) value ("slope");
    const auto warm = value ("character") > 0.5f;

    for (int i = 0; i < AutoFilterProcessor::numTypes; ++i)
        typeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);

    for (int i = 0; i < AutoFilterProcessor::numSlopes; ++i)
        slopeButtons[(size_t) i].setToggleState (i == slopeIndex, juce::dontSendNotification);

    characterButtons[0].setToggleState (! warm, juce::dontSendNotification);
    characterButtons[1].setToggleState (warm, juce::dontSendNotification);

    const auto synced = value ("lfoSync") > 0.5f;
    lfoNote.setVisible (tab == 0 && synced);
    lfoHz.setVisible (tab == 0 && ! synced);

    const auto name = sourceName() + juce::String::fromUTF8 ("  \xe2\x96\xbe");

    if (sourceButton.getButtonText() != name)
        sourceButton.setButtonText (name);
}

float AutoFilterEditor::value (const char* id) const
{
    return filter.parameters.getRawParameterValue (id)->load();
}

void AutoFilterEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = filter.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

juce::String AutoFilterEditor::sourceName() const
{
    const auto [kind, index] = filter.getEnvelopeSource();

    if (kind == Sidechain::Kind::none)
        return "This track";

    if (Sidechain::listChoices != nullptr)
        for (const auto& choice : Sidechain::listChoices (&filter))
            if (choice.kind == kind && choice.index == index)
                return choice.name;

    return "(gone)";
}

void AutoFilterEditor::showSourceMenu()
{
    juce::Component::SafePointer<AutoFilterEditor> safe (this);
    const auto choices = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&filter) : std::vector<Sidechain::Choice>();
    const auto [kind, index] = filter.getEnvelopeSource();
    juce::PopupMenu menu;
    menu.addItem ("This track", true, kind == Sidechain::Kind::none, [safe] { if (safe) safe->filter.setEnvelopeSource (Sidechain::Kind::none, -1); });

    if (! choices.empty())
        menu.addSeparator();

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, choice.kind == kind && choice.index == index, [safe, choice]
        {
            if (safe)
                safe->filter.setEnvelopeSource (choice.kind, choice.index);
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sourceButton));
}

void AutoFilterEditor::showMenu()
{
    juce::Component::SafePointer<AutoFilterEditor> safe (this);
    const auto set = [safe] (const juce::String& id, float plainValue) { return [safe, id, plainValue] { if (safe) safe->setValue (id, plainValue); }; };
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : AutoFilterProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : AutoFilterProcessor::startingPoints())
                    if (each.name == name)
                        safe->filter.applyStartingPoint (each);
        });

    menu.addSeparator();
    juce::PopupMenu types, slopes, shapes, patterns;

    for (int i = 0; i < AutoFilterProcessor::numTypes; ++i)
        types.addItem (AutoFilterProcessor::typeName ((Type) i), true, (int) value ("type") == i, set ("type", (float) i));

    for (int i = 0; i < AutoFilterProcessor::numSlopes; ++i)
        slopes.addItem (juce::String ((i + 1) * 12) + " dB per octave", true, (int) value ("slope") == i, set ("slope", (float) i));

    for (int i = 0; i < AutoFilterProcessor::numShapes; ++i)
        shapes.addItem (AutoFilterProcessor::shapeName (i), true, (int) value ("lfoShape") == i, set ("lfoShape", (float) i));

    for (const auto& [name, heights] : AutoFilterProcessor::rhythmPatterns())
        patterns.addItem (name, [safe, pattern = heights] { if (safe) { safe->filter.setSteps (pattern); safe->showTab (2); } });

    menu.addSubMenu ("Filter type", types);
    menu.addSubMenu ("Slope", slopes);
    menu.addItem ("Warm (analog character)", true, value ("character") > 0.5f, set ("character", value ("character") > 0.5f ? 0.0f : 1.0f));
    menu.addSeparator();

    for (int i = 0; i < 3; ++i)
    {
        const auto on = value (sourceParameters[(size_t) i]) > 0.5f;
        const juce::String names[] { "LFO", "Envelope", "Rhythm" };
        menu.addItem (names[i] + " on", true, on, [safe, i, on] { if (safe) { safe->setValue (sourceParameters[(size_t) i], on ? 0.0f : 1.0f); safe->showTab (i); } });
    }

    menu.addSubMenu ("LFO shape", shapes);
    menu.addItem ("LFO in time with the song (Sync)", true, value ("lfoSync") > 0.5f, set ("lfoSync", value ("lfoSync") > 0.5f ? 0.0f : 1.0f));
    menu.addSubMenu ("Rhythm pattern", patterns);
    menu.addItem ("Envelope listens to...", [safe] { if (safe) { safe->showTab (1); safe->showSourceMenu(); } });
    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (Movement range, Restart on play)", [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Cutoff and Resonance back to the start", [safe]
    {
        if (safe)
        {
            safe->setValue ("cutoff", 2000.0f);
            safe->setValue ("resonance", 0.2f);
        }
    });
    menu.addItem ("Output back to 0 dB", set ("output", 0.0f));
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

AutoFilterEditor::Target AutoFilterEditor::targetAt (juce::Point<float> point) const
{
    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (point))
        return { Kind::outputArrow, 0 };

    if (screen.toFloat().contains (point))
        return { dotPosition().getDistanceFrom (point) < 12.0f ? Kind::dot : Kind::screen, 0 };

    const auto box = sourcesArea.toFloat();
    const auto width = box.getWidth() / 3.0f;

    for (int i = 0; i < 3; ++i)
    {
        const auto x = box.getX() + (float) i * width;

        if (juce::Rectangle<float> (x + 3.0f, box.getY(), 22.0f, (float) tabHeight).contains (point))
            return { Kind::led, i };

        if (juce::Rectangle<float> (x + 25.0f, box.getY(), width - 25.0f, (float) tabHeight).contains (point))
            return { Kind::tab, i };
    }

    if (tab == 0)
        for (int i = 0; i < AutoFilterProcessor::numShapes; ++i)
            if (shapeBox (i).contains (point))
                return { Kind::shape, i };

    if (tab == 2 && stepsArea.toFloat().contains (point))
        return { Kind::steps, 0 };

    return {};
}

void AutoFilterEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now.kind == Kind::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now.kind == Kind::dot         ? juce::MouseCursor::DraggingHandCursor
                  : now.kind == Kind::steps       ? juce::MouseCursor::CrosshairCursor
                  : now.kind == Kind::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);

    switch (now.kind)
    {
        case Kind::outputArrow: setTooltip ("Output: drag up or down (double-click: back to 0 dB)"); break;
        case Kind::dot:         setTooltip ("Drag: left and right = Cutoff, up and down = Resonance (double-click: back to the start)"); break;
        case Kind::screen:      setTooltip ("Click to move the Cutoff there, then drag; mouse wheel = Resonance. Right-click: all the commands"); break;
        case Kind::led:         setTooltip (juce::String ("Turn the ") + (now.index == 0 ? "LFO" : now.index == 1 ? "Envelope" : "Rhythm") + " on or off (they can work together)"); break;
        case Kind::tab:         setTooltip (now.index == 0 ? "LFO: the filter moves by itself, in waves"
                                          : now.index == 1 ? "Envelope: the filter follows the volume of the sound"
                                                           : "Rhythm: the filter follows 16 steps you draw, in time with the song"); break;
        case Kind::shape:       setTooltip ("LFO shape: " + AutoFilterProcessor::shapeName (now.index)); break;
        case Kind::steps:       setTooltip ("Draw the steps: click and drag across them (right-click: ready patterns)"); break;
        case Kind::none:        setTooltip (movementArea.contains (event.getPosition()) ? "Where the filter has been (the last 4 seconds): all the sources together; dashed = the Cutoff"
                                                                                        : juce::String()); break;
    }

    repaint();
}

void AutoFilterEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::none && hovered.kind != Kind::none)
    {
        hovered = {};
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void AutoFilterEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = {};

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    const auto target = targetAt (event.position);

    switch (target.kind)
    {
        case Kind::screen:
        case Kind::dot:
        {
            auto* cutoffParameter = filter.parameters.getParameter ("cutoff");
            cutoffParameter->beginChangeGesture();
            filter.parameters.getParameter ("resonance")->beginChangeGesture();

            if (target.kind == Kind::screen)
                cutoffParameter->setValueNotifyingHost (cutoffParameter->convertTo0to1 ((float) hzForX (event.position.x)));

            dragging = { Kind::dot, 0 };
            dragStart = event.position;
            startResonance = value ("resonance");
            break;
        }

        case Kind::outputArrow:
            dragging = target;
            filter.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Kind::tab:   showTab (target.index); break;

        case Kind::led:
            setValue (sourceParameters[(size_t) target.index], value (sourceParameters[(size_t) target.index]) > 0.5f ? 0.0f : 1.0f);
            showTab (target.index);
            break;

        case Kind::shape: setValue ("lfoShape", (float) target.index); break;

        case Kind::steps:
            dragging = target;
            lastStep = -1;
            setStepAt (event.position);
            break;

        case Kind::none:
            break;
    }

    repaint();
}

void AutoFilterEditor::setStepAt (juce::Point<float> point)
{
    const auto inside = stepsArea.toFloat().reduced (3.0f);
    const auto width = inside.getWidth() / (float) AutoFilterProcessor::numSteps;
    const auto step = juce::jlimit (0, AutoFilterProcessor::numSteps - 1, (int) ((point.x - inside.getX()) / width));
    const auto height = juce::jlimit (0.0f, 1.0f, (inside.getBottom() - point.y) / inside.getHeight());
    const auto from = lastStep < 0 ? step : std::min (lastStep, step), to = lastStep < 0 ? step : std::max (lastStep, step);

    // Trascinando veloce si salta qualche passo: si riempiono anche quelli in mezzo
    for (int i = from; i <= to; ++i)
        if (auto* parameter = filter.parameters.getParameter ("step" + juce::String (i + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (height));
            parameter->endChangeGesture();
        }

    lastStep = step;
    repaint();
}

void AutoFilterEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging.kind == Kind::dot)
    {
        auto* cutoffParameter = filter.parameters.getParameter ("cutoff");
        auto* resonanceParameter = filter.parameters.getParameter ("resonance");
        cutoffParameter->setValueNotifyingHost (cutoffParameter->convertTo0to1 ((float) hzForX (event.position.x)));
        const auto res = juce::jlimit (0.0f, 1.0f, startResonance + (dragStart.y - event.position.y) / 120.0f);
        resonanceParameter->setValueNotifyingHost (resonanceParameter->convertTo0to1 (res));
    }
    else if (dragging.kind == Kind::outputArrow)
    {
        auto* parameter = filter.parameters.getParameter ("output");
        const auto& range = parameter->getNormalisableRange();
        const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
    }
    else if (dragging.kind == Kind::steps)
    {
        setStepAt (event.position);
    }

    repaint();
}

void AutoFilterEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::dot)
    {
        filter.parameters.getParameter ("cutoff")->endChangeGesture();
        filter.parameters.getParameter ("resonance")->endChangeGesture();
    }
    else if (dragging.kind == Kind::outputArrow)
    {
        filter.parameters.getParameter ("output")->endChangeGesture();
    }

    dragging = {};
    repaint();
}

void AutoFilterEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    const auto target = targetAt (event.position);

    if (target.kind == Kind::outputArrow)
    {
        setValue ("output", 0.0f);
    }
    else if (target.kind == Kind::dot)
    {
        setValue ("cutoff", 2000.0f);
        setValue ("resonance", 0.2f);
    }
}

void AutoFilterEditor::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (! screen.contains (event.getPosition()))
        return;

    setValue ("resonance", juce::jlimit (0.0f, 1.0f, value ("resonance") + wheel.deltaY * 0.1f));
}
