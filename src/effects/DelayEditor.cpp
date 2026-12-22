#include "DelayEditor.h"

namespace
{
    using Mode = DelayProcessor::Mode;
}

DelayEditor::DelayEditor (DelayProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), delay (processorToShow),
      noteLeft (processorToShow.parameters, "noteLeft", "TIME"),
      timeLeft (processorToShow.parameters, "timeLeft", "TIME"),
      noteRight (processorToShow.parameters, "noteRight", "Time R"),
      timeRight (processorToShow.parameters, "timeRight", "Time R"),
      feedback (processorToShow.parameters, "feedback", "FEEDBACK"),
      lowCut (processorToShow.parameters, "lowCut", "Low cut"),
      highCut (processorToShow.parameters, "highCut", "High cut"),
      wow (processorToShow.parameters, "wow", "Wow"),
      wear (processorToShow.parameters, "wear", "Wear"),
      drive (processorToShow.parameters, "drive", "Drive"),
      mix (processorToShow.parameters, "mix", "MIX"),
      width (processorToShow.parameters, "width", "Width"),
      sync (processorToShow.parameters, "sync", "Sync"),
      link (processorToShow.parameters, "link", "Link"),
      duckOn (processorToShow.parameters, "duckOn", "On"),
      freeze (processorToShow.parameters, "freeze", "FREEZE"),
      duckAmount (processorToShow.parameters, "duckAmount")
{
    for (auto* component : std::initializer_list<juce::Component*> { &noteLeft, &timeLeft, &noteRight, &timeRight, &feedback, &lowCut, &highCut, &wow,
                                                                     &wear, &drive, &mix, &width, &sync, &link, &duckOn, &freeze, &duckAmount })
        addAndMakeVisible (*component);

    noteLeft.setTooltip ("The time of the repeats, in time with the song");
    timeLeft.setTooltip ("The time of the repeats, in milliseconds");
    noteRight.setTooltip ("The time of the right side (Link off)");
    timeRight.setTooltip ("The time of the right side, in milliseconds (Link off)");
    feedback.setTooltip ("How many repeats: low = one or two, high = many; above 100 % they grow (Drive keeps them in check)");
    lowCut.setTooltip ("At every repeat the lows below this go away: the repeats stay thin and don't muddy the mix");
    highCut.setTooltip ("At every repeat the highs above this go away: darker repeats sit behind the voice");
    wow.setTooltip ("How much the tape wobbles: the pitch of the repeats sways a little");
    wear.setTooltip ("How much the repeats wear out at every round: darker and rounder each time");
    drive.setTooltip ("Warm dirt inside the loop: the repeats get thicker and rougher");
    mix.setTooltip ("How much delay: on a return channel keep it at 100 % and use the send");
    width.setTooltip ("How wide the repeats are: 0 % in the centre, 150 % wider");
    sync.setTooltip ("Sync: the time follows the song tempo (1/16, 1/8...); off: in milliseconds");
    link.setTooltip ("Link: right and left together; off: the right side has its own time");
    duckOn.setTooltip ("Duck: the repeats step aside while you sing or play, and come back in the pauses");
    duckAmount.setTooltip ("How much the repeats go down while the sound comes in (drag up or down)");
    freeze.setTooltip ("Freeze: the repeats that are there go round forever, new sound doesn't go in");

    const std::array<const char*, 4> lengths { "1/16", "1/8", "1/4", "1/2" };

    for (int i = 0; i < 4; ++i)
    {
        lengthButtons[(size_t) i].setButtonText (lengths[(size_t) i]);
        lengthButtons[(size_t) i].onClick = [this, i]
        {
            const auto now = (int) delay.parameters.getRawParameterValue ("noteLeft")->load();
            setValue ("noteLeft", (float) (i * 3 + now % 3));
        };
    }

    const std::array<const char*, 3> kinds { "Str", "Dot", "Tri" };
    const std::array<const char*, 3> kindTips { "Straight", "Dotted: one and a half times as long (the classic on vocals)", "Triplet: three in the time of two" };

    for (int i = 0; i < 3; ++i)
    {
        kindButtons[(size_t) i].setButtonText (kinds[(size_t) i]);
        kindButtons[(size_t) i].setTooltip (kindTips[(size_t) i]);
        kindButtons[(size_t) i].onClick = [this, i]
        {
            const auto now = (int) delay.parameters.getRawParameterValue ("noteLeft")->load();
            setValue ("noteLeft", (float) (now / 3 * 3 + i));
        };
    }

    const std::array<const char*, 3> layouts { "Mono", "Stereo", "Ping-pong" };
    const std::array<const char*, 3> layoutTips { "Mono: the repeats in the centre", "Stereo: left repeats left, right repeats right",
                                                  "Ping-pong: the repeats bounce between left and right" };

    for (int i = 0; i < 3; ++i)
    {
        stereoButtons[(size_t) i].setButtonText (layouts[(size_t) i]);
        stereoButtons[(size_t) i].setTooltip (layoutTips[(size_t) i]);
        stereoButtons[(size_t) i].onClick = [this, i] { setValue ("stereo", (float) i); };
    }

    for (auto* button : { &lengthButtons[0], &lengthButtons[1], &lengthButtons[2], &lengthButtons[3], &kindButtons[0], &kindButtons[1], &kindButtons[2],
                          &stereoButtons[0], &stereoButtons[1], &stereoButtons[2] })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    updateButtons();
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

DelayEditor::~DelayEditor()
{
    stopTimer();

    for (auto* button : { &lengthButtons[0], &lengthButtons[1], &lengthButtons[2], &lengthButtons[3], &kindButtons[0], &kindButtons[1], &kindButtons[2],
                          &stereoButtons[0], &stereoButtons[1], &stereoButtons[2] })
        button->setLookAndFeel (nullptr);
}

//==============================================================================
// Disposizione

void DelayEditor::resized()
{
    timeWell = { 8, 8, 170, 84 };
    screenArea = { 184, 8, 300, 84 };
    rightWell = { 490, 8, 246, 84 };
    barArea = { 8, 206, 728, 22 };
    outMeter = { 762, 8, 50, 220 };

    sync.setBounds (64, 13, 44, 18);
    link.setBounds (112, 13, 56, 18);

    for (int i = 0; i < 4; ++i)
        lengthButtons[(size_t) i].setBounds (16 + i * 39, 40, 36, 20);

    for (int i = 0; i < 3; ++i)
        kindButtons[(size_t) i].setBounds (16 + i * 52, 65, 48, 20);

    stereoButtons[0].setBounds (500, 32, 48, 20);
    stereoButtons[1].setBounds (552, 32, 56, 20);
    stereoButtons[2].setBounds (612, 32, 74, 20);
    duckOn.setBounds (546, 62, 34, 20);
    duckAmount.setBounds (586, 63, 62, 18);
    freeze.setBounds (656, 60, 74, 24);

    // In mezzo: le grandi (TIME, FEEDBACK, MIX) più alte
    const auto small = [] (juce::Component& knob, int x) { knob.setBounds (x, 106, 62, 78); };
    const auto big = [] (juce::Component& knob, int x) { knob.setBounds (x, 98, 80, 96); };
    big (noteLeft, 8);
    big (timeLeft, 8);
    small (noteRight, 94);
    small (timeRight, 94);
    timeRightSlot = { 94, 106, 62, 78 };
    big (feedback, 162);
    small (lowCut, 248);
    small (highCut, 316);
    small (wow, 384);
    small (wear, 452);
    small (drive, 520);
    big (mix, 588);
    small (width, 674);
}

//==============================================================================
// Disegno

void DelayEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    FxLook::paintWell (g, timeWell.toFloat());
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("TIME", juce::Rectangle<float> (16.0f, 13.0f, 44.0f, 18.0f), juce::Justification::centredLeft, false);

    paintScreen (g);

    FxLook::paintWell (g, rightWell.toFloat());
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("STEREO", juce::Rectangle<float> (500.0f, 12.0f, 80.0f, 16.0f), juce::Justification::centredLeft, false);
    g.drawText ("DUCK", juce::Rectangle<float> (500.0f, 63.0f, 44.0f, 18.0f), juce::Justification::centredLeft, false);

    g.setColour (FxLook::edge);
    g.drawHorizontalLine (96, 8.0f, 736.0f);

    // Time R legato: al suo posto lo dice
    if (delay.parameters.getRawParameterValue ("link")->load() > 0.5f)
    {
        const auto slot = timeRightSlot.toFloat();
        FxLook::smallText (g, "Time R", slot.withHeight (14.0f), juce::Justification::centred);
        FxLook::smallText (g, "= L", slot.withTrimmedTop (24.0f).withHeight (20.0f), juce::Justification::centred, FxLook::text);
        FxLook::smallText (g, "Link off: its own", slot.withTrimmedTop (52.0f).withHeight (14.0f), juce::Justification::centred);
    }

    paintBar (g);

    const auto outputDb = delay.parameters.getRawParameterValue ("output")->load();
    FxLook::Meter::paint (g, outMeter, "OUT", delay.getLevel (0), delay.getLevel (1), outputDb, false,
                          dragging == Target::outputArrow || hovered == Target::outputArrow);

    if (dragging == Target::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + delay.parameters.getParameter ("output")->getCurrentValueAsText());
}

