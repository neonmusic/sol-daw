#include "AmpEditor.h"

AmpEditor::AmpEditor (AmpProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), amp (processorToShow),
      gain (processorToShow.parameters, "gain", "GAIN"),
      bass (processorToShow.parameters, "bass", "BASS"),
      middle (processorToShow.parameters, "middle", "MIDDLE"),
      treble (processorToShow.parameters, "treble", "TREBLE"),
      presence (processorToShow.parameters, "presence", "PRESENCE"),
      power (processorToShow.parameters, "power", "POWER"),
      position (processorToShow.parameters, "position", "POSITION"),
      distance (processorToShow.parameters, "distance", "DISTANCE"),
      mix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      cabinetOn (processorToShow.parameters, "cabinetOn", "Cabinet")
{
    for (auto* knob : { &gain, &bass, &middle, &treble, &presence, &power, &position, &distance, &mix, &output })
        addAndMakeVisible (knob);

    gain.setTooltip ("Gain: how hard the tubes are pushed: from clean to distorted (the volume stays about the same)");
    bass.setTooltip ("Bass: the lows");
    middle.setTooltip ("Middle: the mids: down for a scooped sound, up to cut through the mix");
    treble.setTooltip ("Treble: the highs");
    presence.setTooltip ("Presence: the bite at the very top, after the power amp");
    power.setTooltip ("Power: the power amp: pushed, it bends and \"sits down\" on loud notes (the sag)");
    position.setTooltip ("Position: the mic from the centre of the speaker (bright) to the edge (dark). You can also drag the mic");
    distance.setTooltip ("Distance: the mic close (more lows) or far (fewer lows and a little room). You can also drag the mic");
    mix.setTooltip ("Mix: the amp with the original sound");
    output.setTooltip ("Output: the final level");
    cabinetOn.setTooltip ("Cabinet: on, the sound goes through the speaker and the mic; off, straight out of the amp (harsh)");
    addAndMakeVisible (cabinetOn);

    const std::array<const char*, AmpProcessor::numModels> tips {
        "Clean: glassy and clear, it stays clean for a long time", "Boost: bright, on the edge of breaking up",
        "Blues: warm, a soft crunch that follows how hard you play", "Rock: the classic crunch, three tubes",
        "Lead: smooth and singing, for solos", "Heavy: high gain, tight lows and scooped mids", "Bass: a bass amp, full lows, a growl when pushed" };

    for (int m = 0; m < AmpProcessor::numModels; ++m)
    {
        auto& button = modelButtons[(size_t) m];
        button.setButtonText (AmpProcessor::modelName (m));
        button.setTooltip (tips[(size_t) m]);
        button.onClick = [this, m] { setValue ("model", (float) m); };
        addAndMakeVisible (button);
    }

    const std::array<const char*, AmpProcessor::numMics> micTips {
        "Dynamic: the classic close mic, with presence", "Ribbon: soft and dark, smooth highs", "Condenser: open and detailed" };

    for (int m = 0; m < AmpProcessor::numMics; ++m)
    {
        auto& button = micButtons[(size_t) m];
        button.setButtonText (AmpProcessor::micName (m));
        button.setTooltip (micTips[(size_t) m]);
        button.onClick = [this, m] { setValue ("mic", (float) m); };
        addAndMakeVisible (button);
    }

    for (auto& button : modelButtons)
    {
        button.setLookAndFeel (&FxLook::look());
        button.setWantsKeyboardFocus (false);
    }

    for (auto& button : micButtons)
    {
        button.setLookAndFeel (&FxLook::look());
        button.setWantsKeyboardFocus (false);
    }

    cabinetOn.setWantsKeyboardFocus (false);
    setSize (editorWidth, editorHeight);
    updateButtons();
    startTimerHz (30);
}

AmpEditor::~AmpEditor()
{
    stopTimer();

    for (auto& button : modelButtons)
        button.setLookAndFeel (nullptr);

    for (auto& button : micButtons)
        button.setLookAndFeel (nullptr);
}

//==============================================================================
// Disposizione

