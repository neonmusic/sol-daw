#include "MotionEditor.h"

namespace
{
    using Mode = TremoloProcessor::Mode;
    const juce::Colour faint { 0xff4b4f57 };
}

MotionEditor::MotionEditor (MotionEffect& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), effect (processorToShow), isPan (processorToShow.kind() == MotionEffect::Kind::autopan),
      rate (processorToShow.parameters, "rate", "RATE"),
      note (processorToShow.parameters, "note", "RATE"),
      depth (processorToShow.parameters, "depth", "DEPTH"),
      smooth (processorToShow.parameters, "smooth", "SMOOTH"),
      phase (processorToShow.parameters, "phase", isPan ? "PHASE" : "OFFSET"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      lowKeep (processorToShow.parameters, "lowKeep", isPan ? "BASS CENTER" : "LOW KEEP"),
      mix (processorToShow.parameters, "mix", "Mix "),
      sync (processorToShow.parameters, "sync", "Sync")
{
    for (auto* component : std::initializer_list<juce::Component*> { &depth, &smooth, &phase, &output, &mix, &sync })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &rate, &note, &lowKeep })
        addChildComponent (*component);

    if (isPan)
    {
        width = std::make_unique<FxLook::Knob> (effect.parameters, "width", "WIDTH");
        width->setTooltip ("Width: how wide a stereo sound stays while it travels (0 % = a single point moving)");
        addAndMakeVisible (*width);

        lfoButton.setButtonText ("LFO");
        lfoButton.setTooltip ("LFO: the sound moves in waves (choose the shape)");
        lfoButton.onClick = [this] { usePattern (false); };
        patternButton.setButtonText ("Pattern");
        patternButton.setTooltip ("Pattern: 16 steps in time, each one left, centre or right (click a step on the screen)");
        patternButton.onClick = [this] { usePattern (true); };
        patternsButton.setButtonText (juce::String::fromUTF8 ("Patterns \xe2\x96\xbe"));
        patternsButton.setTooltip ("Ready patterns: L/R alternate, two left one right, quarters, eighths...");
        patternsButton.onClick = [this] { showPatternMenu(); };

        for (auto* button : { &lfoButton, &patternButton, &patternsButton })
            buttons.push_back (button);

        phase.setTooltip ("Phase: where the movement starts in the bar (for example: start from the right)");
        depth.setTooltip ("Depth: how far the sound travels (100 % = all the way to the sides)");
        smooth.setTooltip ("Smooth: softer movements (with Pattern: the steps slide into each other)");
        lowKeep.setTooltip ("Bass center: below this frequency the bass stays in the middle, solid");
    }
    else
    {
        symmetry = std::make_unique<FxLook::Knob> (effect.parameters, "symmetry", "SYMMETRY");
        symmetry->setTooltip ("Symmetry: the balance between rise and fall (Chop: how long the sound stays on)");
        stereo = std::make_unique<FxLook::Knob> (effect.parameters, "stereo", "STEREO");
        stereo->setTooltip (juce::String::fromUTF8 ("Stereo: the right side pulses later (180\xc2\xb0 = the volume swings from one side to the other)"));
        addAndMakeVisible (*symmetry);
        addAndMakeVisible (*stereo);

        const std::array<const char*, TremoloProcessor::numModes> tips { "Vintage: a soft pulse, like a valve amplifier (it never goes fully silent)",
                                                                          "Optical: more organic, it rises fast and falls back slowly, like a photocell",
                                                                          "Hard: clean interruptions, almost rhythmic",
                                                                          "Chop: sharp cuts, for electronic music and sound design (Symmetry: how long it stays on)" };

        for (int i = 0; i < TremoloProcessor::numModes; ++i)
        {
            auto& button = modeButtons[(size_t) i];
            button.setButtonText (TremoloProcessor::modeName ((Mode) i));
            button.setTooltip (tips[(size_t) i]);
            button.onClick = [this, i] { setValue ("mode", (float) i); };
            buttons.push_back (&button);
        }

        phase.setTooltip ("Offset: where the pulse starts in the bar");
        depth.setTooltip ("Depth: how deep the pulse goes");
        smooth.setTooltip ("Smooth: softer pulses");
        lowKeep.setTooltip ("Low keep: below this frequency the bass doesn't pulse, it stays steady");
    }

    rate.setTooltip ("How fast it moves, in Hz");
    note.setTooltip ("How fast it moves, in time with the song (with Pattern: how long each step lasts)");
    sync.setTooltip ("Sync: in time with the song (notes, triplets, dotted) instead of Hz");
    mix.setTooltip ("How much effect (drag up or down)");
    output.setTooltip ("The volume after the effect (also: drag the arrow on the OUT meter)");
    monoButton.setButtonText ("Mono check");
    monoButton.setTooltip ("Mono check: listen in mono (left and right together). Not saved");
    monoButton.onClick = [this] { setMonoCheck (! effect.isMonoCheck()); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };
    buttons.push_back (&monoButton);
    buttons.push_back (&drawerButton);

    for (auto* button : buttons)
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    updateButtons();
    setDrawerOpen (effect.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

MotionEditor::~MotionEditor()
{
    stopTimer();

    for (auto* button : buttons)
        button->setLookAndFeel (nullptr);
}

void MotionEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    effect.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : (isPan ? "Advanced: Bass center" : "Advanced: Low keep"));
    lowKeep.setVisible (drawerOpen);
    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void MotionEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    screen = { 60, 10, 328, 144 };
    outMeter = { 762, 8, 50, 220 };

    if (isPan)
    {
        lfoButton.setBounds (60, 162, 52, 22);
        patternButton.setBounds (115, 162, 64, 22);
        patternsButton.setBounds (312, 162, 76, 22);
        width->setBounds (590, 16, 64, 84);
        phase.setBounds (668, 16, 64, 84);
        smooth.setBounds (414, 124, 64, 82);
        output.setBounds (494, 124, 64, 82);
    }
    else
    {
        const std::array<int, TremoloProcessor::numModes> xs { 60, 135, 210, 271 }, widths { 72, 72, 58, 58 };

        for (size_t i = 0; i < modeButtons.size(); ++i)
            modeButtons[i].setBounds (xs[i], 162, widths[i], 22);

        symmetry->setBounds (590, 16, 64, 84);
        smooth.setBounds (668, 16, 64, 84);
        stereo->setBounds (528, 124, 64, 82);
        phase.setBounds (598, 124, 64, 82);
        output.setBounds (668, 124, 64, 82);
    }

    sync.setBounds (60, 198, 56, 22);
    mix.setBounds (122, 198, 84, 22);
    monoButton.setBounds (212, 198, 86, 22);
    drawerButton.setBounds (304, 198, 84, 22);
    rate.setBounds (396, 6, 92, 106);
    note.setBounds (396, 6, 92, 106);
    depth.setBounds (490, 6, 92, 106);

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    lowKeep.setBounds (drawerArea.getX() + 50, 40, 92, 100);
}

