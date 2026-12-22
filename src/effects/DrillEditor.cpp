#include "DrillEditor.h"

namespace
{
    using Action = DrillProcessor::Action;

    const juce::Colour orange { 0xfff0a030 }, pink { 0xffe0608e };
}

juce::Colour DrillEditor::colourOf (Action action)
{
    switch (action)
    {
        case Action::repeat:  return FxLook::red;
        case Action::reverse: return FxLook::violet;
        case Action::tape:    return orange;
        case Action::scatter: return pink;
    }

    return FxLook::red;
}

//==============================================================================

DrillEditor::ActionButton::ActionButton (const juce::String& buttonText, juce::Colour buttonAccent, bool holdToUse)
    : text (buttonText), accent (buttonAccent), hold (holdToUse)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void DrillEditor::ActionButton::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.5f);
    const auto on = down || lit;

    if (on)
    {
        g.setColour (accent.withAlpha (0.3f));
        g.fillPath (FxLook::chamfered (area.expanded (1.5f), 5.0f));
    }

    g.setColour (on ? accent.withMultipliedBrightness (0.85f) : accent.withAlpha (0.18f));
    g.fillPath (FxLook::chamfered (area, 4.0f));
    g.setColour (accent.brighter (0.3f));
    g.strokePath (FxLook::chamfered (area, 4.0f), juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold).withKerningFactor (0.15f));
    g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
}

void DrillEditor::ActionButton::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        return;

    down = true;
    repaint();

    if (onPress != nullptr)
        onPress();
}

void DrillEditor::ActionButton::mouseUp (const juce::MouseEvent&)
{
    if (! down)
        return;

    down = false;
    repaint();

    if (hold && onRelease != nullptr)
        onRelease();
}

//==============================================================================

