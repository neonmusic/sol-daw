#include "GateEditor.h"

namespace
{
    using Mode = GateProcessor::Mode;
    using State = GateProcessor::State;
    const juce::Colour faint { 0xff4b4f57 };
    const juce::Colour keyLine { 0xff8a8798 };

    juce::String stateName (State state, Mode mode)
    {
        switch (state)
        {
            case State::open:    return mode == Mode::duck ? "DUCKING" : "OPEN";
            case State::holding: return "HOLD";
            case State::closing: return mode == Mode::duck ? "RETURNING" : "CLOSING";
            case State::closed:  break;
        }

        return mode == Mode::duck ? "WAITING" : "CLOSED";
    }
}

GateEditor::GateEditor (GateProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), gate (processorToShow),
      threshold (processorToShow.parameters, "threshold", "THRESHOLD"),
      range (processorToShow.parameters, "range", "RANGE"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      attack (processorToShow.parameters, "attack", "ATTACK"),
      hold (processorToShow.parameters, "hold", "HOLD"),
      release (processorToShow.parameters, "release", "RELEASE"),
      hysteresis (processorToShow.parameters, "hysteresis", "HYSTERESIS"),
      ratio (processorToShow.parameters, "ratio", "RATIO"),
      keyLow (processorToShow.parameters, "keyLow", "LOW CUT"),
      keyHigh (processorToShow.parameters, "keyHigh", "HIGH CUT"),
      mix (processorToShow.parameters, "mix", "Mix "),
      note (processorToShow.parameters, "note", "Step "),
      lookahead (processorToShow.parameters, "lookahead"),
      listen (processorToShow.parameters, "listen", "Listen"),
      rhythm (processorToShow.parameters, "rhythm", "Rhythm")
{
    for (auto* component : std::initializer_list<juce::Component*> { &threshold, &range, &output, &attack, &hold, &release, &mix, &listen, &rhythm })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &hysteresis, &ratio, &note, &keyLow, &keyHigh, &lookahead })
        addChildComponent (*component);

    threshold.setTooltip ("Threshold: the gate opens when the sound goes above it (also: drag the lilac line on the screen)");
    range.setTooltip ("Range: how much the gate turns down when it's closed (-80 dB = silence, -10 dB = just a little lower)");
    output.setTooltip ("The volume after the gate (also: drag the arrow on the OUT meter)");
    attack.setTooltip ("Attack: how fast the gate opens (short = the hit stays sharp)");
    hold.setTooltip ("Hold: how long the gate stays open after the sound goes down, before it starts closing");
    release.setTooltip ("Release: how long the gate takes to close (long = the tails fade out naturally)");
    hysteresis.setTooltip ("Hysteresis: the gate closes only this much below the threshold, so it doesn't stutter on the tails "
                           "(also: drag the magenta line)");
    ratio.setTooltip ("Ratio: how fast the sound goes down below the threshold (1:2 gentle, 1:10 almost a gate)");
    keyLow.setTooltip ("Low cut: the gate doesn't hear the frequencies below this (for example: the kick bleeding into the snare)");
    keyHigh.setTooltip ("High cut: the gate doesn't hear the frequencies above this (for example: the hi-hat bleeding into the snare)");
    mix.setTooltip ("Mix: how much gated sound (drag up or down; below 100 % some of the original stays)");
    note.setTooltip ("How long each Rhythm step lasts, in time with the song");
    lookahead.setTooltip ("Lookahead: the gate sees the sound a moment early, so it's already open when the hit arrives "
                          "(the sound comes out that much later)");
    listen.setTooltip ("Listen: hear what the gate is listening to (the key, after Low cut and High cut)");
    rhythm.setTooltip ("Rhythm: 16 steps in time with the song, the gate opens only on the lit steps "
                       "(threshold all the way down: a trance gate)");

    const std::array<const char*, GateProcessor::numModes> tips { "Gate: closes cleanly when the sound goes below the threshold",
                                                                  "Expand: turns the sound down gradually below the threshold (with its Ratio): less noise, nothing cut",
                                                                  "Duck: the opposite, it turns down when the key plays (for example: under the kick)" };

    for (int i = 0; i < GateProcessor::numModes; ++i)
    {
        auto& button = modeButtons[(size_t) i];
        button.setButtonText (GateProcessor::modeName ((Mode) i));
        button.setTooltip (tips[(size_t) i]);
        button.onClick = [this, i] { setValue ("mode", (float) i); };
        buttons.push_back (&button);
    }

    softButton.setButtonText ("Soft");
    softButton.setTooltip ("Soft: opens and closes along a gentle curve (voice, instruments)");
    softButton.onClick = [this] { setValue ("character", 0.0f); };
    hardButton.setButtonText ("Hard");
    hardButton.setTooltip ("Hard: clean and sharp (drums, aggressive cleaning)");
    hardButton.onClick = [this] { setValue ("character", 1.0f); };
    keyButton.setButtonText (juce::String::fromUTF8 ("Key \xe2\x96\xbe"));
    keyButton.setTooltip ("Key: what opens the gate, this track or another channel");
    keyButton.onClick = [this] { showSourceMenu(); };
    patternsButton.setButtonText (juce::String::fromUTF8 ("Patterns \xe2\x96\xbe"));
    patternsButton.setTooltip ("Ready Rhythm patterns");
    patternsButton.onClick = [this] { showPatternMenu(); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    for (auto* button : { &softButton, &hardButton, &keyButton, &patternsButton, &drawerButton })
        buttons.push_back (button);

    for (auto* button : buttons)
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    updateButtons();
    setDrawerOpen (gate.parameters.state.getProperty ("drawerOpen", false));
    startTimerHz (30);
}

