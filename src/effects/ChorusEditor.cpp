#include "ChorusEditor.h"

namespace
{
    using Mode = ChorusProcessor::Mode;
    constexpr float longestShownMs = 45.0f;
}

ChorusEditor::ChorusEditor (ChorusProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), chorus (processorToShow),
      rate (processorToShow.parameters, "rate", "RATE"),
      note (processorToShow.parameters, "note", "RATE"),
      depth (processorToShow.parameters, "depth", "DEPTH"),
      delay (processorToShow.parameters, "delay", "DELAY"),
      voices (processorToShow.parameters, "voices", "VOICES"),
      width (processorToShow.parameters, "width", "WIDTH"),
      motion (processorToShow.parameters, "motion", "MOTION"),
      feedback (processorToShow.parameters, "feedback", "FEEDBACK"),
      tone (processorToShow.parameters, "tone", "TONE"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      lowCut (processorToShow.parameters, "lowCut", "LOW CUT"),
      warmth (processorToShow.parameters, "warmth", "WARMTH"),
      mix (processorToShow.parameters, "mix", "Mix "),
      sync (processorToShow.parameters, "sync", "Sync")
{
    for (auto* component : std::initializer_list<juce::Component*> { &depth, &delay, &voices, &width, &motion, &feedback, &tone, &output,
                                                                      &mix, &sync, &monoButton, &drawerButton })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &rate, &note, &lowCut, &warmth })
        addChildComponent (*component);

    rate.setTooltip ("How fast the voices move");
    note.setTooltip ("How fast the voices move, in time with the song (Sync)");
    depth.setTooltip ("How much the voices move: more = a more evident wobble. Thick already with little Depth");
    delay.setTooltip ("How late the voices are: short = chorus, long = a doubled sound");
    voices.setTooltip ("How many voices: more = thicker, like a choir");
    width.setTooltip ("How wide the voices go: 0 = all in the centre (a mono chorus)");
    motion.setTooltip ("Stereo motion: how much the voices move by themselves between left and right");
    feedback.setTooltip ("Feedback: positive = more intense and metallic, negative = hollow");
    tone.setTooltip ("The colour of the voices: down = darker, up = brighter");
    output.setTooltip ("The volume after the chorus (also: drag the arrow on the OUT meter)");
    mix.setTooltip ("How much chorus: at 50 % the sound and the voices are equal (drag up or down)");
    sync.setTooltip ("Sync: the Rate follows the tempo of the song (notes) instead of Hz");
    lowCut.setTooltip ("Below this frequency the sound stays dry, out of the chorus: the bass stays solid");
    warmth.setTooltip ("The analog colour: the voices get softer highs and a little grit");
    monoButton.setTooltip ("Mono check: listen in mono (left and right together) to hear that nothing disappears. Not saved");

    const std::array<const char*, ChorusProcessor::numModes> tips { "Classic: the chorus of always, soft and round",
                                                                     "Ensemble: a slow movement plus a fast light shimmer, like analog strings",
                                                                     "Deep: intense and deep, voices further apart, a more evident and irregular movement",
                                                                     "Vibrato: only the pitch wobbles, no clean sound (sets Mix to 100 %)" };

    for (int i = 0; i < ChorusProcessor::numModes; ++i)
    {
        auto& button = modeButtons[(size_t) i];
        button.setButtonText (ChorusProcessor::modeName ((Mode) i));
        button.setTooltip (tips[(size_t) i]);
        button.onClick = [this, i] { chooseMode (i); };
        addAndMakeVisible (button);
    }

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &modeButtons[3], &monoButton, &drawerButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    monoButton.setButtonText ("Mono check");
    monoButton.setClickingTogglesState (true);
    monoButton.setToggleState (chorus.isMonoCheck(), juce::dontSendNotification);
    monoButton.onClick = [this] { chorus.setMonoCheck (monoButton.getToggleState()); repaint(); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    updateButtons();
    setDrawerOpen (chorus.parameters.state.getProperty ("drawerOpen", false));

    for (int v = 0; v < ChorusProcessor::maxVoices; ++v)
        trails[(size_t) v].fill (voicePosition (chorus.getVoice (v)));

    startTimerHz (30);
}