void DelayEditor::paintReel (juce::Graphics& g, juce::Point<float> centre, float radius, float angle, float light)
{
    juce::Path reel;
    reel.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
    reel.addEllipse (juce::Rectangle<float> (radius * 1.3f, radius * 1.3f).withCentre (centre));

    for (int i = 0; i < 3; ++i)
    {
        const auto a = angle + (float) i * juce::MathConstants<float>::twoPi / 3.0f;
        reel.startNewSubPath (centre + juce::Point<float> (std::cos (a), std::sin (a)) * 4.0f);
        reel.lineTo (centre + juce::Point<float> (std::cos (a), std::sin (a)) * (radius - 2.0f));
    }

    FxLook::strokeGlowing (g, reel, FxLook::violetLight.withAlpha (0.55f + 0.45f * light), 1.2f);
    g.setColour (FxLook::violetLight);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (centre));
}

// Lo schermo: le bobine, il nastro con la testina, le ripetizioni (sopra la sinistra, sotto la destra)
void DelayEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screenArea.toFloat();
    FxLook::paintWell (g, area);
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

    const auto value = [this] (const char* id) { return delay.parameters.getRawParameterValue (id)->load(); };
    const auto frozen = value ("freeze") > 0.5f;
    const auto light = frozen ? std::max (glow, 0.6f) : glow;
    const auto centre = area.getCentre();

    juce::ColourGradient aura (FxLook::magenta.withAlpha (0.26f + 0.36f * light), centre.x, centre.y,
                               FxLook::background.withAlpha (0.0f), centre.x + area.getWidth() * 0.5f, centre.y, true);
    aura.addColour (0.3, FxLook::violet.withAlpha (0.2f + 0.3f * light));
    aura.addColour (0.65, FxLook::violetDark.withAlpha (0.08f + 0.14f * light));
    g.setGradientFill (aura);
    g.fillRect (area);

    // Le bobine e il nastro
    const juce::Point<float> leftReel { area.getX() + 40.0f, area.getY() + 32.0f }, rightReel { area.getRight() - 40.0f, area.getY() + 32.0f };
    paintReel (g, leftReel, 19.0f, reelAngle, light);
    paintReel (g, rightReel, 19.0f, reelAngle * 1.07f + 1.0f, light);

    juce::Path tape;
    tape.startNewSubPath (leftReel.translated (0.0f, 19.0f));
    tape.lineTo (leftReel.x + 30.0f, area.getY() + 60.0f);
    tape.lineTo (rightReel.x - 30.0f, area.getY() + 60.0f);
    tape.lineTo (rightReel.translated (0.0f, 19.0f));
    g.setColour (FxLook::violetLight.withAlpha (0.7f));
    g.strokePath (tape, juce::PathStrokeType (1.2f));
    g.setColour (FxLook::red);
    g.drawRect (juce::Rectangle<float> (16.0f, 8.0f).withCentre ({ centre.x, area.getY() + 60.0f }), 1.2f);

    // Le ripetizioni: ognuna più bassa (Feedback), più sfumata (Wear); in Ping-pong una a sinistra e una a destra
    const auto layout = (DelayProcessor::Stereo) juce::jlimit (0, 2, (int) value ("stereo"));
    const auto amount = frozen ? 1.0f : std::min (1.0f, value ("feedback"));
    const auto worn = value ("wear");
    const auto tL = delay.timeMs (false), tR = layout == DelayProcessor::Stereo::mono ? tL : delay.timeMs (true);
    const auto first = area.getX() + 74.0f, last = area.getRight() - 74.0f;
    const auto msPerPixel = std::max (tL, tR) * 6.0f / (last - first);
    const auto rowLeft = area.getY() + 30.0f, rowRight = area.getY() + 53.0f, tall = 19.0f;
    FxLook::smallText (g, "L", { first - 14.0f, rowLeft - 12.0f, 10.0f, 12.0f }, juce::Justification::centred, FxLook::violetLight);
    FxLook::smallText (g, "R", { first - 14.0f, rowRight - 12.0f, 10.0f, 12.0f }, juce::Justification::centred, FxLook::violetLight);

    auto timeAt = 0.0f, height = 1.0f;

    for (int k = 0; k < 10; ++k)
    {
        // Mono e Stereo: ogni ripetizione su tutti e due i lati; Ping-pong: una per lato, a turno
        const auto pingPong = layout == DelayProcessor::Stereo::pingPong;
        timeAt += pingPong ? (k % 2 == 0 ? tL : tR) : tL;
        const auto x = first + timeAt / msPerPixel;

        if (x > last || height < 0.03f)
            break;

        const auto blur = 2.0f + (float) k * worn * 2.5f;
        const auto alpha = std::max (0.15f, 1.0f - (float) k * 0.1f);

        for (int side = 0; side < 2; ++side)
        {
            if (pingPong && ((k % 2 == 0) != (side == 0)))
                continue;

            const auto row = side == 0 ? rowLeft : rowRight;
            const auto bar = juce::Rectangle<float> (x - 2.0f, row - tall * height, 4.0f, tall * height);
            g.setColour (FxLook::violet.withAlpha (0.12f * alpha));
            g.fillRect (bar.expanded (blur, 1.0f));
            g.setColour (FxLook::violetLight.withAlpha (alpha));
            g.fillRect (bar);
        }

        height *= amount;
    }

    // Le frecce e il nome
    const auto arrowColour = [this] (Target target) { return hovered == target ? FxLook::violetLight : FxLook::text.withAlpha (0.7f); };
    g.setFont (juce::FontOptions (24.0f));
    g.setColour (arrowColour (Target::previousMode));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9"), juce::Rectangle<float> (area.getX() + 2.0f, area.getY() + 50.0f, 18.0f, 30.0f), juce::Justification::centred, false);
    g.setColour (arrowColour (Target::nextMode));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"), juce::Rectangle<float> (area.getRight() - 20.0f, area.getY() + 50.0f, 18.0f, 30.0f), juce::Justification::centred, false);

    const auto which = (Mode) juce::jlimit (0, DelayProcessor::numModes - 1, (int) value ("mode"));
    g.setColour (hovered == Target::modeName ? FxLook::violetLight : FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (DelayProcessor::modeName (which).toUpperCase(), juce::Rectangle<float> (centre.x - 50.0f, area.getBottom() - 16.0f, 100.0f, 14.0f),
                juce::Justification::centred, false);

    if (frozen)
        FxLook::smallText (g, "FROZEN", { centre.x - 30.0f, area.getY() + 3.0f, 60.0f, 12.0f }, juce::Justification::centred, FxLook::violetLight);
}