GateEditor::~GateEditor()
{
    stopTimer();

    for (auto* button : buttons)
        button->setLookAndFeel (nullptr);
}

void GateEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    gate.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: the key filter (Low cut, High cut) and Lookahead");

    for (auto* component : std::initializer_list<juce::Component*> { &keyLow, &keyHigh, &lookahead })
        component->setVisible (drawerOpen);

    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void GateEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    screen = { 60, 10, 330, 150 };
    curveBox = { 398, 10, 90, 90 };
    reductionBox = { 398, 106, 90, 54 };
    outMeter = { 762, 8, 50, 220 };

    threshold.setBounds (494, 6, 92, 106);
    range.setBounds (588, 6, 92, 106);
    output.setBounds (688, 16, 64, 84);
    attack.setBounds (494, 124, 64, 82);
    hold.setBounds (560, 124, 64, 82);
    release.setBounds (626, 124, 64, 82);
    hysteresis.setBounds (692, 124, 64, 82);
    ratio.setBounds (692, 124, 64, 82);

    const std::array<int, GateProcessor::numModes> xs { 60, 110, 172 }, widths { 48, 60, 48 };

    for (size_t i = 0; i < modeButtons.size(); ++i)
        modeButtons[i].setBounds (xs[i], 166, widths[i], 22);

    softButton.setBounds (228, 166, 44, 22);
    hardButton.setBounds (274, 166, 44, 22);
    keyButton.setBounds (326, 166, 76, 22);
    listen.setBounds (406, 166, 82, 22);

    mix.setBounds (60, 198, 84, 22);
    rhythm.setBounds (150, 198, 64, 22);
    note.setBounds (218, 198, 84, 22);
    patternsButton.setBounds (306, 198, 82, 22);
    drawerButton.setBounds (404, 198, 84, 22);

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    keyLow.setBounds (drawerArea.getX() + 14, 96, 76, 84);
    keyHigh.setBounds (drawerArea.getX() + 100, 96, 76, 84);
    lookahead.setBounds (drawerArea.getX() + 46, 198, 100, 22);
}

juce::Rectangle<float> GateEditor::plotArea() const
{
    const auto area = screen.toFloat();
    const auto bottom = value ("rhythm") > 0.5f ? 34.0f : 16.0f;
    return { area.getX() + 30.0f, area.getY() + 20.0f, area.getWidth() - 38.0f, area.getHeight() - 20.0f - bottom };
}