juce::Rectangle<float> MotionEditor::plotArea() const
{
    const auto area = screen.toFloat();
    return isPan ? juce::Rectangle<float> (area.getX() + 10.0f, area.getY() + 46.0f, area.getWidth() - 20.0f, area.getHeight() - 72.0f)
                 : juce::Rectangle<float> (area.getX() + 10.0f, area.getY() + 24.0f, area.getWidth() - 20.0f, area.getHeight() - 52.0f);
}

juce::Rectangle<float> MotionEditor::shapeBox (int which) const
{
    return isPan ? juce::Rectangle<float> (190.0f + (float) which * 30.0f, 162.0f, 27.0f, 22.0f)
                 : juce::Rectangle<float> (400.0f + (float) which * 30.0f, 150.0f, 27.0f, 22.0f);
}

juce::Rectangle<float> MotionEditor::stepBox (int step) const
{
    const auto plot = plotArea();
    const auto stepWidth = plot.getWidth() / (float) AutopanProcessor::numSteps;
    return { plot.getX() + (float) step * stepWidth, plot.getY(), stepWidth, plot.getHeight() };
}

//==============================================================================
// Disegno

void MotionEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", effect.getInputLevel (0), effect.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = value ("output");
    FxLook::Meter::paint (g, outMeter, "OUT", effect.getOutputLevel (0), effect.getOutputLevel (1), outputDb, false,
                          dragging.kind == Kind::outputArrow || hovered.kind == Kind::outputArrow);

    paintScreen (g);
    paintShapes (g);

    if (isPan)
    {
        const auto notes = juce::Rectangle<int> (576, 140, 176, 70);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText ("Constant power: the sound stays as loud in the middle. The bass can stay centred (Advanced).",
                          notes, juce::Justification::topLeft, 4);
    }
    else
    {
        FxLook::smallText (g, "shape", { 404.0f, 174.0f, 60.0f, 12.0f }, juce::Justification::centredLeft, faint);
    }

    if (dragging.kind == Kind::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + effect.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("ADVANCED", juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);
        const auto notes = juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 150.0f, (float) drawerArea.getWidth() - 20.0f, 60.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (isPan ? "Below Bass center the bass doesn't move: it stays in the middle, solid. Off = everything moves."
                                : "Below Low keep the bass doesn't pulse: it stays steady under the rhythm. Off = everything pulses.",
                          notes.toNearestInt(), juce::Justification::topLeft, 4);
    }
}

void MotionEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screen.toFloat();
    const auto plot = plotArea();
    FxLook::paintWell (g, area);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

        g.setColour (juce::Colour (0xff17191f));

        for (int i = 0; i <= 16; ++i)
            g.drawVerticalLine ((int) (plot.getX() + plot.getWidth() * (float) i / 16.0f), plot.getY(), plot.getBottom());

        if (isPan)
            paintPan (g, plot);
        else
            paintVolume (g, plot);

        // La barra MONO
        const auto barY = area.getBottom() - 18.0f;
        const auto bar = juce::Rectangle<float> (area.getX() + 48.0f, barY, 150.0f, 8.0f);
        FxLook::smallText (g, "MONO", { area.getX() + 9.0f, barY - 2.0f, 36.0f, 12.0f }, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff15171c));
        g.fillRect (bar);
        g.setColour (FxLook::redEdge);
        g.fillRect (bar.withWidth (bar.getWidth() * 0.5f));
        const auto amount = juce::jlimit (-1.0f, 1.0f, shownCorrelation);

        if (amount >= 0.0f)
        {
            g.setColour (FxLook::violet);
            g.fillRect (juce::Rectangle<float> (bar.getCentreX(), bar.getY(), bar.getWidth() * 0.5f * amount, bar.getHeight()));
        }
        else
        {
            g.setColour (FxLook::red);
            g.fillRect (juce::Rectangle<float> (bar.getCentreX() + bar.getWidth() * 0.5f * amount, bar.getY(), -bar.getWidth() * 0.5f * amount, bar.getHeight()));
        }

        g.setColour (FxLook::edge);
        g.drawVerticalLine ((int) bar.getCentreX(), bar.getY() - 2.0f, bar.getBottom() + 2.0f);
        const auto shown = std::abs (amount) < 0.005f ? 0.0f : amount;
        const auto safe = amount > -0.1f;
        FxLook::smallText (g, (shown > 0.0f ? "+" : "") + juce::String (shown, 2), { bar.getRight() + 6.0f, barY - 2.0f, 36.0f, 12.0f },
                           juce::Justification::centredLeft, FxLook::text);
        FxLook::smallText (g, safe ? "MONO SAFE" : "PHASE!", { area.getRight() - 78.0f, barY - 2.0f, 70.0f, 12.0f },
                           juce::Justification::centredRight, safe ? FxLook::violetLight : FxLook::red);
    }

    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    const auto title = isPan ? juce::String ("SOL AUTOPAN") + dot + (value ("pattern") > 0.5f ? "PATTERN" : "LFO")
                             : juce::String ("SOL TREMOLO") + dot + TremoloProcessor::modeName ((Mode) juce::jlimit (0, 3, (int) value ("mode"))).toUpperCase();
    FxLook::smallText (g, title, { area.getX() + 9.0f, area.getY() + 4.0f, 220.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);
    const auto speed = value ("sync") > 0.5f ? MotionEffect::noteName ((int) value ("note")) : effect.parameters.getParameter ("rate")->getCurrentValueAsText();
    FxLook::smallText (g, effect.isMonoCheck() ? "MONO" : speed, { area.getRight() - 109.0f, area.getY() + 4.0f, 100.0f, 12.0f },
                       juce::Justification::centredRight, effect.isMonoCheck() ? FxLook::magenta : FxLook::dim);
}

