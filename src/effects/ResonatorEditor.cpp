#include "ResonatorEditor.h"

namespace
{
    using Mode = ResonatorProcessor::Mode;
    using Object = ResonatorProcessor::Object;

    // Un livello (0..1 circa) in 0..1 su una scala di 60 dB, così si vedono anche le code
    float shown (float level, float range = 60.0f)
    {
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -100.0f) + range) / range);
    }

    juce::String joined (const juce::StringArray& names)
    {
        return names.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
    }
}

ResonatorEditor::ResonatorEditor (ResonatorProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), resonator (processorToShow),
      root (processorToShow.parameters, "root", "ROOT"),
      chord (processorToShow.parameters, "chord", "CHORD"),
      decay (processorToShow.parameters, "decay", "DECAY"),
      bright (processorToShow.parameters, "bright", "BRIGHT"),
      pluck (processorToShow.parameters, "pluck", "PLUCK"),
      spread (processorToShow.parameters, "spread", "SPREAD"),
      object (processorToShow.parameters, "object", "OBJECT"),
      tune (processorToShow.parameters, "tune", "TUNE"),
      bodyDecay (processorToShow.parameters, "bodyDecay", "DECAY"),
      material (processorToShow.parameters, "material", "MATERIAL"),
      hit (processorToShow.parameters, "hit", "HIT"),
      inharm (processorToShow.parameters, "inharm", "INHARM"),
      key (processorToShow.parameters, "key", "ROOT"),
      scale (processorToShow.parameters, "scale", "SCALE"),
      spectralDecay (processorToShow.parameters, "spectralDecay", "DECAY"),
      focus (processorToShow.parameters, "focus", "FOCUS"),
      shimmer (processorToShow.parameters, "shimmer", "SHIMMER"),
      blur (processorToShow.parameters, "blur", "BLUR"),
      inputCut (processorToShow.parameters, "inputCut", "INPUT"),
      mix (processorToShow.parameters, "mix", "MIX"),
      width (processorToShow.parameters, "width", "WIDTH"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      freeze (processorToShow.parameters, "freeze", "Freeze")
{
    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
        for (auto* knob : knobsOf ((Mode) m))
            addChildComponent (knob);

    for (auto* knob : { &inputCut, &mix, &width, &output })
        addAndMakeVisible (knob);

    root.setTooltip ("Root: the lowest note of the strings");
    chord.setTooltip ("Chord: the notes of the five strings (Unison: all on Root, a little out of tune with each other)");
    decay.setTooltip ("Decay: how long the strings ring");
    bright.setTooltip ("Bright: dark, soft strings (left) or bright, metallic ones (right)");
    pluck.setTooltip ("Pluck: only the attacks (hits, consonants) pluck the strings: drier, clearer");
    spread.setTooltip ("Spread: the strings open from the centre to left and right");
    object.setTooltip ("Object: Beam, Marimba, String, Membrane (a drum skin), Plate, Pipe (closed), Tube (open)");
    tune.setTooltip ("Tune: the note of the object");
    bodyDecay.setTooltip ("Decay: how long the object rings");
    material.setTooltip ("Material: wood (left, the high tones die quickly) to metal (right, everything rings)");
    hit.setTooltip ("Hit: where you hit it, from the edge to the middle: the colour changes");
    inharm.setTooltip ("Inharm: the tones move apart, out of tune like a bell");
    key.setTooltip ("Root: the key of the scale");
    scale.setTooltip ("Scale: the notes the sound is pulled onto (in every octave)");
    spectralDecay.setTooltip ("Decay: how long the notes keep ringing");
    focus.setTooltip ("Focus: how precisely the sound is pulled onto the notes (right = pure notes)");
    shimmer.setTooltip ("Shimmer: adds the octave above, bright and airy");
    blur.setTooltip ("Blur: the notes swell slowly and melt into each other");
    freeze.setTooltip ("Freeze: the notes stop where they are and keep ringing");
    inputCut.setTooltip ("Input: cuts the lows going into the resonator, so it doesn't boom");
    mix.setTooltip ("Mix: the resonance with the original sound");
    width.setTooltip ("Width: 0 % mono, 100 % as it is, 200 % wider");
    output.setTooltip ("Output: the final level");

    const std::array<const char*, ResonatorProcessor::numModes> tips {
        "Strings: five tuned strings ring with the sound", "Body: the sound makes an object vibrate (a plate, a drum skin, a bar...)",
        "Spectral: the sound is pulled onto the notes of a scale and keeps ringing" };

    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
    {
        auto& button = modeButtons[(size_t) m];
        button.setButtonText (ResonatorProcessor::modeName ((Mode) m));
        button.setTooltip (tips[(size_t) m]);
        button.onClick = [this, m] { setValue ("mode", (float) m); };
        addAndMakeVisible (button);
    }

    fixedButton.setButtonText ("Fixed");
    fixedButton.setTooltip ("Fixed: the notes are the ones on the knobs");
    fixedButton.onClick = [this] { resonator.setNotesTrack (Sidechain::noNotes); updateControls(); repaint(); };
    notesButton.setTooltip ("Notes from: a MIDI track tunes the resonator to the notes you play (arm it to play live)");
    notesButton.onClick = [this] { showNotesMenu (&notesButton); };
    addAndMakeVisible (fixedButton);
    addAndMakeVisible (notesButton);
    addChildComponent (freeze);

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &fixedButton, &notesButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    freeze.setWantsKeyboardFocus (false);
    setSize (editorWidth, editorHeight);
    updateControls();
    startTimerHz (30);
}

ResonatorEditor::~ResonatorEditor()
{
    stopTimer();

    for (auto* button : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &fixedButton, &notesButton })
        button->setLookAndFeel (nullptr);
}