ChorusEditor::~ChorusEditor()
{
    stopTimer();

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &modeButtons[3], &monoButton, &drawerButton })
        button->setLookAndFeel (nullptr);
}

void ChorusEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    chorus.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: Low cut (the bass stays dry) and Warmth (the analog colour)");
    lowCut.setVisible (drawerOpen);
    warmth.setVisible (drawerOpen);
    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

//==============================================================================
// Disposizione

void ChorusEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    screen = { 60, 10, 328, 144 };
    outMeter = { 762, 8, 50, 220 };

    const std::array<int, ChorusProcessor::numModes> widths { 68, 80, 60, 70 };
    auto x = 60;

    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        modeButtons[i].setBounds (x, 162, widths[i], 22);
        x += widths[i] + 3;
    }

    monoButton.setBounds (60, 198, 86, 22);
    sync.setBounds (152, 198, 56, 22);
    mix.setBounds (214, 198, 84, 22);
    drawerButton.setBounds (304, 198, 84, 22);

    rate.setBounds (396, 6, 92, 112);
    note.setBounds (396, 6, 92, 112);
    depth.setBounds (490, 6, 92, 112);
    delay.setBounds (596, 16, 64, 84);
    voices.setBounds (672, 16, 64, 84);

    auto knobX = 396;

    for (auto* knob : { &width, &motion, &feedback, &tone, &output })
    {
        knob->setBounds (knobX, 124, 64, 82);
        knobX += 70;
    }

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    lowCut.setBounds (drawerArea.getX() + 8, 40, 84, 100);
    warmth.setBounds (drawerArea.getX() + 100, 40, 84, 100);
}

//==============================================================================
// Disegno

juce::Point<float> ChorusEditor::voicePosition (const ChorusProcessor::VoiceView& voice) const
{
    const auto area = screen.toFloat();
    const auto top = area.getY() + 26.0f, height = area.getHeight() - 60.0f;
    const auto x = area.getCentreX() + juce::jlimit (-1.0f, 1.0f, voice.pan) * (area.getWidth() * 0.5f - 22.0f);
    const auto y = top + height - std::sqrt (juce::jlimit (0.0f, 1.0f, voice.delayMs / longestShownMs)) * height;
    return { x, y };
}

void ChorusEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", chorus.getInputLevel (0), chorus.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = value ("output");
    FxLook::Meter::paint (g, outMeter, "OUT", chorus.getOutputLevel (0), chorus.getOutputLevel (1), outputDb, false,
                          dragging == Target::outputArrow || hovered == Target::outputArrow);

    paintScreen (g);

    if (dragging == Target::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + chorus.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("ADVANCED", juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);
        const auto notes = juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 150.0f, (float) drawerArea.getWidth() - 20.0f, 70.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText ("Below Low cut the sound stays dry, out of the chorus: the bass stays solid. Warmth: the analog colour (soft highs, a little grit).",
                          notes.toNearestInt(), juce::Justification::topLeft, 5);
    }
}

void ChorusEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screen.toFloat();
    FxLook::paintWell (g, area);
    const auto which = (Mode) juce::jlimit (0, ChorusProcessor::numModes - 1, (int) value ("mode"));
    const auto top = area.getY() + 22.0f, bottom = area.getBottom() - 30.0f;

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

        g.setColour (juce::Colour (0xff17191f));

        for (int i = 1; i < 8; ++i)
            g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) i / 8.0f), top, bottom);

        for (auto y = top; y < bottom; y += 7.0f)
        {
            g.setColour (FxLook::edge);
            g.drawVerticalLine ((int) area.getCentreX(), y, std::min (y + 3.0f, bottom));
        }

        FxLook::smallText (g, "L", { area.getX() + 6.0f, (top + bottom) * 0.5f - 6.0f, 12.0f, 12.0f }, juce::Justification::centredLeft, juce::Colour (0xff4b4f57));
        FxLook::smallText (g, "R", { area.getRight() - 18.0f, (top + bottom) * 0.5f - 6.0f, 12.0f, 12.0f }, juce::Justification::centredRight, juce::Colour (0xff4b4f57));
        FxLook::smallText (g, "long", { area.getX() + 18.0f, top - 2.0f, 40.0f, 11.0f }, juce::Justification::centredLeft, juce::Colour (0xff4b4f57));
        FxLook::smallText (g, "short", { area.getX() + 18.0f, bottom - 12.0f, 40.0f, 11.0f }, juce::Justification::centredLeft, juce::Colour (0xff4b4f57));

        // Le voci: la scia, poi il pallino che brilla (magenta e lilla alternati)
        for (int v = 0; v < ChorusProcessor::maxVoices; ++v)
        {
            const auto voice = chorus.getVoice (v);

            if (voice.presence < 0.02f)
                continue;

            const auto& trail = trails[(size_t) v];

            for (int j = 0; j < trailLength; ++j)
            {
                const auto size = 2.0f + (float) j * 0.08f;
                g.setColour (FxLook::violet.withAlpha (voice.presence * 0.35f * (float) j / (float) trailLength));
                g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (trail[(size_t) j]));
            }

            const auto at = trail[(size_t) trailLength - 1];
            const auto colour = v % 2 == 0 ? FxLook::magenta : FxLook::violet;
            g.setColour (colour.withAlpha (0.22f * voice.presence));
            g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (at));
            g.setColour (colour.withAlpha (voice.presence));
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (at));
            g.setColour (juce::Colours::white.withAlpha (voice.presence));
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (at));
        }

        // La barra MONO: da -1 (in mono si cancella) a +1 (uguale)
        const auto barY = area.getBottom() - 18.0f;
        const auto bar = juce::Rectangle<float> (area.getX() + 48.0f, barY, 180.0f, 8.0f);
        FxLook::smallText (g, "MONO", { area.getX() + 9.0f, barY - 2.0f, 36.0f, 12.0f }, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff15171c));
        g.fillRect (bar);
        g.setColour (FxLook::redEdge);
        g.fillRect (bar.withWidth (bar.getWidth() * 0.5f));
        const auto centre = bar.getCentreX();
        const auto amount = juce::jlimit (-1.0f, 1.0f, shownCorrelation);

        if (amount >= 0.0f)
        {
            g.setColour (FxLook::violet);
            g.fillRect (juce::Rectangle<float> (centre, bar.getY(), bar.getWidth() * 0.5f * amount, bar.getHeight()));
        }
        else
        {
            g.setColour (FxLook::red);
            g.fillRect (juce::Rectangle<float> (centre + bar.getWidth() * 0.5f * amount, bar.getY(), -bar.getWidth() * 0.5f * amount, bar.getHeight()));
        }

        g.setColour (FxLook::edge);
        g.drawVerticalLine ((int) centre, bar.getY() - 2.0f, bar.getBottom() + 2.0f);
        // Intorno allo zero è solo un suono molto largo (in mono cala di 3 dB): il problema è sotto
        const auto shown = std::abs (amount) < 0.005f ? 0.0f : amount;
        const auto safe = amount > -0.1f;
        FxLook::smallText (g, (shown > 0.0f ? "+" : "") + juce::String (shown, 2), { bar.getRight() + 6.0f, barY - 2.0f, 36.0f, 12.0f },
                           juce::Justification::centredLeft, FxLook::text);
        FxLook::smallText (g, safe ? "MONO SAFE" : "PHASE!", { area.getRight() - 78.0f, barY - 2.0f, 70.0f, 12.0f },
                           juce::Justification::centredRight, safe ? FxLook::violetLight : FxLook::red);
    }

    const auto count = (int) value ("voices");
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    const auto speed = value ("sync") > 0.5f ? ChorusProcessor::noteName ((int) value ("note")) : juce::String (value ("rate"), 2) + " Hz";
    FxLook::smallText (g, ChorusProcessor::modeName (which).toUpperCase() + dot + juce::String (count) + (count == 1 ? " VOICE" : " VOICES") + dot + speed,
                       { area.getX() + 9.0f, area.getY() + 4.0f, 220.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);

    const auto warm = value ("warmth");
    FxLook::smallText (g, chorus.isMonoCheck() ? juce::String ("LISTENING IN MONO") : (warm > 0.01f ? "WARM " + juce::String (juce::roundToInt (warm * 100.0f)) + " %" : juce::String ("CLEAN")),
                       { area.getRight() - 129.0f, area.getY() + 4.0f, 120.0f, 12.0f }, juce::Justification::centredRight,
                       chorus.isMonoCheck() ? FxLook::magenta : FxLook::dim);
}