juce::Rectangle<float> GateEditor::bandArea() const
{
    const auto plot = plotArea();
    return { plot.getX(), plot.getBottom() + 4.0f, plot.getWidth(), 6.0f };
}

juce::Rectangle<float> GateEditor::stepBox (int step) const
{
    const auto band = bandArea();
    const auto stepWidth = band.getWidth() / (float) GateProcessor::numSteps;
    return { band.getX() + (float) step * stepWidth, band.getBottom() + 4.0f, stepWidth, 13.0f };
}

float GateEditor::yFor (float db) const
{
    const auto plot = plotArea();
    return plot.getY() + (topDb - juce::jlimit (bottomDb, topDb, db)) / (topDb - bottomDb) * plot.getHeight();
}

float GateEditor::dbFor (float y) const
{
    const auto plot = plotArea();
    return topDb - (y - plot.getY()) / plot.getHeight() * (topDb - bottomDb);
}

bool GateEditor::hasCloseLine() const
{
    return (int) value ("mode") != (int) Mode::expand;
}

//==============================================================================
// Disegno

void GateEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", gate.getInputLevel (0), gate.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = value ("output");
    FxLook::Meter::paint (g, outMeter, "OUT", gate.getOutputLevel (0), gate.getOutputLevel (1), outputDb, false,
                          dragging.kind == Kind::outputArrow || hovered.kind == Kind::outputArrow);

    paintScreen (g);
    paintCurve (g);
    paintReduction (g);

    if (dragging.kind == Kind::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + gate.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
        paintDrawer (g);
}

void GateEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screen.toFloat();
    const auto plot = plotArea();
    const auto which = (Mode) juce::jlimit (0, GateProcessor::numModes - 1, (int) value ("mode"));
    FxLook::paintWell (g, area);

    {
        juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

        // La scala
        for (auto db : { -20.0f, -40.0f, -60.0f })
        {
            g.setColour (juce::Colour (0xff17191f));
            g.drawHorizontalLine ((int) yFor (db), plot.getX(), plot.getRight());
            FxLook::smallText (g, juce::String ((int) db), { area.getX() + 4.0f, yFor (db) - 6.0f, 24.0f, 12.0f }, juce::Justification::centredRight, faint);
        }

        // Quello che esce (pieno) e quello che il gate sente (la linea)
        juce::Path heard, out;
        const auto count = points.size();

        for (size_t i = 0; i < count; ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * (float) i / (float) (count - 1);

            if (i == 0)
            {
                heard.startNewSubPath (x, yFor (points[i].keyDb));
                out.startNewSubPath (x, plot.getBottom());
            }
            else
            {
                heard.lineTo (x, yFor (points[i].keyDb));
            }

            out.lineTo (x, yFor (points[i].outDb));
        }

        out.lineTo (plot.getRight(), plot.getBottom());
        out.closeSubPath();
        g.setGradientFill (juce::ColourGradient (FxLook::violet.withAlpha (0.45f), 0.0f, plot.getY(), FxLook::violetDark.withAlpha (0.06f), 0.0f, plot.getBottom(), false));
        g.fillPath (out);
        g.setColour (keyLine);
        g.strokePath (heard, juce::PathStrokeType (1.0f));

        // Le soglie: OPEN (lilla), CLOSE (magenta tratteggiata)
        const auto openY = yFor (value ("threshold"));
        const auto openHot = hovered.kind == Kind::openLine || dragging.kind == Kind::openLine;
        juce::Path openPath;
        openPath.startNewSubPath (plot.getX(), openY);
        openPath.lineTo (plot.getRight(), openY);
        FxLook::strokeGlowing (g, openPath, openHot ? juce::Colours::white : FxLook::violetLight, 1.2f);
        g.setColour (FxLook::violetLight);
        g.fillRect (juce::Rectangle<float> (plot.getRight() - 12.0f, openY - 5.0f, 12.0f, 10.0f));
        FxLook::smallText (g, "OPEN " + juce::String (value ("threshold"), 1), { plot.getRight() - 96.0f, openY - 15.0f, 80.0f, 11.0f },
                           juce::Justification::centredRight, FxLook::violetLight);

        if (hasCloseLine() && value ("hysteresis") > 0.05f)
        {
            const auto closeDb = value ("threshold") - value ("hysteresis");
            const auto closeY = yFor (closeDb);
            const auto closeHot = hovered.kind == Kind::closeLine || dragging.kind == Kind::closeLine;
            const float dashes[] { 4.0f, 3.0f };
            g.setColour (closeHot ? FxLook::magenta.brighter (0.4f) : FxLook::magenta);
            g.drawDashedLine (juce::Line<float> (plot.getX(), closeY, plot.getRight(), closeY), dashes, 2, 1.0f);
            g.fillRect (juce::Rectangle<float> (plot.getRight() - 12.0f, closeY - 4.0f, 12.0f, 8.0f));
            FxLook::smallText (g, "CLOSE " + juce::String (closeDb, 1), { plot.getRight() - 96.0f, closeY + 4.0f, 80.0f, 11.0f },
                               juce::Justification::centredRight, FxLook::magenta);
        }

        // La barra di cosa fa il gate
        const auto band = bandArea();

        for (size_t i = 0; i < count; ++i)
        {
            const auto x = band.getX() + band.getWidth() * (float) i / (float) count;
            const auto state = points[i].state;
            g.setColour (state == State::open ? FxLook::violetLight
                       : state == State::holding ? FxLook::violet.withAlpha (0.6f)
                       : state == State::closing ? FxLook::violetDark.withAlpha (0.55f) : juce::Colour (0xff15171c));
            g.fillRect (juce::Rectangle<float> (x, band.getY(), band.getWidth() / (float) count + 0.6f, band.getHeight()));
        }

        // Rhythm: i 16 passi, quello di adesso più chiaro
        if (value ("rhythm") > 0.5f)
        {
            const auto current = gate.getCurrentStep();

            for (int i = 0; i < GateProcessor::numSteps; ++i)
            {
                const auto box = stepBox (i).reduced (1.5f, 0.0f);
                const auto on = value (("step" + juce::String (i + 1)).toRawUTF8()) > 0.5f;
                auto colour = on ? (i == current ? FxLook::magenta : FxLook::violet.withAlpha (0.75f)) : juce::Colour (i == current ? 0xff2c2f38 : 0xff1a1c22);

                if (hovered == Target { Kind::step, i })
                    colour = colour.brighter (0.3f);

                g.setColour (colour);
                g.fillRect (box);

                if (i % 4 == 0)
                {
                    g.setColour (FxLook::edge);
                    g.drawVerticalLine ((int) box.getX() - 1, box.getY(), box.getBottom());
                }
            }
        }
    }

    // In alto: il nome, il modo, il carattere, chi apre il gate; a destra cosa fa adesso
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    auto title = "SOL GATE" + dot + GateProcessor::modeName (which).toUpperCase() + dot + (value ("character") > 0.5f ? "HARD" : "SOFT");

    if (gate.getKeySource().first != Sidechain::Kind::none)
        title += dot + "KEY: " + sourceName().toUpperCase();

    FxLook::smallText (g, title, { area.getX() + 9.0f, area.getY() + 4.0f, 240.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);

    const auto state = gate.getState();
    const auto listening = value ("listen") > 0.5f;
    const auto lit = which == Mode::duck ? state == State::open : (state == State::open || state == State::holding);
    const auto led = juce::Rectangle<float> (area.getRight() - 84.0f, area.getY() + 6.0f, 8.0f, 8.0f);
    g.setColour (lit ? FxLook::violetLight : juce::Colour (0xff2a2c33));
    g.fillEllipse (led);

    if (lit)
    {
        g.setColour (FxLook::violet.withAlpha (0.3f));
        g.fillEllipse (led.expanded (3.0f));
    }

    FxLook::smallText (g, listening ? juce::String ("LISTEN") : stateName (state, which), { led.getRight() + 5.0f, area.getY() + 4.0f, 70.0f, 12.0f },
                       juce::Justification::centredLeft, listening ? FxLook::magenta : (lit ? FxLook::text : FxLook::dim));

    if (const auto latency = gate.getLatencySamples(); latency > 0)
        FxLook::smallText (g, "LATENCY " + juce::String (GateProcessor::lookaheadMs ((int) value ("lookahead")), 1) + " ms",
                           { area.getRight() - 180.0f, area.getY() + 4.0f, 90.0f, 12.0f }, juce::Justification::centredRight, FxLook::dim);
}