void DelayEditor::paintBar (juce::Graphics& g)
{
    const auto area = barArea.toFloat();
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (area, 5.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (area, 5.0f), juce::PathStrokeType (1.0f));

    g.setColour (FxLook::violetLight);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (summary(), area.withTrimmedLeft (10.0f).withTrimmedRight (150.0f), juce::Justification::centredLeft, true);
    FxLook::smallText (g, "Right-click: starting points", area.withTrimmedRight (10.0f), juce::Justification::centredRight);
}

juce::String DelayEditor::summary() const
{
    const auto text = [this] (const char* id) { return delay.parameters.getParameter (id)->getCurrentValueAsText(); };
    const auto on = [this] (const char* id) { return delay.parameters.getRawParameterValue (id)->load() > 0.5f; };
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    juce::String line;
    line << text ("mode") << dot;

    if (on ("sync"))
        line << text ("noteLeft") << " (" << juce::roundToInt (delay.timeMs (false)) << " ms)";
    else
        line << text ("timeLeft");

    if (! on ("link"))
        line << " / R " << (on ("sync") ? text ("noteRight") : text ("timeRight"));

    line << dot << "Feedback " << text ("feedback") << dot << text ("stereo");

    if (on ("duckOn"))
        line << dot << "Duck " << text ("duckAmount");

    line << dot << "Mix " << text ("mix");

    if (on ("freeze"))
        line << dot << "FROZEN";

    return line;
}