void AmpEditor::resized()
{
    presetArea = { 560, 8, 240, 18 };
    tubesArea = { 12, 34, 300, 110 };
    cabinetArea = { 324, 34, 484, 110 };
    boxArea = { 332, 40, 186, 98 };
    cabinetNameArea = { 618, 42, 182, 18 };

    for (int m = 0; m < AmpProcessor::numModels; ++m)
        modelButtons[(size_t) m].setBounds (64 + m * 64, 7, 60, 20);

    cabinetOn.setBounds (532, 40, 80, 22);

    for (int m = 0; m < AmpProcessor::numMics; ++m)
        micButtons[(size_t) m].setBounds (532 + m * 90, 72, 86, 22);

    auto x = 12;

    for (auto* knob : { &gain, &bass, &middle, &treble, &presence, &power })
    {
        knob->setBounds (x, 150, 60, 80);
        x += 78;
    }

    x += 22;

    for (auto* knob : { &position, &distance, &mix, &output })
    {
        knob->setBounds (x, 150, 60, 80);
        x += 78;
    }
}

juce::Rectangle<float> AmpEditor::speakerArea (int index) const
{
    const auto which = (int) value ("cabinet");
    const auto count = AmpProcessor::speakersOf (which);
    const auto box = boxArea.toFloat().reduced (8.0f);
    const auto scale = AmpProcessor::speakerInches (which) / 15.0f * 0.35f + 0.65f;

    if (count == 1)
        return juce::Rectangle<float> (box.getHeight() * scale, box.getHeight() * scale).withCentre (box.getCentre());

    if (count == 2)
    {
        const auto size = std::min (box.getWidth() / 2.0f - 4.0f, box.getHeight()) * scale;
        return juce::Rectangle<float> (size, size).withCentre ({ box.getX() + box.getWidth() * (index == 0 ? 0.25f : 0.75f), box.getCentreY() });
    }

    const auto size = (box.getHeight() / 2.0f - 2.0f) * scale;
    const auto column = index % 2, row = index / 2;
    return juce::Rectangle<float> (size, size).withCentre ({ box.getCentreX() + (column == 0 ? -1.0f : 1.0f) * (size / 2.0f + 6.0f),
                                                             box.getY() + box.getHeight() * (row == 0 ? 0.25f : 0.75f) });
}

juce::Point<float> AmpEditor::micPoint() const
{
    const auto cone = speakerArea (0);
    const auto radius = cone.getWidth() / 2.0f;
    const auto point = cone.getCentre().translated (value ("position") * radius, -value ("distance") * radius * 0.9f);
    return { point.x, std::max ((float) boxArea.getY() + 4.0f, point.y) };
}

void AmpEditor::updateButtons()
{
    const auto which = (int) value ("model");

    for (int m = 0; m < AmpProcessor::numModels; ++m)
        modelButtons[(size_t) m].setToggleState (m == which, juce::dontSendNotification);

    const auto chosenMic = (int) value ("mic");

    for (int m = 0; m < AmpProcessor::numMics; ++m)
        micButtons[(size_t) m].setToggleState (m == chosenMic, juce::dontSendNotification);
}

//==============================================================================
// Disegno

void AmpEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("AMP", juce::Rectangle<int> (16, 7, 44, 20), juce::Justification::centredLeft, false);

    const auto name = amp.parameters.state.getProperty ("startingPoint").toString();
    FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x80\xb9  ") + (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase())
                              + juce::String::fromUTF8 ("  \xe2\x80\xba"),
                       presetArea.toFloat(), juce::Justification::centred, FxLook::magenta);

    paintTubes (g);
    paintCabinet (g);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (147, 12.0f, (float) editorWidth - 12.0f);
    g.drawVerticalLine (12 + 6 * 78 + 4, 154.0f, 226.0f);
}