std::vector<juce::Component*> ResonatorEditor::knobsOf (Mode which)
{
    switch (which)
    {
        case Mode::strings:  return { &root, &chord, &decay, &bright, &pluck, &spread };
        case Mode::body:     return { &object, &tune, &bodyDecay, &material, &hit, &inharm };
        case Mode::spectral: return { &key, &scale, &spectralDecay, &focus, &shimmer, &blur };
    }

    return {};
}

//==============================================================================
// Disposizione

void ResonatorEditor::resized()
{
    presetArea = { 500, 8, 220, 18 };
    screenArea = { 12, 34, 560, 110 };
    sideArea = { 584, 34, 224, 110 };

    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
        modeButtons[(size_t) m].setBounds (110 + m * 74, 7, 70, 20);

    fixedButton.setBounds (594, 54, 96, 22);
    notesButton.setBounds (696, 54, 102, 22);
    freeze.setBounds (594, 116, 96, 22);

    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
    {
        auto x = 12;

        for (auto* knob : knobsOf ((Mode) m))
        {
            knob->setBounds (x, 150, 60, 80);
            x += 78;
        }
    }

    auto x = 12 + 6 * 78 + 22;

    for (auto* knob : { &inputCut, &mix, &width, &output })
    {
        knob->setBounds (x, 150, 60, 80);
        x += 78;
    }
}

void ResonatorEditor::updateControls()
{
    const auto which = (int) resonator.currentMode();

    if (which != shownMode)
    {
        shownMode = which;

        for (int m = 0; m < ResonatorProcessor::numModes; ++m)
            for (auto* knob : knobsOf ((Mode) m))
                knob->setVisible (m == which);

        freeze.setVisible ((Mode) which == Mode::spectral);
    }

    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
        modeButtons[(size_t) m].setToggleState (m == which, juce::dontSendNotification);

    const auto routed = resonator.notesTrack() != Sidechain::noNotes;
    fixedButton.setToggleState (! routed, juce::dontSendNotification);
    notesButton.setToggleState (routed, juce::dontSendNotification);
    notesButton.setButtonText ((routed ? notesName() : juce::String ("Notes")) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
}

//==============================================================================
// Disegno

void ResonatorEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("RESONATOR", juce::Rectangle<int> (16, 7, 90, 20), juce::Justification::centredLeft, false);

    const auto name = resonator.parameters.state.getProperty ("startingPoint").toString();
    FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x80\xb9  ") + (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase())
                              + juce::String::fromUTF8 ("  \xe2\x80\xba"),
                       presetArea.toFloat(), juce::Justification::centred, FxLook::magenta);

    FxLook::paintWell (g, screenArea.toFloat());
    const auto inside = screenArea.toFloat().reduced (6.0f, 4.0f);

    switch (resonator.currentMode())
    {
        case Mode::strings:  paintStrings (g, inside); break;
        case Mode::body:     paintBody (g, inside); break;
        case Mode::spectral: paintSpectral (g, inside); break;
    }

    paintNotes (g);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (147, 12.0f, (float) editorWidth - 12.0f);
    g.drawVerticalLine (12 + 6 * 78 + 4, 154.0f, 226.0f);
}