DrillEditor::DrillEditor (DrillProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), drill (processorToShow),
      chance (processorToShow.parameters, "chance", "CHANCE"),
      grid (processorToShow.parameters, "grid", "GRID"),
      length (processorToShow.parameters, "length", "LENGTH"),
      variety (processorToShow.parameters, "variety", "VARIETY"),
      mix (processorToShow.parameters, "mix", "MIX"),
      repeat (processorToShow.parameters, "repeat", "REPEAT"),
      ramp (processorToShow.parameters, "ramp", "RAMP"),
      pitch (processorToShow.parameters, "pitch", "PITCH"),
      decay (processorToShow.parameters, "decay", "DECAY"),
      reverse (processorToShow.parameters, "reverse", "REVERSE", FxLook::violet),
      tape (processorToShow.parameters, "tape", "TAPE", orange),
      scatter (processorToShow.parameters, "scatter", "SCATTER", pink),
      generateButton ("GENERATE", FxLook::violetDark, false),
      printButton (juce::String::fromUTF8 ("PRINT \xe2\x96\xbe"), FxLook::violetDark, false),
      drillNowButton ("DRILL NOW", FxLook::red, true)
{
    for (auto* knob : { &chance, &grid, &length, &variety, &mix, &repeat, &ramp, &pitch, &decay, &reverse, &tape, &scatter })
        addAndMakeVisible (knob);

    chance.setTooltip ("Chance: how much of the bar gets drilled (35 % = about a third)");
    grid.setTooltip ("Grid: how often Drill decides (every 1/4, 1/8, 1/16 or 1/32)");
    length.setTooltip ("Length: how long a drill lasts");
    variety.setTooltip ("Variety: how much each drill differs from the others (length, piece, ramp, pitch)");
    mix.setTooltip ("Mix: how much of the drill you hear over the original");
    repeat.setTooltip ("Repeat: how short the repeated piece is");
    ramp.setTooltip ("Ramp: the repeats get faster (right) or slower (left) during the roll");
    pitch.setTooltip ("Pitch: each repeat goes up or down by this many semitones");
    decay.setTooltip ("Decay: each repeat is a little quieter");
    reverse.setTooltip ("Reverse: how often a drill plays backwards what has just passed");
    tape.setTooltip ("Tape: how often the tape brakes to a stop");
    scatter.setTooltip ("Scatter: how often the step is replaced by pieces from earlier in the bar, shuffled");

    generateButton.setTooltip ("GENERATE: a new pattern (the knobs stay as they are)");
    generateButton.onPress = [this] { drill.generate(); repaint(); };
    drillNowButton.setTooltip ("DRILL NOW: hold it down and every step gets drilled");
    drillNowButton.onPress = [this] { setValue ("drillNow", 1.0f); };
    drillNowButton.onRelease = [this] { setValue ("drillNow", 0.0f); };
    printButton.setTooltip ("PRINT: the track with the Drill becomes audio, on a new track below; this track keeps playing, for more variations");
    printButton.onPress = [this] { showPrintMenu(); };
    addAndMakeVisible (generateButton);
    addAndMakeVisible (printButton);
    addAndMakeVisible (drillNowButton);

    sameButton.setButtonText ("Same every bar");
    sameButton.setTooltip ("Same every bar: the pattern repeats identical in every bar");
    sameButton.onClick = [this] { setValue ("evolve", 0.0f); };
    evolvesButton.setButtonText ("Evolves");
    evolvesButton.setTooltip ("Evolves: every bar gets a different pattern");
    evolvesButton.onClick = [this] { setValue ("evolve", 1.0f); };

    for (auto* button : { &sameButton, &evolvesButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    }

    setSize (editorWidth, editorHeight);
    updateButtons();
    startTimerHz (30);
}

DrillEditor::~DrillEditor()
{
    stopTimer();

    for (auto* button : { &sameButton, &evolvesButton })
        button->setLookAndFeel (nullptr);
}

//==============================================================================
// Disposizione

void DrillEditor::resized()
{
    presetArea = { 78, 8, 196, 18 };
    screenArea = { 12, 34, 330, 192 };

    generateButton.setBounds (282, 6, 92, 22);
    sameButton.setBounds (384, 7, 112, 20);
    evolvesButton.setBounds (500, 7, 76, 20);
    printButton.setBounds (596, 5, 94, 24);
    drillNowButton.setBounds (700, 5, 108, 24);

    auto x = 356;

    for (auto* knob : { &chance, &grid, &length, &variety, &mix })
    {
        knob->setBounds (x, 44, 60, 80);
        x += 66;
    }

    x = 356;

    for (auto* knob : { &repeat, &ramp, &pitch, &decay, &reverse, &tape, &scatter })
    {
        knob->setBounds (x, 146, 60, 80);
        x += 64;
    }
}

void DrillEditor::updateButtons()
{
    const auto evolving = value ("evolve") >= 0.5f;
    sameButton.setToggleState (! evolving, juce::dontSendNotification);
    evolvesButton.setToggleState (evolving, juce::dontSendNotification);

    const auto drilling = value ("drillNow") >= 0.5f;

    if (drillNowButton.lit != drilling)
    {
        drillNowButton.lit = drilling;
        drillNowButton.repaint();
    }
}

//==============================================================================
// Disegno

void DrillEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("DRILL", juce::Rectangle<int> (16, 7, 60, 20), juce::Justification::centredLeft, false);

    const auto name = drill.parameters.state.getProperty ("startingPoint").toString();
    FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x80\xb9  ") + (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase())
                              + juce::String::fromUTF8 ("  \xe2\x80\xba"),
                       presetArea.toFloat(), juce::Justification::centred, FxLook::magenta);

    FxLook::paintWell (g, screenArea.toFloat());
    paintLane (g, screenArea.toFloat().reduced (6.0f, 4.0f));

    FxLook::smallText (g, "WHEN", { 358.0f, 32.0f, 100.0f, 12.0f }, juce::Justification::centredLeft, FxLook::red);
    FxLook::smallText (g, "WHAT", { 358.0f, 132.0f, 100.0f, 12.0f }, juce::Justification::centredLeft, FxLook::red);
    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (130, 356.0f, (float) editorWidth - 12.0f);
}