// La curva: quello che entra (in basso) e quello che esce (a sinistra); aprendo segue il lilla, chiudendo il magenta
void GateEditor::paintCurve (juce::Graphics& g)
{
    const auto area = curveBox.toFloat();
    FxLook::paintWell (g, area);
    const auto inner = area.reduced (6.0f);
    const auto which = (Mode) juce::jlimit (0, GateProcessor::numModes - 1, (int) value ("mode"));
    const auto soft = value ("character") < 0.5f;
    const auto x = [inner] (float db) { return inner.getX() + (juce::jlimit (bottomDb, topDb, db) - bottomDb) / (topDb - bottomDb) * inner.getWidth(); };
    const auto y = [inner] (float db) { return inner.getBottom() - (juce::jlimit (bottomDb, topDb, db) - bottomDb) / (topDb - bottomDb) * inner.getHeight(); };

    g.setColour (juce::Colour (0xff17191f));
    g.drawLine (inner.getX(), inner.getBottom(), inner.getRight(), inner.getY(), 1.0f);

    const auto pathFor = [&] (bool opening)
    {
        juce::Path path;

        for (int n = 0; n <= 160; ++n)
        {
            const auto in = bottomDb + (topDb - bottomDb) * (float) n / 160.0f;
            const auto out = GateProcessor::curveDb (which, soft, in, value ("threshold"), value ("hysteresis"), value ("range"), value ("ratio"), opening);

            if (n == 0)
                path.startNewSubPath (x (in), y (out));
            else
                path.lineTo (x (in), y (out));
        }

        return path;
    };

    if (which != Mode::expand && value ("hysteresis") > 0.05f)
    {
        g.setColour (FxLook::magenta.withAlpha (0.8f));
        g.strokePath (pathFor (false), juce::PathStrokeType (1.1f));
    }

    FxLook::strokeGlowing (g, pathFor (true), FxLook::violetLight, 1.4f);

    // Il suono di adesso
    const auto keyDb = gate.getKeyDb();

    if (keyDb > bottomDb)
    {
        const juce::Point<float> now { x (keyDb), y (keyDb + gate.getReductionDb()) };
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (now));
    }
}

void GateEditor::paintReduction (juce::Graphics& g)
{
    const auto area = reductionBox.toFloat();
    const auto reduction = gate.getReductionDb();
    FxLook::smallText (g, "REDUCTION", { area.getX(), area.getY(), area.getWidth(), 12.0f }, juce::Justification::centred);
    const auto bar = juce::Rectangle<float> (area.getX(), area.getY() + 16.0f, area.getWidth(), 8.0f);
    g.setColour (juce::Colour (0xff15171c));
    g.fillRect (bar);
    const auto amount = juce::jlimit (0.0f, 1.0f, -reduction / 60.0f);
    g.setColour (FxLook::magenta);
    g.fillRect (bar.withLeft (bar.getRight() - bar.getWidth() * amount));
    g.setColour (FxLook::edge);
    g.drawRect (bar, 1.0f);
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (15.0f));
    g.drawText (reduction > -0.05f ? juce::String ("0.0 dB") : juce::String (reduction, 1) + " dB",
                juce::Rectangle<float> (area.getX(), area.getY() + 28.0f, area.getWidth(), 20.0f), juce::Justification::centred, false);
}