// L'Autopan: in alto dove sta il suono adesso, sotto la traiettoria (L in alto, R in basso) e, con Pattern, i passi
void MotionEditor::paintPan (juce::Graphics& g, juce::Rectangle<float> plot)
{
    const auto area = screen.toFloat();
    const auto middle = plot.getCentreY();
    const auto yFor = [plot, middle] (float position) { return middle + juce::jlimit (-1.0f, 1.0f, position) * plot.getHeight() * 0.45f; };
    const auto now = effect.isMonoCheck() ? 0.0f : points.back()[0];

    // Il pallino tra L e R
    const auto track = juce::Rectangle<float> (area.getX() + 30.0f, area.getY() + 26.0f, area.getWidth() - 60.0f, 4.0f);
    g.setColour (juce::Colour (0xff15171c));
    g.fillRect (track);
    g.setColour (FxLook::edge);
    g.fillRect (juce::Rectangle<float> (track.getCentreX() - 0.5f, track.getY() - 4.0f, 1.0f, 12.0f));
    FxLook::smallText (g, "L", { track.getX() - 16.0f, track.getCentreY() - 6.0f, 12.0f, 12.0f }, juce::Justification::centred);
    FxLook::smallText (g, "R", { track.getRight() + 4.0f, track.getCentreY() - 6.0f, 12.0f, 12.0f }, juce::Justification::centred);
    const juce::Point<float> sound { track.getX() + (now + 1.0f) * 0.5f * track.getWidth(), track.getCentreY() };
    g.setColour (FxLook::magenta.withAlpha (0.25f));
    g.fillEllipse (juce::Rectangle<float> (22.0f, 22.0f).withCentre (sound));
    g.setColour (FxLook::magenta);
    g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (sound));
    g.setColour (juce::Colours::white);
    g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (sound));

    g.setColour (juce::Colour (0xff23262d));
    g.drawHorizontalLine ((int) middle, plot.getX(), plot.getRight());
    FxLook::smallText (g, "L", { plot.getX() + 2.0f, plot.getY(), 12.0f, 11.0f }, juce::Justification::centredLeft, faint);
    FxLook::smallText (g, "R", { plot.getX() + 2.0f, plot.getBottom() - 11.0f, 12.0f, 11.0f }, juce::Justification::centredLeft, faint);

    // Con Pattern i 16 passi fermi, quello di adesso acceso (la traiettoria che scorre non starebbe sopra i passi)
    if (value ("pattern") > 0.5f)
    {
        const auto current = static_cast<AutopanProcessor&> (effect).getCurrentStep();

        for (int i = 0; i < AutopanProcessor::numSteps; ++i)
        {
            const auto box = stepBox (i).reduced (2.0f, 0.0f);
            const auto position = value (("step" + juce::String (i + 1)).toRawUTF8());
            const auto top = std::min (middle, yFor (position)), bottom = std::max (middle, yFor (position));
            auto colour = i == current ? FxLook::magenta.withAlpha (0.55f) : FxLook::violetDark.withAlpha (0.4f);

            if (hovered == Target { Kind::step, i })
                colour = colour.brighter (0.3f);

            g.setColour (colour);
            g.fillRect (juce::Rectangle<float> (box.getX(), top, box.getWidth(), std::max (2.0f, bottom - top)));

            if (i == current)
            {
                g.setColour (FxLook::magenta);
                g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ box.getCentreX(), yFor (now) }));
            }
        }

        return;
    }

    juce::Path path;

    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto x = plot.getX() + plot.getWidth() * (float) i / (float) (points.size() - 1);
        const auto y = yFor (effect.isMonoCheck() ? 0.0f : points[i][0]);

        if (i == 0)
            path.startNewSubPath (x, y);
        else
            path.lineTo (x, y);
    }

    FxLook::strokeGlowing (g, path, FxLook::violetLight, 1.8f);
    g.setColour (FxLook::magenta);
    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ plot.getRight(), yFor (now) }));
}