void ResonatorEditor::paintStrings (juce::Graphics& g, juce::Rectangle<float> area)
{
    // Le cinque corde: vibrano quanto suonano, con due scie che svaniscono
    for (int s = 0; s < ResonatorProcessor::numStrings; ++s)
    {
        const auto y = area.getY() + 10.0f + (float) s * 20.0f;
        const auto level = juce::jlimit (0.0f, 1.0f, resonator.getStringLevel (s) * 1.5f);
        const auto left = area.getX() + 36.0f, right = area.getRight() - 6.0f;
        FxLook::smallText (g, ResonatorProcessor::noteName (resonator.getStringNote (s)), { area.getX() + 2.0f, y - 6.0f, 32.0f, 12.0f },
                           juce::Justification::centredLeft, FxLook::violetLight);

        for (int trail = 2; trail >= 0; --trail)
        {
            const auto moment = time - 0.05f * (float) trail;
            juce::Path path;

            for (auto x = left; x <= right; x += 3.0f)
            {
                const auto u = (x - left) / (right - left);
                const auto bend = 8.0f * level * std::sin (juce::MathConstants<float>::pi * u)
                                * std::sin (moment * (9.0f + 2.3f * (float) s) + u * (float) (s + 1) * 3.0f);
                path.isEmpty() ? path.startNewSubPath (x, y + bend) : path.lineTo (x, y + bend);
            }

            const auto alpha = (0.3f + 0.7f * std::min (1.0f, level * 3.0f)) * (trail == 0 ? 1.0f : 0.35f / (float) trail);

            if (trail == 0)
                FxLook::strokeGlowing (g, path, FxLook::violet.withAlpha (alpha), 1.4f);
            else
            {
                g.setColour (FxLook::violetDark.withAlpha (alpha));
                g.strokePath (path, juce::PathStrokeType (1.0f));
            }
        }
    }

    FxLook::smallText (g, "STRINGS  " + ResonatorProcessor::chordName ((int) value ("chord")).toUpperCase(),
                       { area.getRight() - 160.0f, area.getBottom() - 10.0f, 156.0f, 10.0f }, juce::Justification::centredRight);
}