//==============================================================================

void DelayEditor::timerCallback()
{
    glow += (std::min (1.0f, delay.getEchoLevel()) - glow) * 0.15f;

    // Le bobine girano più in fretta con un tempo corto; ferme con il Freeze, piano quando non suona niente
    if (delay.parameters.getRawParameterValue ("freeze")->load() < 0.5f)
        reelAngle += 0.06f * (0.3f + 0.7f * std::min (1.0f, glow * 2.0f)) * std::clamp (375.0f / std::max (20.0f, delay.timeMs (false)), 0.3f, 4.0f);

    updateButtons();
    repaint();
}

void DelayEditor::updateButtons()
{
    const auto value = [this] (const char* id) { return delay.parameters.getRawParameterValue (id)->load(); };
    const auto synced = value ("sync") > 0.5f;
    const auto linked = value ("link") > 0.5f;
    const auto note = juce::jlimit (0, DelayProcessor::numNotes - 1, (int) value ("noteLeft"));

    for (int i = 0; i < 4; ++i)
    {
        lengthButtons[(size_t) i].setToggleState (i == note / 3, juce::dontSendNotification);
        lengthButtons[(size_t) i].setEnabled (synced);
        lengthButtons[(size_t) i].setAlpha (synced ? 1.0f : 0.35f);
    }

    for (int i = 0; i < 3; ++i)
    {
        kindButtons[(size_t) i].setToggleState (i == note % 3, juce::dontSendNotification);
        kindButtons[(size_t) i].setEnabled (synced);
        kindButtons[(size_t) i].setAlpha (synced ? 1.0f : 0.35f);
    }

    const auto layout = juce::jlimit (0, 2, (int) value ("stereo"));

    for (int i = 0; i < 3; ++i)
        stereoButtons[(size_t) i].setToggleState (i == layout, juce::dontSendNotification);

    noteLeft.setVisible (synced);
    timeLeft.setVisible (! synced);
    noteRight.setVisible (synced && ! linked);
    timeRight.setVisible (! synced && ! linked);
}

void DelayEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = delay.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void DelayEditor::stepMode (int direction)
{
    const auto now = (int) delay.parameters.getRawParameterValue ("mode")->load();
    setValue ("mode", (float) ((now + direction + DelayProcessor::numModes) % DelayProcessor::numModes));
}

void DelayEditor::showModeMenu()
{
    juce::Component::SafePointer<DelayEditor> safe (this);
    juce::PopupMenu menu;
    const auto now = (int) delay.parameters.getRawParameterValue ("mode")->load();

    for (int i = 0; i < DelayProcessor::numModes; ++i)
        menu.addItem (DelayProcessor::modeName ((Mode) i), true, i == now, [safe, i] { if (safe) safe->setValue ("mode", (float) i); });

    menu.showMenuAsync (juce::PopupMenu::Options());
}

void DelayEditor::showMenu()
{
    juce::Component::SafePointer<DelayEditor> safe (this);
    juce::PopupMenu menu, modes;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : DelayProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : DelayProcessor::startingPoints())
                    if (each.name == name)
                        safe->delay.applyStartingPoint (each);
        });

    menu.addSeparator();
    const auto now = (int) delay.parameters.getRawParameterValue ("mode")->load();

    for (int i = 0; i < DelayProcessor::numModes; ++i)
        modes.addItem (DelayProcessor::modeName ((Mode) i), true, i == now, [safe, i] { if (safe) safe->setValue ("mode", (float) i); });

    menu.addSubMenu ("Character", modes);

    const auto frozen = delay.parameters.getRawParameterValue ("freeze")->load() > 0.5f;
    const auto synced = delay.parameters.getRawParameterValue ("sync")->load() > 0.5f;
    menu.addItem ("Freeze", true, frozen, [safe, frozen] { if (safe) safe->setValue ("freeze", frozen ? 0.0f : 1.0f); });
    menu.addItem ("In time with the song (Sync)", true, synced, [safe, synced] { if (safe) safe->setValue ("sync", synced ? 0.0f : 1.0f); });
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