// Il Tremolo: la curva del volume (0 dB in alto, il silenzio in basso), la sinistra riempita, la destra magenta
void MotionEditor::paintVolume (juce::Graphics& g, juce::Rectangle<float> plot)
{
    const auto yFor = [plot] (float gain) { return plot.getBottom() - juce::jlimit (0.0f, 1.0f, gain) * plot.getHeight(); };
    g.setColour (juce::Colour (0xff23262d));
    g.drawHorizontalLine ((int) plot.getY(), plot.getX(), plot.getRight());
    FxLook::smallText (g, "0 dB", { plot.getX() + 2.0f, plot.getY() + 1.0f, 30.0f, 11.0f }, juce::Justification::centredLeft, faint);
    FxLook::smallText (g, juce::String::fromUTF8 ("-\xe2\x88\x9e"), { plot.getX() + 2.0f, plot.getBottom() - 11.0f, 30.0f, 11.0f },
                       juce::Justification::centredLeft, faint);

    const auto pathFor = [&] (size_t side)
    {
        juce::Path path;

        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * (float) i / (float) (points.size() - 1);
            const auto y = yFor (points[i][effect.isMonoCheck() ? 0 : side]);

            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }

        return path;
    };

    if (! effect.isMonoCheck() && value ("stereo") > 0.5f)
    {
        g.setColour (FxLook::magenta.withAlpha (0.7f));
        g.strokePath (pathFor (1), juce::PathStrokeType (1.2f));
    }

    const auto line = pathFor (0);
    juce::Path fill (line);
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (FxLook::violet.withAlpha (0.4f), 0.0f, plot.getY(), FxLook::violetDark.withAlpha (0.03f), 0.0f, plot.getBottom(), false));
    g.fillPath (fill);
    FxLook::strokeGlowing (g, line, FxLook::violetLight, 1.8f);
    g.setColour (FxLook::magenta);
    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ plot.getRight(), yFor (points.back()[0]) }));
}

void MotionEditor::paintShapes (juce::Graphics& g)
{
    const auto current = (int) value ("shape");
    // Con Pattern (Autopan) o Chop (Tremolo) la forma non conta
    const auto off = isPan ? value ("pattern") > 0.5f : (int) value ("mode") == (int) Mode::chop;

    for (int i = 0; i < MotionEffect::numShapes; ++i)
    {
        const auto box = shapeBox (i);
        const auto selected = ! off && current == i;
        g.setColour (selected ? FxLook::red : FxLook::panel);
        g.fillPath (FxLook::chamfered (box, 3.0f));
        g.setColour (selected ? FxLook::red.brighter (0.3f) : (hovered == Target { Kind::shape, i } ? FxLook::red.withAlpha (0.7f) : FxLook::edge));
        g.strokePath (FxLook::chamfered (box, 3.0f), juce::PathStrokeType (1.0f));
        juce::Path icon;

        for (int n = 0; n <= 20; ++n)
        {
            const auto t = (double) n / 20.0;
            const auto v = MotionEffect::shapeValue (i, i == 3 ? 5.0 + t * 4.0 : t);
            const juce::Point<float> point { box.getX() + 4.0f + (float) t * (box.getWidth() - 8.0f), box.getCentreY() - v * 6.0f };

            if (n == 0)
                icon.startNewSubPath (point);
            else
                icon.lineTo (point);
        }

        g.setColour (selected ? juce::Colours::white : FxLook::text.withAlpha (off ? 0.4f : 1.0f));
        g.strokePath (icon, juce::PathStrokeType (1.3f));
    }
}