void ResonatorEditor::paintBody (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto which = (Object) juce::jlimit (0, ResonatorProcessor::numObjects - 1, (int) value ("object"));
    const auto modes = resonator.getBodyModes();
    const auto shownModes = std::min (modes, 10);
    std::array<float, 10> amounts {}, levels {};

    for (int k = 0; k < shownModes; ++k)
    {
        amounts[(size_t) k] = shown (resonator.getModeLevel (k) * 4.0f, 50.0f);
        levels[(size_t) k] = amounts[(size_t) k] * std::cos (time * (5.0f + 2.1f * (float) k));
    }

    const auto dot = [&g] (float x, float y, float z)
    {
        const auto size = std::abs (z);
        const auto radius = 1.4f + 4.0f * std::min (1.0f, size);
        g.setColour ((z > 0.0f ? FxLook::violet : FxLook::violetDark).withAlpha (0.25f + 0.75f * std::min (1.0f, size)));
        g.fillEllipse (x - radius, y - radius, 2.0f * radius, 2.0f * radius);
    };

    const auto centre = area.getCentre().translated (0.0f, -6.0f);
    g.setColour (FxLook::edge);

    if (which == Object::plate)
    {
        const auto plate = juce::Rectangle<float> (400.0f, 72.0f).withCentre (centre);
        g.drawRect (plate.expanded (6.0f), 1.0f);

        for (int i = 0; i < 18; ++i)
            for (int j = 0; j < 6; ++j)
            {
                const auto u = ((float) i + 0.5f) / 18.0f, v = ((float) j + 0.5f) / 6.0f;
                auto z = 0.0f;

                for (int k = 0; k < shownModes; ++k)
                {
                    const auto [m, n] = ResonatorProcessor::plateShape (k);
                    z += levels[(size_t) k] * std::sin (juce::MathConstants<float>::pi * (float) m * u) * std::sin (juce::MathConstants<float>::pi * (float) n * v);
                }

                dot (plate.getX() + u * plate.getWidth(), plate.getY() + v * plate.getHeight(), z);
            }
    }
    else if (which == Object::membrane)
    {
        const auto radius = 40.0f;
        g.drawEllipse (juce::Rectangle<float> (2.0f * radius + 12.0f, 2.0f * radius + 12.0f).withCentre (centre), 1.0f);

        for (int ringIndex = 0; ringIndex < 5; ++ringIndex)
        {
            const auto r = ((float) ringIndex + 0.5f) / 5.0f;
            const auto count = 6 + ringIndex * 5;

            for (int a = 0; a < count; ++a)
            {
                const auto angle = juce::MathConstants<float>::twoPi * (float) a / (float) count;
                auto z = 0.0f;

                for (int k = 0; k < shownModes; ++k)
                    z += levels[(size_t) k] * std::cos ((float) (k % 3) * angle) * std::cos (juce::MathConstants<float>::pi * ((float) (k / 3) + 0.5f) * r);

                dot (centre.x + std::cos (angle) * r * radius, centre.y + std::sin (angle) * r * radius, z);
            }
        }
    }
    else
    {
        // Gli oggetti lunghi: la forma e la linea che si piega con i modi
        const auto left = area.getX() + 60.0f, right = area.getRight() - 60.0f;
        const auto tube = which == Object::pipe || which == Object::tube;

        if (which == Object::beam || which == Object::marimba)
            g.drawRect (juce::Rectangle<float> (left, centre.y - 8.0f, right - left, 16.0f), 1.0f);

        if (tube)
        {
            g.drawHorizontalLine ((int) (centre.y - 22.0f), left, right);
            g.drawHorizontalLine ((int) (centre.y + 22.0f), left, right);

            if (which == Object::pipe)
                g.drawVerticalLine ((int) left, centre.y - 22.0f, centre.y + 22.0f);
        }

        if (which == Object::string)
        {
            g.fillRect (left - 3.0f, centre.y - 10.0f, 3.0f, 20.0f);
            g.fillRect (right, centre.y - 10.0f, 3.0f, 20.0f);
        }

        for (int trail = 1; trail >= 0; --trail)
        {
            juce::Path path;
            const auto moment = time - 0.06f * (float) trail;

            for (auto x = left; x <= right; x += 3.0f)
            {
                const auto u = (x - left) / (right - left);
                auto z = 0.0f;

                for (int k = 0; k < shownModes; ++k)
                    z += amounts[(size_t) k] * std::cos (moment * (5.0f + 2.1f * (float) k)) * std::sin (juce::MathConstants<float>::pi * (float) (k + 1) * u);

                const auto y = centre.y + juce::jlimit (-26.0f, 26.0f, z * 12.0f);
                path.isEmpty() ? path.startNewSubPath (x, y) : path.lineTo (x, y);
            }

            if (trail == 0)
                FxLook::strokeGlowing (g, path, FxLook::violet, 1.5f);
            else
            {
                g.setColour (FxLook::violetDark.withAlpha (0.35f));
                g.strokePath (path, juce::PathStrokeType (1.0f));
            }
        }
    }

    FxLook::smallText (g, ResonatorProcessor::objectName (which).toUpperCase() + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (modes) + " modes"
                              + juce::String::fromUTF8 ("  \xc2\xb7  tuned to ") + ResonatorProcessor::noteName (resonator.getBodyNote())
                              + juce::String::fromUTF8 ("  \xc2\xb7  hit at ") + juce::String (juce::roundToInt (value ("hit") * 100.0f)) + " %",
                       { area.getX() + 2.0f, area.getBottom() - 10.0f, area.getWidth() - 4.0f, 10.0f }, juce::Justification::centredLeft);
}