void DrillEditor::paintLane (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto barBeats = drill.getShownBarBeats();
    const auto beat = drill.getShownBeat();
    const auto settings = drill.currentSettings (barBeats);
    const auto bar = (juce::int64) std::floor (beat / barBeats);
    const auto firstBar = bar - (((bar % 2) + 2) % 2);

    auto header = area.removeFromTop (14.0f);
    auto footer = area.removeFromBottom (12.0f);
    const auto lane = area.reduced (0.0f, 2.0f);
    const auto barWidth = lane.getWidth() / 2.0f;
    auto drills = 0;

    for (int b = 0; b < 2; ++b)
    {
        const auto plan = DrillProcessor::plan (settings, firstBar + b);
        const auto left = lane.getX() + (float) b * barWidth;
        const auto stepWidth = barWidth / (float) plan.steps;
        const auto stepsPerBeat = std::max (1, juce::roundToInt (1.0 / plan.stepBeats));
        drills += plan.numEvents;

        FxLook::smallText (g, "BAR " + juce::String (firstBar + b + 1), { left + 3.0f, header.getY(), 60.0f, 12.0f });

        // I passi: più chiari sui battiti, ancora di più all'inizio della battuta
        for (int s = 0; s <= plan.steps; ++s)
        {
            const auto x = left + (float) s * stepWidth;
            g.setColour (s % plan.steps == 0 ? FxLook::edge.brighter (0.4f) : (s % stepsPerBeat == 0 ? FxLook::edge : FxLook::edge.withAlpha (0.35f)));
            g.fillRect (x, lane.getY(), 1.0f, lane.getHeight());
        }

        for (int s = 0; s < plan.steps; ++s)
        {
            const auto onBeat = s % stepsPerBeat == 0;
            g.setColour (onBeat ? FxLook::dim.withAlpha (0.7f) : FxLook::edge);
            g.fillRect (left + (float) s * stepWidth + 1.5f, lane.getBottom() - (onBeat ? 7.0f : 4.0f), std::max (1.0f, stepWidth - 3.0f), onBeat ? 7.0f : 4.0f);
        }

        for (int e = 0; e < plan.numEvents; ++e)
        {
            const auto& event = plan.events[(size_t) e];
            const auto box = juce::Rectangle<float> (left + (float) event.startStep * stepWidth, lane.getY() + 4.0f,
                                                     (float) event.steps * stepWidth, lane.getHeight() - 16.0f);
            const auto startBeat = (double) (firstBar + b) * barBeats + (double) event.startStep * plan.stepBeats;
            const auto playing = drill.getActiveAction() == (int) event.action && beat >= startBeat
                                 && beat < startBeat + (double) event.steps * plan.stepBeats;
            paintEvent (g, event, box, plan.stepBeats, playing);
        }
    }

    // La linea che corre, con la scia viola
    const auto position = (float) juce::jlimit (0.0, 1.0, (beat - (double) firstBar * barBeats) / (2.0 * barBeats));
    const auto x = lane.getX() + position * lane.getWidth();

    for (size_t i = 0; i < trail.size(); ++i)
    {
        const auto alpha = 0.3f * (float) (i + 1) / (float) trail.size();
        g.setColour (FxLook::violet.withAlpha (alpha));
        g.fillRect (trail[i] - 2.5f, lane.getY(), 5.0f, lane.getHeight());
    }

    g.setColour (FxLook::violet.withAlpha (0.35f));
    g.fillRect (x - 3.0f, lane.getY(), 6.0f, lane.getHeight());
    g.setColour (FxLook::violetLight);
    g.fillRect (x - 1.0f, lane.getY(), 2.0f, lane.getHeight());

    const auto mode = settings.drillNow ? juce::String ("DRILLING EVERY STEP") : (settings.evolve ? juce::String ("EVOLVES") : juce::String ("SAME EVERY BAR"));
    FxLook::smallText (g, "PATTERN #" + juce::String ((int) settings.seed) + juce::String::fromUTF8 ("  \xc2\xb7  ") + mode
                              + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (drills) + (drills == 1 ? " drill" : " drills"),
                       footer, juce::Justification::centredLeft);
}