void AmpEditor::paintTubes (juce::Graphics& g)
{
    FxLook::paintWell (g, tubesArea.toFloat());
    const auto which = (int) value ("model");
    const auto amount = value ("gain");
    const auto plot = juce::Rectangle<float> ((float) tubesArea.getX() + 10.0f, (float) tubesArea.getY() + 16.0f, 220.0f, 76.0f);
    FxLook::smallText (g, "TUBES", { (float) tubesArea.getX() + 8.0f, (float) tubesArea.getY() + 3.0f, 60.0f, 11.0f });

    // La curva: entra da sinistra a destra (da -6 a +6 dB di picco: dove sta il suono), esce in basso e in alto;
    // più Gain, più squadrata
    constexpr auto reach = 0.5f;
    auto loudest = 1.0e-6f;

    for (int i = 0; i <= 60; ++i)
        loudest = std::max (loudest, std::abs (AmpProcessor::curve (which, amount, ((float) i / 60.0f * 2.0f - 1.0f) * reach)));

    const auto toScreen = [&] (float x, float y)
    {
        return juce::Point<float> (plot.getCentreX() + x / reach * plot.getWidth() / 2.0f, plot.getCentreY() - y / loudest * plot.getHeight() / 2.0f * 0.9f);
    };

    g.setColour (FxLook::edge);
    g.drawHorizontalLine ((int) plot.getCentreY(), plot.getX(), plot.getRight());
    g.drawVerticalLine ((int) plot.getCentreX(), plot.getY(), plot.getBottom());

    juce::Path path;

    for (int i = 0; i <= 120; ++i)
    {
        const auto x = ((float) i / 120.0f * 2.0f - 1.0f) * reach;
        const auto point = toScreen (x, AmpProcessor::curve (which, amount, x));
        i == 0 ? path.startNewSubPath (point) : path.lineTo (point);
    }

    FxLook::strokeGlowing (g, path, FxLook::violet, 1.6f);

    // Il punto che corre sulla curva con il suono, e la sua scia
    const auto level = std::min (reach, shownIn);
    const auto now = toScreen (level, AmpProcessor::curve (which, amount, level));

    for (size_t t = trail.size() - 1; t > 0; --t)
        trail[t] = trail[t - 1];

    trail[0] = now;

    for (size_t t = trail.size(); t-- > 0;)
    {
        const auto fade = 1.0f - (float) t / (float) trail.size();
        const auto radius = 1.5f + 3.0f * fade;
        g.setColour ((t == 0 ? FxLook::magenta : FxLook::violetLight).withAlpha (fade * (t == 0 ? 1.0f : 0.4f)));
        g.fillEllipse (trail[t].x - radius, trail[t].y - radius, 2.0f * radius, 2.0f * radius);
    }

    FxLook::smallText (g, AmpProcessor::modelName (which).toUpperCase() + juce::String::fromUTF8 ("  \xc2\xb7  ")
                              + juce::String (AmpProcessor::tubesOf (which)) + juce::String::fromUTF8 (" tubes  \xc2\xb7  gain ")
                              + juce::String (amount * 10.0f, 1),
                       { (float) tubesArea.getX() + 8.0f, (float) tubesArea.getBottom() - 14.0f, 230.0f, 11.0f });

    // IN, SAG, OUT
    const auto bar = [&g, this] (int index, float amountShown, juce::Colour colour, const juce::String& title)
    {
        const auto area = juce::Rectangle<float> ((float) tubesArea.getRight() - 62.0f + (float) index * 22.0f, (float) tubesArea.getY() + 14.0f, 8.0f, 76.0f);
        g.setColour (juce::Colour (0xff050608));
        g.fillRect (area);
        const auto height = area.getHeight() * juce::jlimit (0.0f, 1.0f, amountShown);
        g.setColour (colour);
        g.fillRect (area.withTop (area.getBottom() - height));
        FxLook::smallText (g, title, { area.getX() - 7.0f, area.getBottom() + 2.0f, 22.0f, 10.0f }, juce::Justification::centred);
    };

    const auto meter = [] (float peak) { return (juce::Decibels::gainToDecibels (peak, -100.0f) + 48.0f) / 48.0f; };
    bar (0, meter (shownIn), FxLook::dim, "IN");
    bar (1, shownSag * 2.5f, FxLook::violetDark, "SAG");
    bar (2, meter (shownOut), FxLook::violet, "OUT");
}