void ResonatorEditor::paintSpectral (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto first = ResonatorProcessor::lowestNote, last = ResonatorProcessor::highestNote;
    const auto base = area.getBottom() - 4.0f, top = area.getY() + 16.0f;
    const auto step = area.getWidth() / (float) (last - first + 1);
    juce::StringArray classes;

    for (int n = first; n <= last; ++n)
    {
        const auto x = area.getX() + (float) (n - first) * step;
        const auto allowed = resonator.isNoteAllowed (n);

        if (allowed && n < first + 12)
            classes.add (juce::MidiMessage::getMidiNoteName (n, true, false, 3));

        if (! allowed)
            continue;

        g.setColour (FxLook::edge);
        g.fillRect (x, base, std::max (1.0f, step - 1.0f), 3.0f);

        const auto level = shown (resonator.getNoteLevel (n));
        caps[(size_t) n] = std::max (level, caps[(size_t) n] - 0.01f);
        const auto height = level * (base - top);

        if (height > 0.5f)
        {
            g.setColour (FxLook::violet.withAlpha (0.18f));
            g.fillRect (x - 1.5f, base - height - 1.5f, step + 2.0f, height + 1.5f);
            g.setColour (FxLook::violet);
            g.fillRect (x, base - height, std::max (1.0f, step - 1.0f), height);
        }

        if (caps[(size_t) n] > 0.02f)
        {
            g.setColour (FxLook::magenta.withAlpha (0.8f));
            g.fillRect (x, base - caps[(size_t) n] * (base - top) - 1.0f, std::max (1.0f, step - 1.0f), 1.5f);
        }
    }

    FxLook::smallText (g, joined (classes) + (value ("freeze") > 0.5f ? juce::String ("      FROZEN") : juce::String()),
                       { area.getX() + 2.0f, area.getY(), area.getWidth() - 4.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);
}

void ResonatorEditor::paintNotes (juce::Graphics& g)
{
    FxLook::paintWell (g, sideArea.toFloat());
    FxLook::smallText (g, "NOTES", { 594.0f, 38.0f, 100.0f, 12.0f });

    const auto playing = resonator.isPlayingNotes();
    const auto routed = resonator.notesTrack() != Sidechain::noNotes;
    juce::String first, second;

    switch (resonator.currentMode())
    {
        case Mode::strings:
        {
            juce::StringArray names;

            for (int s = 0; s < ResonatorProcessor::numStrings; ++s)
                names.add (ResonatorProcessor::noteName (resonator.getStringNote (s)));

            first = playing ? "the notes you play"
                            : "Root " + ResonatorProcessor::noteName (juce::roundToInt (value ("root"))) + juce::String::fromUTF8 (" \xc2\xb7 Chord ")
                                  + ResonatorProcessor::chordName ((int) value ("chord"));
            second = joined (names);
            break;
        }

        case Mode::body:
            first = ResonatorProcessor::objectName ((Object) (int) value ("object")) + ", tuned to " + ResonatorProcessor::noteName (resonator.getBodyNote());
            second = playing ? "it follows the last note you play" : "or the last note of a MIDI track";
            break;

        case Mode::spectral:
            first = playing ? "the notes you play, in every octave"
                            : ResonatorProcessor::scaleName ((int) value ("scale")) + " in "
                                  + juce::MidiMessage::getMidiNoteName (juce::roundToInt (value ("key")), true, false, 3);
            second = value ("freeze") > 0.5f ? "frozen: the notes keep ringing" : "the sound is pulled onto them";
            break;
    }

    if (routed && ! playing)
        second = "waiting for the first note...";

    FxLook::smallText (g, first, { 594.0f, 82.0f, 206.0f, 13.0f }, juce::Justification::centredLeft, FxLook::violetLight);
    FxLook::smallText (g, second, { 594.0f, 97.0f, 206.0f, 13.0f }, juce::Justification::centredLeft);
}

//==============================================================================

juce::String ResonatorEditor::notesName() const
{
    const auto track = resonator.notesTrack();

    if (track == Sidechain::noNotes)
        return "Fixed";

    if (track == Sidechain::thisTrackNotes)
        return "This track";

    if (Sidechain::listNoteChoices != nullptr)
        for (const auto& choice : Sidechain::listNoteChoices (&resonator))
            if (choice.index == track)
                return choice.name;

    return "(gone)";
}

void ResonatorEditor::timerCallback()
{
    time += 1.0f / 30.0f;
    updateControls();
    repaint (screenArea);
    repaint (sideArea);
    repaint (presetArea);
}

void ResonatorEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = resonator.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateControls();
    repaint();
}