//==============================================================================

void MotionEditor::timerCallback()
{
    // Lo schermo mostra quattro giri (con Pattern i 16 passi), da 0.4 a 4 secondi
    const auto cycles = isPan && value ("pattern") > 0.5f ? 16.0 : 4.0;
    const auto count = juce::jlimit (48, MotionEffect::historySize - 32, juce::roundToInt (cycles * effect.getSecondsPerCycle() * MotionEffect::historyRate));
    points.resize ((size_t) count);

    for (int i = 0; i < count; ++i)
        points[(size_t) i] = { effect.getHistory (MotionEffect::historySize - count + i, 0), effect.getHistory (MotionEffect::historySize - count + i, 1) };

    shownCorrelation += (effect.getCorrelation() - shownCorrelation) * 0.25f;
    updateButtons();
    repaint();
}

void MotionEditor::updateButtons()
{
    const auto synced = value ("sync") > 0.5f;
    rate.setVisible (! synced);
    note.setVisible (synced);
    monoButton.setToggleState (effect.isMonoCheck(), juce::dontSendNotification);

    if (isPan)
    {
        const auto pattern = value ("pattern") > 0.5f;
        lfoButton.setToggleState (! pattern, juce::dontSendNotification);
        patternButton.setToggleState (pattern, juce::dontSendNotification);
    }
    else
    {
        const auto which = (int) value ("mode");

        for (int i = 0; i < TremoloProcessor::numModes; ++i)
            modeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);
    }
}

float MotionEditor::value (const char* id) const
{
    return effect.parameters.getRawParameterValue (id)->load();
}

void MotionEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = effect.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void MotionEditor::usePattern (bool shouldUsePattern)
{
    setValue ("pattern", shouldUsePattern ? 1.0f : 0.0f);

    // Un passo lungo una battuta è troppo lento: con Pattern si parte da 1/8
    if (shouldUsePattern && value ("sync") > 0.5f && (int) value ("note") < 7)
        setValue ("note", 10.0f);
}