void AmpEditor::paintCabinet (juce::Graphics& g)
{
    FxLook::paintWell (g, cabinetArea.toFloat());
    const auto on = value ("cabinetOn") > 0.5f;
    const auto which = (int) value ("cabinet");
    const auto box = boxArea.toFloat();
    const auto alpha = on ? 1.0f : 0.35f;

    // La cassa: il legno scuro, la tela a puntini, i coni che si muovono con il suono
    g.setColour (juce::Colour (0xff15161b).withAlpha (alpha));
    g.fillPath (FxLook::chamfered (box, 6.0f));
    g.setColour (FxLook::edge.withAlpha (alpha));
    g.strokePath (FxLook::chamfered (box, 6.0f), juce::PathStrokeType (1.0f));
    g.setColour (juce::Colour (0xff1d1f26).withAlpha (alpha));

    for (auto y = box.getY() + 6.0f; y < box.getBottom() - 4.0f; y += 5.0f)
        for (auto x = box.getX() + 6.0f; x < box.getRight() - 4.0f; x += 5.0f)
            g.fillRect (x, y, 1.0f, 1.0f);

    const auto moving = on ? std::min (1.0f, shownOut * 2.0f) : 0.0f;

    for (int s = 0; s < AmpProcessor::speakersOf (which); ++s)
    {
        const auto cone = speakerArea (s);
        const auto wobble = 1.0f + 0.03f * moving * std::sin (time * 40.0f + (float) s);
        g.setColour (juce::Colour (0xff0a0b0e).withAlpha (alpha));
        g.fillEllipse (cone);

        for (int r = 0; r < 3; ++r)
        {
            const auto ring = r == 0 ? 1.0f : r == 1 ? 0.72f : 0.45f;
            const auto circle = juce::Rectangle<float> (cone.getWidth() * ring * wobble, cone.getHeight() * ring * wobble).withCentre (cone.getCentre());
            juce::Path path;
            path.addEllipse (circle);

            if (r == 2)
                g.setColour (FxLook::violetDark.withAlpha (alpha * (0.4f + 0.6f * moving)));
            else
                g.setColour (FxLook::violet.withAlpha (alpha * (0.25f + 0.5f * moving)));

            g.strokePath (path, juce::PathStrokeType (r == 0 ? 1.5f : 1.0f));
        }

        const auto cap = juce::Rectangle<float> (cone.getWidth() * 0.18f, cone.getHeight() * 0.18f).withCentre (cone.getCentre());
        g.setColour (FxLook::violet.withAlpha (alpha * (0.3f + 0.7f * moving)));
        g.fillEllipse (cap);
    }

    // Il microfono: più piccolo e più chiaro quando è lontano
    const auto point = micPoint();
    const auto size = juce::jmap (value ("distance"), 9.0f, 5.0f);
    g.setColour (FxLook::red.withAlpha (0.25f));
    g.fillEllipse (juce::Rectangle<float> (size * 2.4f, size * 2.4f).withCentre (point));
    g.setColour (FxLook::red);
    g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (point));
    g.drawLine (point.x, point.y, point.x + size * 1.6f, point.y + size * 1.6f, 2.0f);

    // A destra: la cassa da scegliere, il microfono, dove sta
    const auto names = cabinetNameArea.toFloat();
    FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x80\xb9  ") + AmpProcessor::cabinetName (which).toUpperCase() + juce::String::fromUTF8 ("  \xe2\x80\xba"),
                       names, juce::Justification::centred, on ? FxLook::violetLight : FxLook::dim);

    const auto where = value ("position"), away = value ("distance");
    const auto text = juce::String (where < 0.15f ? "on the centre" : where > 0.85f ? "on the edge" : juce::String (juce::roundToInt (where * 100.0f)) + " % to the edge")
                    + juce::String::fromUTF8 ("  \xc2\xb7  ") + (away < 0.15f ? "close" : away > 0.75f ? "far" : juce::String (juce::roundToInt (away * 100.0f)) + " % away");
    FxLook::smallText (g, "MIC  " + text, { 532.0f, 104.0f, 268.0f, 12.0f }, juce::Justification::centredLeft, on ? FxLook::violetLight : FxLook::dim);
    FxLook::smallText (g, on ? "drag the mic on the speaker" : "cabinet off: straight out of the amp", { 532.0f, 120.0f, 268.0f, 12.0f });
}

//==============================================================================

void AmpEditor::timerCallback()
{
    time += 1.0f / 30.0f;
    shownIn = std::max (amp.getInputPeak(), shownIn * 0.85f);
    shownOut = std::max (amp.getOutputPeak(), shownOut * 0.85f);
    shownSag = std::max (amp.getSag(), shownSag * 0.9f);
    updateButtons();
    repaint (tubesArea);
    repaint (cabinetArea);
    repaint (presetArea);
}

void AmpEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = amp.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void AmpEditor::stepPreset (int direction)
{
    const auto& points = AmpProcessor::startingPoints();
    const auto name = amp.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    amp.applyStartingPoint (points[(size_t) index]);
    updateButtons();
    repaint();
}

void AmpEditor::stepCabinet (int direction)
{
    const auto now = (int) value ("cabinet");
    setValue ("cabinet", (float) ((now + direction + AmpProcessor::numCabinets) % AmpProcessor::numCabinets));
}

void AmpEditor::showMenu()
{
    juce::Component::SafePointer<AmpEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : AmpProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : AmpProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->amp.applyStartingPoint (each);
                        safe->updateButtons();
                        safe->repaint();
                    }
        });

    juce::PopupMenu models, cabinets, mics;

    for (int i = 0; i < AmpProcessor::numModels; ++i)
        models.addItem (AmpProcessor::modelName (i), true, i == (int) value ("model"), [safe, i] { if (safe) safe->setValue ("model", (float) i); });

    for (int i = 0; i < AmpProcessor::numCabinets; ++i)
        cabinets.addItem (AmpProcessor::cabinetName (i), true, i == (int) value ("cabinet"), [safe, i] { if (safe) safe->setValue ("cabinet", (float) i); });

    for (int i = 0; i < AmpProcessor::numMics; ++i)
        mics.addItem (AmpProcessor::micName (i), true, i == (int) value ("mic"), [safe, i] { if (safe) safe->setValue ("mic", (float) i); });

    menu.addSeparator();
    menu.addSubMenu ("Amp", models);
    menu.addSubMenu ("Cabinet", cabinets);
    menu.addSubMenu ("Mic", mics);
    menu.addItem ("Cabinet on", true, value ("cabinetOn") > 0.5f, [safe, on = value ("cabinetOn") > 0.5f] { if (safe) safe->setValue ("cabinetOn", on ? 0.0f : 1.0f); });
    menu.addItem ("Mic back on the centre, close", [safe]
    {
        if (safe)
        {
            safe->setValue ("position", 0.0f);
            safe->setValue ("distance", 0.0f);
        }
    });
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void AmpEditor::mouseMove (const juce::MouseEvent& event)
{
    juce::String tip;

    if (tubesArea.contains (event.getPosition()))
        tip = "The tubes: the more Gain, the more square the curve (more distortion). Right-click: all the commands";

    if (cabinetArea.contains (event.getPosition()))
        tip = "Right-click: all the commands";

    if (boxArea.contains (event.getPosition()))
        tip = "Drag the mic: left and right = from the centre to the edge, up and down = far or close";

    if (cabinetNameArea.contains (event.getPosition()))
        tip = "The cabinet: the arrows change it";

    if (presetArea.contains (event.getPosition()))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    setTooltip (tip);
}

void AmpEditor::mouseDown (const juce::MouseEvent& event)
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

        return;
    }

    const auto names = cabinetNameArea.toFloat();

    if (names.contains (at))
    {
        stepCabinet (at.x < names.getCentreX() ? -1 : 1);
        return;
    }

    // Il microfono: si prende dove si clicca sulla cassa
    if (boxArea.toFloat().contains (at))
    {
        draggingMic = true;
        dragStart = at;
        startPosition = value ("position");
        startDistance = value ("distance");

        for (auto* id : { "position", "distance" })
            amp.parameters.getParameter (id)->beginChangeGesture();
    }
}

void AmpEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (! draggingMic)
        return;

    const auto radius = speakerArea (0).getWidth() / 2.0f;
    const auto move = event.position - dragStart;

    for (const auto& [id, plain] : { std::pair<const char*, float> { "position", startPosition + move.x / radius },
                                     std::pair<const char*, float> { "distance", startDistance - move.y / (radius * 0.9f) } })
    {
        auto* parameter = amp.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (juce::jlimit (0.0f, 1.0f, plain)));
    }

    repaint (cabinetArea);
}

void AmpEditor::mouseUp (const juce::MouseEvent&)
{
    if (! draggingMic)
        return;

    draggingMic = false;

    for (auto* id : { "position", "distance" })
        amp.parameters.getParameter (id)->endChangeGesture();
}