DelayEditor::Target DelayEditor::targetAt (juce::Point<float> point) const
{
    const auto area = screenArea.toFloat();

    if (juce::Rectangle<float> (area.getX(), area.getY() + 46.0f, 24.0f, 36.0f).contains (point))
        return Target::previousMode;

    if (juce::Rectangle<float> (area.getRight() - 24.0f, area.getY() + 46.0f, 24.0f, 36.0f).contains (point))
        return Target::nextMode;

    if (juce::Rectangle<float> (area.getCentreX() - 50.0f, area.getBottom() - 18.0f, 100.0f, 18.0f).contains (point))
        return Target::modeName;

    const auto outputDb = delay.parameters.getRawParameterValue ("output")->load();

    if (FxLook::Meter::grip (outMeter, false, outputDb).contains (point))
        return Target::outputArrow;

    return Target::none;
}

void DelayEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now == Target::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (now == Target::previousMode ? "The previous character"
              : now == Target::nextMode     ? "The next character"
              : now == Target::modeName     ? "Click: all the characters"
              : now == Target::outputArrow  ? "Output: drag up or down (double-click: back to 0 dB)"
              : screenArea.contains (event.getPosition()) ? "The tape and the repeats: top left, bottom right. Right-click: starting points" : juce::String());
    repaint();
}

void DelayEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void DelayEditor::mouseDown (const juce::MouseEvent& event)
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
            delay.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Target::none:
            break;
    }
}

void DelayEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging != Target::outputArrow)
        return;

    auto* output = delay.parameters.getParameter ("output");
    const auto& range = output->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    output->setValueNotifyingHost (output->convertTo0to1 (std::round (db * 2.0f) / 2.0f)); // a mezzi dB
    repaint();
}

void DelayEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::outputArrow)
        delay.parameters.getParameter ("output")->endChangeGesture();

    dragging = Target::none;
    repaint();
}

void DelayEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position) == Target::outputArrow)
        setValue ("output", 0.0f);
}