void MotionEditor::showPatternMenu()
{
    juce::Component::SafePointer<MotionEditor> safe (this);
    juce::PopupMenu menu;

    for (const auto& [name, positions] : AutopanProcessor::patterns())
        menu.addItem (name, [safe, steps = positions]
        {
            if (safe)
            {
                static_cast<AutopanProcessor&> (safe->effect).setSteps (steps);
                safe->usePattern (true);
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patternsButton));
}

void MotionEditor::setMonoCheck (bool shouldListenInMono)
{
    effect.setMonoCheck (shouldListenInMono);
    updateButtons();
    repaint();
}

void MotionEditor::showMenu()
{
    juce::Component::SafePointer<MotionEditor> safe (this);
    const auto set = [safe] (const juce::String& id, float plainValue) { return [safe, id, plainValue] { if (safe) safe->setValue (id, plainValue); }; };
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : effect.startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : safe->effect.startingPoints())
                    if (each.name == name)
                        safe->effect.applyStartingPoint (each);
        });

    menu.addSeparator();
    juce::PopupMenu shapes;

    for (int i = 0; i < MotionEffect::numShapes; ++i)
        shapes.addItem (MotionEffect::shapeName (i), true, (int) value ("shape") == i, [safe, i]
        {
            if (safe)
            {
                safe->setValue ("shape", (float) i);

                if (safe->isPan)
                    safe->usePattern (false);
            }
        });

    if (isPan)
    {
        const auto pattern = value ("pattern") > 0.5f;
        menu.addItem ("LFO", true, ! pattern, [safe] { if (safe) safe->usePattern (false); });
        menu.addItem ("Pattern", true, pattern, [safe] { if (safe) safe->usePattern (true); });
        menu.addSubMenu ("Shape", shapes);
        juce::PopupMenu patterns;

        for (const auto& [name, positions] : AutopanProcessor::patterns())
            patterns.addItem (name, [safe, steps = positions]
            {
                if (safe)
                {
                    static_cast<AutopanProcessor&> (safe->effect).setSteps (steps);
                    safe->usePattern (true);
                }
            });

        menu.addSubMenu ("Ready patterns", patterns);
    }
    else
    {
        juce::PopupMenu modes;

        for (int i = 0; i < TremoloProcessor::numModes; ++i)
            modes.addItem (TremoloProcessor::modeName ((Mode) i), true, (int) value ("mode") == i, set ("mode", (float) i));

        menu.addSubMenu ("Character", modes);
        menu.addSubMenu ("Shape", shapes);
    }

    menu.addItem ("In time with the song (Sync)", true, value ("sync") > 0.5f, set ("sync", value ("sync") > 0.5f ? 0.0f : 1.0f));
    menu.addItem ("Mono check (listen in mono)", true, effect.isMonoCheck(), [safe] { if (safe) safe->setMonoCheck (! safe->effect.isMonoCheck()); });
    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : (isPan ? "Open Advanced (Bass center)" : "Open Advanced (Low keep)"),
                  [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Output back to 0 dB", set ("output", 0.0f));
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

MotionEditor::Target MotionEditor::targetAt (juce::Point<float> point) const
{
    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (point))
        return { Kind::outputArrow, 0 };

    for (int i = 0; i < MotionEffect::numShapes; ++i)
        if (shapeBox (i).contains (point))
            return { Kind::shape, i };

    if (isPan && value ("pattern") > 0.5f)
        for (int i = 0; i < AutopanProcessor::numSteps; ++i)
            if (stepBox (i).contains (point))
                return { Kind::step, i };

    return {};
}

void MotionEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    switch (now.kind)
    {
        case Kind::outputArrow: setTooltip ("Output: drag up or down (double-click: back to 0 dB)"); break;
        case Kind::shape:       setTooltip ("Shape: " + MotionEffect::shapeName (now.index)); break;
        case Kind::step:        setTooltip ("Step " + juce::String (now.index + 1) + ": click = left, centre, right (right-click: ready patterns)"); break;
        case Kind::none:        setTooltip (screen.contains (event.getPosition())
                                                ? (isPan ? "Where the sound is now (the dot) and where it has been. MONO: how it sounds summed in mono"
                                                         : "The volume over the last seconds: the pulses (left lilac, right magenta). MONO: how it sounds in mono")
                                                : juce::String());
                                break;
    }

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now.kind == Kind::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now.kind == Kind::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    repaint();
}

void MotionEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::none && hovered.kind != Kind::none)
    {
        hovered = {};
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void MotionEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = {};

    if (event.mods.isPopupMenu())
    {
        if (targetAt (event.position).kind == Kind::step)
            showPatternMenu();
        else
            showMenu();

        return;
    }

    const auto target = targetAt (event.position);

    switch (target.kind)
    {
        case Kind::outputArrow:
            dragging = target;
            effect.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Kind::shape:
            setValue ("shape", (float) target.index);

            if (isPan)
                usePattern (false);

            break;

        case Kind::step:
        {
            // Sinistra -> centro -> destra -> sinistra
            const auto id = "step" + juce::String (target.index + 1);
            const auto now = value (id.toRawUTF8());
            setValue (id, now < -0.5f ? 0.0f : (now < 0.5f ? 1.0f : -1.0f));
            break;
        }

        case Kind::none:
            break;
    }
}

void MotionEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging.kind != Kind::outputArrow)
        return;

    auto* parameter = effect.parameters.getParameter ("output");
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
    repaint();
}

void MotionEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::outputArrow)
        effect.parameters.getParameter ("output")->endChangeGesture();

    dragging = {};
    repaint();
}

void MotionEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position).kind == Kind::outputArrow)
        setValue ("output", 0.0f);
}