void GateEditor::paintDrawer (juce::Graphics& g)
{
    FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
    const auto left = (float) drawerArea.getX() + 10.0f;
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("KEY FILTER", juce::Rectangle<float> (left, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);

    // La curva del filtro del key: le frequenze che il gate sente
    const auto well = juce::Rectangle<float> (left, 34.0f, (float) drawerArea.getWidth() - 20.0f, 56.0f);
    FxLook::paintWell (g, well);
    const auto low = (double) value ("keyLow"), high = (double) value ("keyHigh");
    const auto rate = 48000.0;
    const auto lowPass = EqFilters::lowPass (rate, std::min (high, 0.45 * rate), 0.7071);
    const auto highPass = EqFilters::highPass (rate, low, 0.7071);
    juce::Path curve;

    for (int n = 0; n <= 120; ++n)
    {
        const auto hz = 20.0 * std::pow (1000.0, n / 120.0);
        auto gainValue = 1.0;

        if (low > 21.0)
            gainValue *= std::pow (highPass.magnitude (hz, rate), 2.0);

        if (high < 19500.0)
            gainValue *= std::pow (lowPass.magnitude (hz, rate), 2.0);

        const auto db = juce::jlimit (-36.0f, 3.0f, (float) juce::Decibels::gainToDecibels (gainValue, -60.0));
        const auto px = well.getX() + 4.0f + (well.getWidth() - 8.0f) * (float) n / 120.0f;
        const auto py = well.getY() + 8.0f + (3.0f - db) / 39.0f * (well.getHeight() - 14.0f);

        if (n == 0)
            curve.startNewSubPath (px, py);
        else
            curve.lineTo (px, py);
    }

    juce::Path fill (curve);
    fill.lineTo (well.getRight() - 4.0f, well.getBottom());
    fill.lineTo (well.getX() + 4.0f, well.getBottom());
    fill.closeSubPath();
    g.setColour (FxLook::violet.withAlpha (0.22f));
    g.fillPath (fill);
    FxLook::strokeGlowing (g, curve, FxLook::violetLight, 1.3f);

    FxLook::smallText (g, "LOOKAHEAD", { left, 184.0f, (float) drawerArea.getWidth() - 20.0f, 12.0f }, juce::Justification::centred);
}

//==============================================================================

void GateEditor::timerCallback()
{
    const auto count = (int) points.size();

    for (int i = 0; i < count; ++i)
        points[(size_t) i] = gate.getHistory (GateProcessor::historySize - count + i);

    updateButtons();
    repaint();
}

void GateEditor::updateButtons()
{
    const auto which = (int) value ("mode");
    const auto usingRhythm = value ("rhythm") > 0.5f;

    for (int i = 0; i < GateProcessor::numModes; ++i)
        modeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);

    softButton.setToggleState (value ("character") < 0.5f, juce::dontSendNotification);
    hardButton.setToggleState (value ("character") > 0.5f, juce::dontSendNotification);
    keyButton.setToggleState (gate.getKeySource().first != Sidechain::Kind::none, juce::dontSendNotification);
    hysteresis.setVisible (which != (int) Mode::expand);
    ratio.setVisible (which == (int) Mode::expand);
    note.setVisible (usingRhythm);
    patternsButton.setVisible (usingRhythm);
}

float GateEditor::value (const char* id) const
{
    return gate.parameters.getRawParameterValue (id)->load();
}

void GateEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = gate.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

juce::String GateEditor::sourceName() const
{
    const auto [kind, index] = gate.getKeySource();

    if (kind == Sidechain::Kind::none)
        return "This track";

    if (Sidechain::listChoices != nullptr)
        for (const auto& choice : Sidechain::listChoices (&gate))
            if (choice.kind == kind && choice.index == index)
                return choice.name;

    return "(gone)";
}