//==============================================================================

void ChorusEditor::timerCallback()
{
    for (int v = 0; v < ChorusProcessor::maxVoices; ++v)
    {
        auto& trail = trails[(size_t) v];
        std::rotate (trail.begin(), trail.begin() + 1, trail.end());
        trail.back() = voicePosition (chorus.getVoice (v));
    }

    shownCorrelation += (chorus.getCorrelation() - shownCorrelation) * 0.25f;
    updateButtons();
    repaint();
}

void ChorusEditor::updateButtons()
{
    const auto which = (int) value ("mode");

    for (int i = 0; i < ChorusProcessor::numModes; ++i)
        modeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);

    const auto synced = value ("sync") > 0.5f;
    rate.setVisible (! synced);
    note.setVisible (synced);
    monoButton.setToggleState (chorus.isMonoCheck(), juce::dontSendNotification);
}

float ChorusEditor::value (const char* id) const
{
    return chorus.parameters.getRawParameterValue (id)->load();
}

void ChorusEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = chorus.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void ChorusEditor::chooseMode (int which)
{
    setValue ("mode", (float) which);

    if (which == (int) Mode::vibrato)
        setValue ("mix", 1.0f); // il vibrato è solo il suono che ondeggia
}

void ChorusEditor::setMonoCheck (bool shouldListenInMono)
{
    chorus.setMonoCheck (shouldListenInMono);
    updateButtons();
    repaint();
}

void ChorusEditor::showMenu()
{
    juce::Component::SafePointer<ChorusEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : ChorusProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : ChorusProcessor::startingPoints())
                    if (each.name == name)
                        safe->chorus.applyStartingPoint (each);
        });

    menu.addSeparator();
    juce::PopupMenu modes;

    for (int i = 0; i < ChorusProcessor::numModes; ++i)
        modes.addItem (ChorusProcessor::modeName ((Mode) i), true, (int) value ("mode") == i, [safe, i] { if (safe) safe->chooseMode (i); });

    menu.addSubMenu ("Character", modes);
    menu.addItem ("Rate in time with the song (Sync)", true, value ("sync") > 0.5f, [safe] { if (safe) safe->setValue ("sync", safe->value ("sync") > 0.5f ? 0.0f : 1.0f); });
    menu.addItem ("Mono check (listen in mono)", true, chorus.isMonoCheck(), [safe] { if (safe) safe->setMonoCheck (! safe->chorus.isMonoCheck()); });
    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (Low cut, Warmth)", [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void ChorusEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = FxLook::Meter::grip (outMeter, false, value ("output")).contains (event.position) ? Target::outputArrow : Target::none;
    setTooltip (now == Target::outputArrow ? "Output: drag up or down (double-click: back to 0 dB)"
              : screen.contains (event.getPosition()) ? "The voices: left and right across, how late up and down. MONO: how it sounds summed in mono (+1 = all there, below 0 something disappears)"
                                                      : juce::String());

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::outputArrow ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ChorusEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ChorusEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = Target::none;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (event.position))
    {
        dragging = Target::outputArrow;
        chorus.parameters.getParameter ("output")->beginChangeGesture();
    }
}

void ChorusEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging != Target::outputArrow)
        return;

    auto* parameter = chorus.parameters.getParameter ("output");
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
    repaint();
}

void ChorusEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::outputArrow)
        chorus.parameters.getParameter ("output")->endChangeGesture();

    dragging = Target::none;
    repaint();
}

void ChorusEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (event.position))
        setValue ("output", 0.0f);
}