void DrillEditor::paintEvent (juce::Graphics& g, const DrillProcessor::Event& event, juce::Rectangle<float> box, double stepBeats, bool playing)
{
    const auto colour = colourOf (event.action);
    g.setColour (colour.withAlpha (playing ? 0.4f : 0.18f));
    g.fillRect (box);
    g.setColour (colour);
    g.fillRect (box.withHeight (2.0f));

    const auto inside = box.reduced (2.0f, 8.0f).withTrimmedTop (2.0f);
    const auto eventBeats = (double) event.steps * stepBeats;

    switch (event.action)
    {
        case Action::repeat:
        {
            // Dove comincia ogni ripetizione: si infittiscono (o si allargano) con la rampa, si spengono con il Decay
            const auto fade = 1.0f - 0.6f * drill.parameters.getRawParameterValue ("decay")->load();
            auto start = 0.0, slice = DrillProcessor::repeatBeats (event.repeat);
            auto level = 1.0f;

            for (int count = 0; start < eventBeats && count < 200; ++count)
            {
                const auto x = box.getX() + (float) (start / eventBeats) * box.getWidth();
                g.setColour (colour.withAlpha (0.35f + 0.65f * level));
                g.fillRect (x, inside.getY(), 1.5f, inside.getHeight());

                start += slice;
                slice = juce::jlimit (1.0 / 256.0, std::max (1.0 / 256.0, start), DrillProcessor::nextSliceBeats (DrillProcessor::repeatBeats (event.repeat), eventBeats, start, event.ramp));

                if (count > 0)
                    level *= fade;
            }

            if (std::abs (event.pitch) > 0.5f && box.getWidth() > 22.0f)
                FxLook::smallText (g, (event.pitch > 0.0f ? "+" : "") + juce::String (juce::roundToInt (event.pitch)),
                                   { box.getX() + 2.0f, box.getBottom() - 11.0f, box.getWidth() - 4.0f, 10.0f }, juce::Justification::centredRight, colour);
            break;
        }

        case Action::reverse:
        {
            juce::Path arrow;
            arrow.startNewSubPath (inside.getRight() - 2.0f, inside.getY() + 4.0f);
            arrow.lineTo (inside.getX() + 2.0f, inside.getCentreY());
            arrow.lineTo (inside.getRight() - 2.0f, inside.getBottom() - 4.0f);
            FxLook::strokeGlowing (g, arrow, colour, 1.5f);
            break;
        }

        case Action::tape:
        {
            juce::Path brake;

            for (int i = 0; i <= 24; ++i)
            {
                const auto f = (float) i / 24.0f;
                const auto point = juce::Point<float> (inside.getX() + f * inside.getWidth(), inside.getY() + inside.getHeight() * f * f);
                i == 0 ? brake.startNewSubPath (point) : brake.lineTo (point);
            }

            FxLook::strokeGlowing (g, brake, colour, 1.5f);
            break;
        }

        case Action::scatter:
        {
            const auto pieces = std::max (1, event.steps);
            const auto width = inside.getWidth() / (float) pieces;

            for (int p = 0; p < pieces; ++p)
            {
                const auto height = (float) ((event.salt / (juce::uint32) (p + 1) + (juce::uint32) p * 37u) % 60u) / 60.0f;
                g.setColour (colour.withAlpha (0.8f));
                g.fillRect (inside.getX() + (float) p * width + 1.0f, inside.getY() + height * (inside.getHeight() - 10.0f), std::max (1.0f, width - 2.0f), 8.0f);
            }

            break;
        }
    }
}

//==============================================================================

void DrillEditor::timerCallback()
{
    const auto barBeats = drill.getShownBarBeats();
    const auto beat = drill.getShownBeat();
    const auto bar = (juce::int64) std::floor (beat / barBeats);
    const auto firstBar = bar - (((bar % 2) + 2) % 2);
    const auto lane = screenArea.toFloat().reduced (6.0f, 4.0f);
    const auto position = (float) juce::jlimit (0.0, 1.0, (beat - (double) firstBar * barBeats) / (2.0 * barBeats));
    const auto x = lane.getX() + position * lane.getWidth();

    // Ricomincia da capo: la scia non attraversa tutto lo schema
    if (! trail.empty() && x < trail.back() - 20.0f)
        trail.clear();

    if (std::abs (beat - lastBeat) > 1.0e-6)
        trail.push_back (x);

    lastBeat = beat;

    if (trail.size() > 12)
        trail.erase (trail.begin());

    updateButtons();
    repaint (screenArea);
    repaint (presetArea);
}

void DrillEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = drill.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void DrillEditor::stepPreset (int direction)
{
    const auto& points = DrillProcessor::startingPoints();
    const auto name = drill.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    drill.applyStartingPoint (points[(size_t) index]);
    updateButtons();
    repaint();
}