void ResonatorEditor::stepPreset (int direction)
{
    const auto& points = ResonatorProcessor::startingPoints();
    const auto name = resonator.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    resonator.applyStartingPoint (points[(size_t) index]);
    updateControls();
    repaint();
}

void ResonatorEditor::showNotesMenu (juce::Component* target)
{
    juce::Component::SafePointer<ResonatorEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Notes from (the MIDI track that tunes the resonator)");
    const auto current = resonator.notesTrack();
    menu.addItem ("Fixed (the notes on the knobs)", true, current == Sidechain::noNotes, [safe]
    {
        if (safe)
        {
            safe->resonator.setNotesTrack (Sidechain::noNotes);
            safe->updateControls();
        }
    });
    const auto choices = Sidechain::listNoteChoices != nullptr ? Sidechain::listNoteChoices (&resonator) : std::vector<Sidechain::Choice>();
    menu.addSeparator();

    if (choices.empty())
        menu.addItem ("(no MIDI tracks yet)", false, false, [] {});

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, choice.index == current, [safe, index = choice.index]
        {
            if (safe)
            {
                safe->resonator.setNotesTrack (index);
                safe->updateControls();
                safe->repaint();
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void ResonatorEditor::showMenu()
{
    juce::Component::SafePointer<ResonatorEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : ResonatorProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : ResonatorProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->resonator.applyStartingPoint (each);
                        safe->updateControls();
                        safe->repaint();
                    }
        });

    menu.addSectionHeader ("Mode");
    const auto which = (int) resonator.currentMode();

    for (int m = 0; m < ResonatorProcessor::numModes; ++m)
        menu.addItem (ResonatorProcessor::modeName ((Mode) m), true, m == which, [safe, m] { if (safe) safe->setValue ("mode", (float) m); });

    menu.addSeparator();
    juce::PopupMenu chords, objects, scales;

    for (int i = 0; i < ResonatorProcessor::numChords; ++i)
        chords.addItem (ResonatorProcessor::chordName (i), true, i == (int) value ("chord"), [safe, i]
        {
            if (safe)
            {
                safe->setValue ("mode", 0.0f);
                safe->setValue ("chord", (float) i);
            }
        });

    for (int i = 0; i < ResonatorProcessor::numObjects; ++i)
        objects.addItem (ResonatorProcessor::objectName ((Object) i), true, i == (int) value ("object"), [safe, i]
        {
            if (safe)
            {
                safe->setValue ("mode", 1.0f);
                safe->setValue ("object", (float) i);
            }
        });

    for (int i = 0; i < ResonatorProcessor::numScales; ++i)
        scales.addItem (ResonatorProcessor::scaleName (i), true, i == (int) value ("scale"), [safe, i]
        {
            if (safe)
            {
                safe->setValue ("mode", 2.0f);
                safe->setValue ("scale", (float) i);
            }
        });

    menu.addSubMenu ("Chord (Strings)", chords);
    menu.addSubMenu ("Object (Body)", objects);
    menu.addSubMenu ("Scale (Spectral)", scales);
    menu.addItem ("Notes from...", [safe] { if (safe) safe->showNotesMenu (safe.getComponent()); });
    menu.addItem ("Fixed notes (the knobs)", true, resonator.notesTrack() == Sidechain::noNotes, [safe]
    {
        if (safe)
        {
            safe->resonator.setNotesTrack (Sidechain::noNotes);
            safe->updateControls();
        }
    });
    menu.addItem ("Freeze (Spectral)", true, value ("freeze") > 0.5f, [safe, on = value ("freeze") > 0.5f] { if (safe) safe->setValue ("freeze", on ? 0.0f : 1.0f); });
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void ResonatorEditor::mouseMove (const juce::MouseEvent& event)
{
    juce::String tip;

    if (screenArea.contains (event.getPosition()))
        tip = "What is ringing. Right-click: all the commands";

    if (sideArea.contains (event.getPosition()))
        tip = "Fixed: the notes on the knobs. Notes: a MIDI track tunes the resonator";

    if (presetArea.contains (event.getPosition()))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    setTooltip (tip);
}

void ResonatorEditor::mouseDown (const juce::MouseEvent& event)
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