void GateEditor::addSourceItems (juce::PopupMenu& menu)
{
    juce::Component::SafePointer<GateEditor> safe (this);
    const auto choices = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&gate) : std::vector<Sidechain::Choice>();
    const auto [kind, index] = gate.getKeySource();
    menu.addItem ("This track", true, kind == Sidechain::Kind::none, [safe] { if (safe) safe->gate.setKeySource (Sidechain::Kind::none, -1); });

    if (! choices.empty())
        menu.addSeparator();

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, choice.kind == kind && choice.index == index, [safe, choice]
        {
            if (safe)
                safe->gate.setKeySource (choice.kind, choice.index);
        });
}

void GateEditor::showSourceMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("What opens the gate");
    addSourceItems (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keyButton));
}

void GateEditor::showPatternMenu()
{
    juce::Component::SafePointer<GateEditor> safe (this);
    juce::PopupMenu menu;

    for (const auto& [name, lit] : GateProcessor::rhythmPatterns())
        menu.addItem (name, [safe, steps = lit]
        {
            if (safe)
            {
                safe->gate.setSteps (steps);
                safe->setValue ("rhythm", 1.0f);
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patternsButton));
}

void GateEditor::showMenu()
{
    juce::Component::SafePointer<GateEditor> safe (this);
    const auto set = [safe] (const juce::String& id, float plainValue) { return [safe, id, plainValue] { if (safe) safe->setValue (id, plainValue); }; };
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : GateProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : GateProcessor::startingPoints())
                    if (each.name == name)
                        safe->gate.applyStartingPoint (each);
        });

    menu.addSeparator();
    juce::PopupMenu modes, characters, keys, patterns, notes, lookaheads;

    for (int i = 0; i < GateProcessor::numModes; ++i)
        modes.addItem (GateProcessor::modeName ((Mode) i), true, (int) value ("mode") == i, set ("mode", (float) i));

    characters.addItem ("Soft", true, value ("character") < 0.5f, set ("character", 0.0f));
    characters.addItem ("Hard", true, value ("character") > 0.5f, set ("character", 1.0f));
    addSourceItems (keys);

    for (const auto& [name, lit] : GateProcessor::rhythmPatterns())
        patterns.addItem (name, [safe, steps = lit]
        {
            if (safe)
            {
                safe->gate.setSteps (steps);
                safe->setValue ("rhythm", 1.0f);
            }
        });

    for (int i = 0; i < GateProcessor::numNotes; ++i)
        notes.addItem (GateProcessor::noteName (i), true, (int) value ("note") == i, set ("note", (float) i));

    for (int i = 0; i < GateProcessor::numLookaheads; ++i)
        lookaheads.addItem (i == 0 ? juce::String ("Off") : juce::String (GateProcessor::lookaheadMs (i), 1) + " ms", true, (int) value ("lookahead") == i,
                            set ("lookahead", (float) i));

    menu.addSubMenu ("Mode", modes);
    menu.addSubMenu ("Character", characters);
    menu.addSubMenu ("Key (what opens the gate)", keys);
    menu.addItem ("Listen to the key", true, value ("listen") > 0.5f, set ("listen", value ("listen") > 0.5f ? 0.0f : 1.0f));
    menu.addSubMenu ("Lookahead", lookaheads);
    menu.addSeparator();
    menu.addItem ("Rhythm (16 steps in time)", true, value ("rhythm") > 0.5f, set ("rhythm", value ("rhythm") > 0.5f ? 0.0f : 1.0f));
    menu.addSubMenu ("Ready patterns", patterns);
    menu.addSubMenu ("Step length", notes);
    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (key filter, Lookahead)", [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Output back to 0 dB", set ("output", 0.0f));
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

GateEditor::Target GateEditor::targetAt (juce::Point<float> point) const
{
    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (point))
        return { Kind::outputArrow, 0 };

    if (value ("rhythm") > 0.5f)
        for (int i = 0; i < GateProcessor::numSteps; ++i)
            if (stepBox (i).contains (point))
                return { Kind::step, i };

    const auto plot = plotArea().expanded (0.0f, 6.0f);

    if (plot.contains (point))
    {
        const auto openDistance = std::abs (point.y - yFor (value ("threshold")));
        const auto closeDistance = hasCloseLine() && value ("hysteresis") > 0.05f
                                       ? std::abs (point.y - yFor (value ("threshold") - value ("hysteresis"))) : 1000.0f;

        if (std::min (openDistance, closeDistance) <= 6.0f)
            return { openDistance <= closeDistance ? Kind::openLine : Kind::closeLine, 0 };
    }

    return {};
}

void GateEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    switch (now.kind)
    {
        case Kind::outputArrow: setTooltip ("Output: drag up or down (double-click: back to 0 dB)"); break;
        case Kind::openLine:    setTooltip ("OPEN: the gate opens above this line (drag up or down)"); break;
        case Kind::closeLine:   setTooltip ("CLOSE: the gate closes only below this line (drag: Hysteresis)"); break;
        case Kind::step:        setTooltip ("Step " + juce::String (now.index + 1) + ": click to switch it on or off (right-click: ready patterns)"); break;
        case Kind::none:        setTooltip (screen.contains (event.getPosition())
                                                ? "What the gate hears (grey line) and what comes out (violet), with the two thresholds. "
                                                  "The bar below: open, hold, closing, closed"
                                                : curveBox.contains (event.getPosition()) ? "The curve: sound in (bottom) and out (left), with the step of the gate"
                                                                                          : juce::String());
                                break;
    }

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now.kind == Kind::outputArrow || now.kind == Kind::openLine || now.kind == Kind::closeLine ? juce::MouseCursor::UpDownResizeCursor
                  : now.kind == Kind::step ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void GateEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::none && hovered.kind != Kind::none)
    {
        hovered = {};
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void GateEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = {};
    const auto target = targetAt (event.position);

    if (event.mods.isPopupMenu())
    {
        if (target.kind == Kind::step)
            showPatternMenu();
        else
            showMenu();

        return;
    }

    switch (target.kind)
    {
        case Kind::outputArrow: dragging = target; gate.parameters.getParameter ("output")->beginChangeGesture(); break;
        case Kind::openLine:    dragging = target; gate.parameters.getParameter ("threshold")->beginChangeGesture(); break;
        case Kind::closeLine:   dragging = target; gate.parameters.getParameter ("hysteresis")->beginChangeGesture(); break;

        case Kind::step:
        {
            const auto id = "step" + juce::String (target.index + 1);
            setValue (id, value (id.toRawUTF8()) > 0.5f ? 0.0f : 1.0f);
            break;
        }

        case Kind::none:
            break;
    }
}

void GateEditor::mouseDrag (const juce::MouseEvent& event)
{
    const auto setPlain = [this] (const char* id, float plainValue)
    {
        auto* parameter = gate.parameters.getParameter (id);
        const auto& limits = parameter->getNormalisableRange();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (juce::jlimit (limits.start, limits.end, plainValue)));
    };

    switch (dragging.kind)
    {
        case Kind::outputArrow:
            setPlain ("output", std::round (FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y) * 2.0f) / 2.0f);
            break;

        case Kind::openLine:
            setPlain ("threshold", std::round (dbFor (event.position.y) * 2.0f) / 2.0f);
            break;

        case Kind::closeLine:
            setPlain ("hysteresis", std::round ((value ("threshold") - dbFor (event.position.y)) * 2.0f) / 2.0f);
            break;

        case Kind::step:
        case Kind::none:
            return;
    }

    repaint();
}

void GateEditor::mouseUp (const juce::MouseEvent&)
{
    switch (dragging.kind)
    {
        case Kind::outputArrow: gate.parameters.getParameter ("output")->endChangeGesture(); break;
        case Kind::openLine:    gate.parameters.getParameter ("threshold")->endChangeGesture(); break;
        case Kind::closeLine:   gate.parameters.getParameter ("hysteresis")->endChangeGesture(); break;
        case Kind::step:
        case Kind::none:        break;
    }

    dragging = {};
    repaint();
}

void GateEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position).kind == Kind::outputArrow)
        setValue ("output", 0.0f);
}