// Il Print: tutta la traccia o solo il loop. Lo fa Sol DAW (MainComponent): qui si chiede soltanto
void DrillEditor::addPrintItems (juce::PopupMenu& menu)
{
    const auto choice = DrillProcessor::describePrint != nullptr ? DrillProcessor::describePrint (drill) : DrillProcessor::PrintChoice();
    juce::Component::SafePointer<DrillEditor> safe (this);
    const auto print = [safe] (bool loopOnly)
    {
        if (safe != nullptr && DrillProcessor::onPrint != nullptr)
            DrillProcessor::onPrint (safe->drill, loopOnly);
    };

    if (! choice.onTrack)
    {
        menu.addItem ("Print works on tracks (not on groups or returns)", false, false, nullptr);
        return;
    }

    menu.addItem ("The whole track" + (choice.wholeBars.isNotEmpty() ? " (" + choice.wholeBars + ")" : juce::String (" (no clips yet)")),
                  choice.wholeBars.isNotEmpty(), false, [print] { print (false); });
    menu.addItem ("Only the loop (" + choice.loopBars + ")", [print] { print (true); });
    menu.addItem ("Plays \"" + choice.trackName + "\" with all its effects into a WAV, on a new track below;", false, false, nullptr);
    menu.addItem ("this track keeps playing and drilling, so you can print more variations", false, false, nullptr);
}

void DrillEditor::showPrintMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Print to audio");
    addPrintItems (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&printButton));
}

void DrillEditor::showMenu()
{
    juce::Component::SafePointer<DrillEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : DrillProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : DrillProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->drill.applyStartingPoint (each);
                        safe->updateButtons();
                        safe->repaint();
                    }
        });

    menu.addSeparator();
    menu.addItem ("Generate a new pattern", [safe] { if (safe) { safe->drill.generate(); safe->repaint(); } });
    const auto evolving = value ("evolve") >= 0.5f;
    menu.addItem ("Same every bar", true, ! evolving, [safe] { if (safe) safe->setValue ("evolve", 0.0f); });
    menu.addItem ("Evolves (every bar different)", true, evolving, [safe] { if (safe) safe->setValue ("evolve", 1.0f); });
    menu.addItem ("Drill every step (like holding DRILL NOW)", true, value ("drillNow") >= 0.5f,
                  [safe, on = value ("drillNow") >= 0.5f] { if (safe) safe->setValue ("drillNow", on ? 0.0f : 1.0f); });

    juce::PopupMenu grids, lengths;

    for (int i = 0; i < DrillProcessor::numGrids; ++i)
        grids.addItem (DrillProcessor::gridName (i), true, i == juce::roundToInt (value ("grid")), [safe, i] { if (safe) safe->setValue ("grid", (float) i); });

    for (int i = 0; i < DrillProcessor::numLengths; ++i)
        lengths.addItem (DrillProcessor::lengthName (i), true, i == juce::roundToInt (value ("length")), [safe, i] { if (safe) safe->setValue ("length", (float) i); });

    menu.addSeparator();
    menu.addSubMenu ("Grid", grids);
    menu.addSubMenu ("Length", lengths);
    menu.addItem ("Only repeats (no reverse, tape or scatter)", [safe]
    {
        if (safe)
            for (const auto* id : { "reverse", "tape", "scatter" })
                safe->setValue (id, 0.0f);
    });
    menu.addItem ("Mix back to 100 %", [safe] { if (safe) safe->setValue ("mix", 1.0f); });
    juce::PopupMenu printMenu;
    addPrintItems (printMenu);
    menu.addSeparator();
    menu.addSubMenu ("Print to audio", printMenu);
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void DrillEditor::mouseMove (const juce::MouseEvent& event)
{
    juce::String tip;

    if (screenArea.contains (event.getPosition()))
        tip = "The pattern of two bars: red Repeat, violet Reverse, orange Tape stop, pink Scatter. Right-click: all the commands";

    if (presetArea.contains (event.getPosition()))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    setTooltip (tip);
}

void DrillEditor::mouseDown (const juce::MouseEvent& event)
{
    const auto at = event.position;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    const auto presets = presetArea.toFloat();

    if (presets.contains (at))
    {
        if (at.x < presets.getX() + 30.0f)
            stepPreset (-1);
        else if (at.x > presets.getRight() - 30.0f)
            stepPreset (1);
        else
            showMenu();
    }
}
