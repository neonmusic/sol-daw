#include "PitchEditor.h"

namespace
{
    using Module = PitchProcessor::Module;
    using Wave = PitchProcessor::Wave;

    constexpr float cardWidth = 136.0f, cardHeight = 34.0f;
    constexpr float lowHz = 40.0f, highHz = 16000.0f;
}

PitchEditor::PitchEditor (PitchProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), pitch (processorToShow),
      mix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      semitones (processorToShow.parameters, "pitch", "PITCH"),
      cents (processorToShow.parameters, "cents", "FINE"),
      formant (processorToShow.parameters, "formant", "FORMANT"),
      pitchMix (processorToShow.parameters, "pitchMix", "MIX"),
      shift (processorToShow.parameters, "shift", "SHIFT"),
      shiftFine (processorToShow.parameters, "shiftFine", "FINE"),
      shiftStereo (processorToShow.parameters, "shiftStereo", "STEREO"),
      feedback (processorToShow.parameters, "feedback", "FEEDBACK"),
      shiftMix (processorToShow.parameters, "shiftMix", "MIX"),
      ringFrequency (processorToShow.parameters, "ringFrequency", "FREQ"),
      depth (processorToShow.parameters, "depth", "DEPTH"),
      balance (processorToShow.parameters, "balance", "BALANCE"),
      spread (processorToShow.parameters, "spread", "SPREAD"),
      lfoRate (processorToShow.parameters, "lfoRate", "LFO RATE"),
      lfoAmount (processorToShow.parameters, "lfoAmount", "LFO AMT"),
      ringMix (processorToShow.parameters, "ringMix", "MIX"),
      keepFormants (processorToShow.parameters, "keepFormants", "Keep formants"),
      sync (processorToShow.parameters, "sync", "Sync"),
      syncNote (processorToShow.parameters, "syncNote", "Note ")
{
    fftData.assign (2 * fftSize, 0.0f);
    shownIn.fill (-120.0f);
    shownOut.fill (-120.0f);

    for (auto* component : std::initializer_list<juce::Component*> { &mix, &output })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &semitones, &cents, &formant, &pitchMix, &shift, &shiftFine, &shiftStereo, &feedback,
                                                                     &shiftMix, &ringFrequency, &depth, &balance, &spread, &lfoRate, &lfoAmount, &ringMix,
                                                                     &keepFormants, &sync, &syncNote, &keyButton })
        addChildComponent (*component);

    mix.setTooltip ("Mix: how much of the whole Pitch. Below 100 % part of the original sound stays (it waits for the Pitch, so they stay together)");
    output.setTooltip ("Output: the final level");
    semitones.setTooltip ("Pitch: how many semitones up or down (12 = an octave)");
    cents.setTooltip ("Fine: hundredths of a semitone, for small detunes");
    formant.setTooltip ("Formant: the colour of the voice. Down = bigger and darker, up = smaller and brighter, without changing the note");
    pitchMix.setTooltip ("Pitch mix: below 100 % the original stays with the shifted one (harmonies, octave doubling)");
    keepFormants.setTooltip ("Keep formants: the voice stays natural when the note moves. Off: it moves too (the chipmunk)");
    shift.setTooltip ("Shift: how many Hz every frequency moves (up to the Range). The harmony breaks: metallic, alien");
    shiftFine.setTooltip ("Fine: a few Hz more or less, very precise");
    shiftStereo.setTooltip ("Stereo: left and right move differently: the sound opens and turns");
    feedback.setTooltip ("Feedback: what comes out goes back in and moves again: spirals and metallic tails. Protected: it never runs away");
    shiftMix.setTooltip ("Freq Shift mix: with the original it beats and turns, like a strange phaser");
    ringFrequency.setTooltip ("Freq: the oscillator that multiplies the sound. Low = tremolo and robot, high = bells and metal");
    depth.setTooltip ("Depth: from no modulation to the full ring");
    balance.setTooltip ("Balance: which new tones you hear. Both = the classic ring; Low or High = only those below or above");
    spread.setTooltip ("Spread: left and right oscillators out of step: the sound moves in the stereo");
    lfoRate.setTooltip ("LFO rate: how fast the frequency of the oscillator moves");
    lfoAmount.setTooltip ("LFO amount: how far the frequency moves (up to two octaves up and down)");
    ringMix.setTooltip ("Ring Mod mix");
    sync.setTooltip ("Sync: the oscillator goes in time with the song (choose the note next to it)");
    syncNote.setTooltip ("The note of Sync: drag up or down");

    const std::array<const char*, 3> routes { "Serial", "Parallel", "Custom" };
    const std::array<const char*, 3> routeTips { "Serial: Pitch, then Freq Shift, then Ring Mod",
                                                 "Parallel: each module works on the original sound, then they're mixed",
                                                 "Custom: you choose the order (click the symbol between two cards to swap them)" };

    for (int i = 0; i < 3; ++i)
    {
        routingButtons[(size_t) i].setButtonText (routes[(size_t) i]);
        routingButtons[(size_t) i].setTooltip (routeTips[(size_t) i]);
        routingButtons[(size_t) i].onClick = [this, i] { setValue ("routing", (float) i); };
        addAndMakeVisible (routingButtons[(size_t) i]);
    }

    const std::array<const char*, 2> modes { "Poly", "Mono" };
    const std::array<const char*, 2> modeTips { "Poly: chords, pads, whole mixes", "Mono: one voice, a bass, a solo instrument. Follows the note: very natural" };

    for (int i = 0; i < 2; ++i)
    {
        modeButtons[(size_t) i].setButtonText (modes[(size_t) i]);
        modeButtons[(size_t) i].setTooltip (modeTips[(size_t) i]);
        modeButtons[(size_t) i].onClick = [this, i] { setValue ("pitchMode", (float) i); };
        directionButtons[(size_t) i].setButtonText (i == 0 ? "Up" : "Down");
        directionButtons[(size_t) i].setTooltip (i == 0 ? "Every frequency goes up" : "Every frequency goes down");
        directionButtons[(size_t) i].onClick = [this, i] { setValue ("direction", (float) i); };
        octaveButtons[(size_t) i].setButtonText (i == 0 ? juce::String::fromUTF8 ("\xe2\x88\x92 oct") : juce::String ("+ oct"));
        octaveButtons[(size_t) i].setTooltip (i == 0 ? "An octave down" : "An octave up");
        octaveButtons[(size_t) i].onClick = [this, i] { setValue ("pitch", juce::jlimit (-24.0f, 24.0f, value ("pitch") + (i == 0 ? -12.0f : 12.0f))); };

        for (auto* button : { &modeButtons[(size_t) i], &directionButtons[(size_t) i], &octaveButtons[(size_t) i] })
            addChildComponent (*button);
    }

    const std::array<const char*, PitchShifter::numQualities> qualities { "Eco", "Std", "High", "Ultra" };

    for (int i = 0; i < PitchShifter::numQualities; ++i)
    {
        qualityButtons[(size_t) i].setButtonText (qualities[(size_t) i]);
        qualityButtons[(size_t) i].setTooltip ("Quality: higher = less grainy, a little more delay and work for the computer (Poly only)");
        qualityButtons[(size_t) i].onClick = [this, i] { setValue ("quality", (float) i); };
        addChildComponent (qualityButtons[(size_t) i]);
    }

    const std::array<const char*, PitchProcessor::numRanges> ranges { "\xc2\xb1" "50", "\xc2\xb1" "500", "\xc2\xb1" "5k" };

    for (int i = 0; i < PitchProcessor::numRanges; ++i)
    {
        rangeButtons[(size_t) i].setButtonText (juce::String::fromUTF8 (ranges[(size_t) i]));
        rangeButtons[(size_t) i].setTooltip ("Range: how far Shift goes (Hz). Small = slow, fine movements; large = sound design");
        rangeButtons[(size_t) i].onClick = [this, i] { setValue ("range", (float) i); };
        addChildComponent (rangeButtons[(size_t) i]);
    }

    const std::array<const char*, PitchProcessor::numWaves> waves { "Sine", "Tri", "Sqr", "Saw" };

    for (int i = 0; i < PitchProcessor::numWaves; ++i)
    {
        waveButtons[(size_t) i].setButtonText (waves[(size_t) i]);
        waveButtons[(size_t) i].setTooltip ("The shape of the oscillator: Sine is pure, Square and Saw add many more tones");
        waveButtons[(size_t) i].onClick = [this, i] { setValue ("wave", (float) i); };
        addChildComponent (waveButtons[(size_t) i]);
    }

    keyButton.setButtonText (juce::String::fromUTF8 ("Key \xe2\x96\xbe"));
    keyButton.setTooltip ("Key: the sound is multiplied by the oscillator or by another channel");
    keyButton.onClick = [this] { showKeyMenu(); };

    for (auto* button : allButtons())
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    select ((Module) juce::jlimit (0, PitchProcessor::numModules - 1, (int) pitch.parameters.state.getProperty ("selected", 0)));
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

PitchEditor::~PitchEditor()
{
    stopTimer();

    for (auto* button : allButtons())
        button->setLookAndFeel (nullptr);
}

std::vector<juce::Button*> PitchEditor::allButtons()
{
    std::vector<juce::Button*> buttons { &keyButton };

    for (auto* group : { &routingButtons[0], &routingButtons[1], &routingButtons[2], &modeButtons[0], &modeButtons[1], &directionButtons[0],
                         &directionButtons[1], &octaveButtons[0], &octaveButtons[1] })
        buttons.push_back (group);

    for (auto& button : qualityButtons)
        buttons.push_back (&button);

    for (auto& button : rangeButtons)
        buttons.push_back (&button);

    for (auto& button : waveButtons)
        buttons.push_back (&button);

    return buttons;
}

void PitchEditor::select (Module module)
{
    chosen = module;
    pitch.parameters.state.setProperty ("selected", (int) module, nullptr);
    const auto pitchShown = module == Module::pitch, shiftShown = module == Module::shift, ringShown = module == Module::ring;

    for (auto* component : std::initializer_list<juce::Component*> { &semitones, &cents, &formant, &pitchMix, &keepFormants, &modeButtons[0], &modeButtons[1],
                                                                     &octaveButtons[0], &octaveButtons[1] })
        component->setVisible (pitchShown);

    for (auto& button : qualityButtons)
        button.setVisible (pitchShown);

    for (auto* component : std::initializer_list<juce::Component*> { &shift, &shiftFine, &shiftStereo, &feedback, &shiftMix, &directionButtons[0], &directionButtons[1] })
        component->setVisible (shiftShown);

    for (auto& button : rangeButtons)
        button.setVisible (shiftShown);

    for (auto* component : std::initializer_list<juce::Component*> { &ringFrequency, &depth, &balance, &spread, &lfoRate, &lfoAmount, &ringMix, &sync, &syncNote, &keyButton })
        component->setVisible (ringShown);

    for (auto& button : waveButtons)
        button.setVisible (ringShown);

    updateButtons();
    repaint();
}

//==============================================================================
// Disposizione

void PitchEditor::resized()
{
    screenArea = { 12, 10, 462, 124 };
    spectrumArea = { 18, 66, 450, 62 };
    presetArea = { 484, 38, 324, 22 };
    protectArea = { 624, 68, 184, 66 };

    for (int i = 0; i < 3; ++i)
        routingButtons[(size_t) i].setBounds (484 + i * 110, 10, 104, 22);

    mix.setBounds (488, 64, 60, 76);
    output.setBounds (554, 64, 60, 76);

    const auto row = [] (std::initializer_list<juce::Component*> knobs)
    {
        auto x = 48;

        for (auto* knob : knobs)
        {
            knob->setBounds (x, 150, 60, 80);
            x += 86;
        }
    };

    row ({ &semitones, &cents, &formant, &pitchMix });
    row ({ &shift, &shiftFine, &shiftStereo, &feedback, &shiftMix });
    row ({ &ringFrequency, &depth, &balance, &spread, &lfoRate, &lfoAmount, &ringMix });

    // Pitch: Poly/Mono e Keep formants, la qualità, le ottave
    modeButtons[0].setBounds (414, 154, 50, 22);
    modeButtons[1].setBounds (468, 154, 50, 22);
    keepFormants.setBounds (526, 154, 112, 22);

    for (int i = 0; i < PitchShifter::numQualities; ++i)
        qualityButtons[(size_t) i].setBounds (470 + i * 50, 182, 46, 22);

    octaveButtons[0].setBounds (414, 208, 56, 20);
    octaveButtons[1].setBounds (474, 208, 56, 20);

    // Freq Shift: Up/Down, la portata
    directionButtons[0].setBounds (484, 154, 56, 22);
    directionButtons[1].setBounds (544, 154, 56, 22);

    for (int i = 0; i < PitchProcessor::numRanges; ++i)
        rangeButtons[(size_t) i].setBounds (526 + i * 58, 186, 54, 22);

    // Ring Mod: le forme, Key, Sync e la sua nota
    for (int i = 0; i < PitchProcessor::numWaves; ++i)
        waveButtons[(size_t) i].setBounds (640 + (i % 2) * 42, 154 + (i / 2) * 26, 40, 22);

    keyButton.setBounds (728, 154, 80, 22);
    sync.setBounds (728, 180, 80, 22);
    syncNote.setBounds (728, 206, 80, 20);
}

juce::Rectangle<float> PitchEditor::cardArea (int slot) const
{
    return { (float) screenArea.getX() + 8.0f + (float) slot * 150.0f, (float) screenArea.getY() + 18.0f, cardWidth, cardHeight };
}

juce::Rectangle<float> PitchEditor::connectorArea (int slot) const
{
    const auto card = cardArea (slot);
    return { card.getRight(), card.getY(), 14.0f, card.getHeight() };
}

bool PitchEditor::isOn (Module module) const
{
    return value (PitchProcessor::onId (module)) > 0.5f;
}

//==============================================================================
// Disegno

void PitchEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    const auto screen = screenArea.toFloat();
    FxLook::paintWell (g, screen);
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("PITCH", juce::Rectangle<float> (screen.getX() + 10.0f, screen.getY() + 2.0f, 60.0f, 14.0f), juce::Justification::centredLeft, false);

    const auto route = (int) value ("routing");
    FxLook::smallText (g, route == 0 ? "serial" : route == 1 ? "parallel: each on the original, then mixed" : "custom order: click the arrows to swap",
                       { screen.getRight() - 300.0f, screen.getY() + 2.0f, 290.0f, 14.0f }, juce::Justification::centredRight, FxLook::violet);

    const auto modules = pitch.chain();

    for (int slot = 0; slot < PitchProcessor::numModules; ++slot)
    {
        paintCard (g, slot, route == 1 ? (Module) slot : modules[(size_t) slot]);

        if (slot < PitchProcessor::numModules - 1)
            FxLook::smallText (g, route == 1 ? juce::String ("+") : juce::String::fromUTF8 (route == 2 ? "\xe2\x87\x84" : "\xe2\x86\x92"),
                               connectorArea (slot), juce::Justification::centred, route == 2 ? FxLook::text : FxLook::dim);
    }

    paintSpectrum (g);
    paintPresets (g);
    paintProtect (g);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (142, 12.0f, (float) editorWidth - 12.0f);

    // La linguetta col nome del modulo scelto, in verticale
    const auto tab = juce::Rectangle<float> (12.0f, 150.0f, 26.0f, 78.0f);
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (tab, 4.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (tab, 4.0f), juce::PathStrokeType (1.0f));
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, tab.getCentreX(), tab.getCentreY()));
        g.setColour (isOn (chosen) ? FxLook::red : FxLook::dim);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (PitchProcessor::moduleName (chosen).toUpperCase(), juce::Rectangle<float> (78.0f, 26.0f).withCentre (tab.getCentre()),
                    juce::Justification::centred, false);
    }

    if (chosen == Module::pitch)
        FxLook::smallText (g, "QUALITY", { 414.0f, 182.0f, 54.0f, 22.0f }, juce::Justification::centredLeft);

    if (chosen == Module::shift)
        FxLook::smallText (g, "RANGE", { 484.0f, 186.0f, 40.0f, 22.0f }, juce::Justification::centredLeft);
}

void PitchEditor::paintCard (juce::Graphics& g, int slot, Module module)
{
    const auto area = cardArea (slot);
    const auto on = isOn (module);
    const auto shape = FxLook::chamfered (area, 5.0f);
    g.setColour (juce::Colour (0xff0d0e12));
    g.fillPath (shape);
    g.setColour (chosen == module ? FxLook::red : FxLook::edge);
    g.strokePath (shape, juce::PathStrokeType (chosen == module ? 1.4f : 1.0f));

    const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ area.getX() + 11.0f, area.getY() + 10.0f });

    if (on)
    {
        g.setColour (FxLook::red.withAlpha (0.3f));
        g.fillEllipse (led.expanded (3.0f));
    }

    g.setColour (on ? FxLook::red : juce::Colour (0xff3a1d20));
    g.fillEllipse (led);
    g.setColour (on ? FxLook::text : FxLook::dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (PitchProcessor::moduleName (module).toUpperCase(), juce::Rectangle<float> (area.getX() + 20.0f, area.getY() + 3.0f, 110.0f, 14.0f),
                juce::Justification::centredLeft, false);
    FxLook::smallText (g, summary (module), { area.getX() + 4.0f, area.getY() + 18.0f, area.getWidth() - 8.0f, 13.0f }, juce::Justification::centred,
                       on ? FxLook::violetLight : FxLook::dim);
}

// Lo spettro prima (grigio) e dopo (viola), da 40 Hz a 16 kHz
void PitchEditor::paintSpectrum (juce::Graphics& g)
{
    const auto area = spectrumArea.toFloat();
    g.setColour (juce::Colour (0xff15171c));

    for (auto y = area.getY(); y < area.getBottom(); y += 4.0f)
        g.drawHorizontalLine ((int) y, area.getX(), area.getRight());

    const auto rate = std::max (8000.0, pitch.getSampleRate() > 0.0 ? pitch.getSampleRate() : 48000.0);
    const auto xFor = [area] (float hz) { return area.getX() + area.getWidth() * std::log (hz / lowHz) / std::log (highHz / lowHz); };
    const auto yFor = [area] (float db) { return area.getBottom() - area.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 84.0f) / 84.0f); };

    juce::Path in, out;
    out.startNewSubPath (area.getX(), area.getBottom());
    auto started = false;

    for (auto x = 0.0f; x <= area.getWidth(); x += 1.0f)
    {
        const auto hz = lowHz * std::pow (highHz / lowHz, x / area.getWidth());
        const auto bin = juce::jlimit (1, fftSize / 2 - 1, (int) (hz / rate * fftSize));
        const auto px = area.getX() + x;

        if (! started)
        {
            in.startNewSubPath (px, yFor (shownIn[(size_t) bin]));
            started = true;
        }
        else
        {
            in.lineTo (px, yFor (shownIn[(size_t) bin]));
        }

        out.lineTo (px, yFor (shownOut[(size_t) bin]));
    }

    out.lineTo (area.getRight(), area.getBottom());
    out.closeSubPath();
    g.setColour (FxLook::violet.withAlpha (0.2f));
    g.fillPath (out);
    FxLook::strokeGlowing (g, out, FxLook::violet, 1.1f);
    g.setColour (FxLook::dim.withAlpha (0.8f));
    g.strokePath (in, juce::PathStrokeType (1.0f));

    for (auto hz : { 100.0f, 1000.0f, 10000.0f })
        FxLook::smallText (g, hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                           { xFor (hz) - 12.0f, area.getBottom() - 11.0f, 24.0f, 11.0f }, juce::Justification::centred);

    FxLook::smallText (g, "in", { area.getX() + 2.0f, area.getY(), 16.0f, 11.0f });
    FxLook::smallText (g, "out", { area.getX() + 18.0f, area.getY(), 20.0f, 11.0f }, juce::Justification::centredLeft, FxLook::violet);

    if (pitch.getLatencySamples() > 0)
        FxLook::smallText (g, "latency " + juce::String (juce::roundToInt (pitch.getLatencySamples() * 1000.0 / rate)) + " ms",
                           { area.getRight() - 100.0f, area.getY(), 98.0f, 11.0f }, juce::Justification::centredRight, FxLook::magenta);
}

void PitchEditor::paintPresets (juce::Graphics& g)
{
    const auto area = presetArea.toFloat();
    g.setColour (juce::Colour (0xff0a0a0e));
    g.fillPath (FxLook::chamfered (area, 4.0f));
    g.setColour (FxLook::edge);
    g.strokePath (FxLook::chamfered (area, 4.0f), juce::PathStrokeType (1.0f));
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (15.0f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9"), area.withWidth (22.0f), juce::Justification::centred, false);
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"), area.withTrimmedLeft (area.getWidth() - 22.0f), juce::Justification::centred, false);

    const auto name = pitch.parameters.state.getProperty ("startingPoint").toString();
    g.setColour (FxLook::magenta);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase(), area.reduced (24.0f, 0.0f), juce::Justification::centred, true);
}

void PitchEditor::paintProtect (juce::Graphics& g)
{
    const auto area = protectArea.toFloat();
    FxLook::paintWell (g, area);
    FxLook::smallText (g, "PROTECT", { area.getX() + 8.0f, area.getY() + 4.0f, 80.0f, 12.0f });

    const auto light = [&g, area] (int row, float amount, const juce::String& text)
    {
        const auto y = area.getY() + 26.0f + (float) row * 20.0f;
        const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ area.getX() + 14.0f, y });

        if (amount > 0.05f)
        {
            g.setColour (FxLook::magenta.withAlpha (0.35f * amount));
            g.fillEllipse (led.expanded (3.0f));
        }

        g.setColour (amount > 0.05f ? FxLook::magenta.withAlpha (0.4f + 0.6f * amount) : juce::Colour (0xff2a1d2e));
        g.fillEllipse (led);
        FxLook::smallText (g, text, { area.getX() + 26.0f, y - 7.0f, area.getWidth() - 30.0f, 14.0f }, juce::Justification::centredLeft,
                           amount > 0.05f ? FxLook::text : FxLook::dim);
    };

    light (0, pitch.getFeedbackHeld(), "feedback held");
    light (1, pitch.getClipHeld(), "peaks rounded (no clipping)");
}

juce::String PitchEditor::summary (Module module) const
{
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto text = [this] (const char* id) { return pitch.parameters.getParameter (id)->getCurrentValueAsText(); };

    switch (module)
    {
        case Module::pitch:
        {
            auto result = text ("pitch");

            if (std::abs (value ("cents")) > 0.5f)
                result << " " << text ("cents");

            return result + dot + (value ("pitchMode") > 0.5f ? "Mono" : "Poly") + (value ("keepFormants") > 0.5f ? dot + "formants kept" : juce::String());
        }

        case Module::shift:
        {
            const auto hz = 0.5f * (pitch.shiftHz (0) + pitch.shiftHz (1));
            auto result = (hz >= 0.0f ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (std::abs (hz), std::abs (hz) < 100.0f ? 1 : 0) + " Hz";

            if (value ("feedback") > 0.005f)
                result << dot << "fb " << text ("feedback");

            return result;
        }

        case Module::ring:
        {
            const auto shape = PitchProcessor::waveName ((Wave) juce::jlimit (0, PitchProcessor::numWaves - 1, (int) value ("wave")));

            if ((int) value ("source") == 1)
                return "Key" + dot + keyName();

            return (value ("sync") > 0.5f ? "Sync " + text ("syncNote") : text ("ringFrequency")) + dot + shape;
        }
    }

    return {};
}

juce::String PitchEditor::keyName() const
{
    const auto [kind, index] = pitch.getKeySource();

    if (kind == Sidechain::Kind::none)
        return "none";

    if (Sidechain::listChoices != nullptr)
        for (const auto& choice : Sidechain::listChoices (&pitch))
            if (choice.kind == kind && choice.index == index)
                return choice.name;

    return "(gone)";
}

//==============================================================================

void PitchEditor::timerCallback()
{
    // Lo spettro di quello che entra e di quello che esce, con la finestra di Hann, che scende piano
    const auto analyse = [this] (bool input, std::array<float, fftSize / 2>& shown)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);

        for (int n = 0; n < fftSize; ++n)
        {
            const auto sample = input ? pitch.getInputSample (PitchProcessor::tapSize - fftSize + n) : pitch.getOutputSample (PitchProcessor::tapSize - fftSize + n);
            fftData[(size_t) n] = sample * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) fftSize));
        }

        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        for (int k = 0; k < fftSize / 2; ++k)
        {
            const auto db = juce::Decibels::gainToDecibels (fftData[(size_t) k] * 4.0f / (float) fftSize, -120.0f);
            shown[(size_t) k] = db > shown[(size_t) k] ? db : shown[(size_t) k] + (db - shown[(size_t) k]) * 0.25f;
        }
    };

    analyse (true, shownIn);
    analyse (false, shownOut);
    updateButtons();
    repaint();
}

void PitchEditor::updateButtons()
{
    const auto toggle = [] (auto& buttons, int which)
    {
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i].setToggleState ((int) i == which, juce::dontSendNotification);
    };

    toggle (routingButtons, (int) value ("routing"));
    toggle (modeButtons, (int) value ("pitchMode"));
    toggle (directionButtons, (int) value ("direction"));
    toggle (qualityButtons, (int) value ("quality"));
    toggle (rangeButtons, (int) value ("range"));
    toggle (waveButtons, (int) value ("source") == 1 ? -1 : (int) value ("wave"));
    keyButton.setToggleState ((int) value ("source") == 1, juce::dontSendNotification);

    for (auto& button : qualityButtons)
        button.setEnabled (value ("pitchMode") < 0.5f);
}

void PitchEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = pitch.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void PitchEditor::swap (int slot)
{
    auto modules = PitchProcessor::orderOf ((int) value ("order"));
    std::swap (modules[(size_t) slot], modules[(size_t) slot + 1]);
    setValue ("order", (float) PitchProcessor::orderFor (modules));
}

void PitchEditor::stepPreset (int direction)
{
    const auto& points = PitchProcessor::startingPoints();
    const auto name = pitch.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    pitch.applyStartingPoint (points[(size_t) index]);
    updateButtons();
    repaint();
}

void PitchEditor::showKeyMenu()
{
    juce::Component::SafePointer<PitchEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("What multiplies the sound");
    const auto fromKey = (int) value ("source") == 1;
    const auto [kind, index] = pitch.getKeySource();
    menu.addItem ("The oscillator", true, ! fromKey, [safe] { if (safe) safe->setValue ("source", 0.0f); });
    const auto choices = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&pitch) : std::vector<Sidechain::Choice>();

    if (! choices.empty())
        menu.addSeparator();

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, fromKey && choice.kind == kind && choice.index == index, [safe, choice]
        {
            if (safe)
            {
                safe->pitch.setKeySource (choice.kind, choice.index);
                safe->setValue ("source", 1.0f);
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keyButton));
}

void PitchEditor::showMenu()
{
    juce::Component::SafePointer<PitchEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : PitchProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : PitchProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->pitch.applyStartingPoint (each);
                        safe->updateButtons();
                        safe->repaint();
                    }
        });

    menu.addSectionHeader ("Modules");

    for (int i = 0; i < PitchProcessor::numModules; ++i)
    {
        const auto module = (Module) i;
        const auto on = isOn (module);
        juce::PopupMenu sub;
        sub.addItem ("Show its knobs", [safe, module] { if (safe) safe->select (module); });
        sub.addItem (on ? "Switch off" : "Switch on", [safe, module, on] { if (safe) safe->setValue (PitchProcessor::onId (module), on ? 0.0f : 1.0f); });
        menu.addSubMenu (PitchProcessor::moduleName (module) + (on ? "" : " (off)"), sub);
    }

    juce::PopupMenu routes, orders;
    const auto route = (int) value ("routing"), current = (int) value ("order");

    for (int i = 0; i < 3; ++i)
        routes.addItem (routingButtons[(size_t) i].getButtonText(), true, i == route, [safe, i] { if (safe) safe->setValue ("routing", (float) i); });

    for (int i = 0; i < PitchProcessor::numOrders; ++i)
        orders.addItem (PitchProcessor::orderName (i), true, route == 2 && i == current, [safe, i]
        {
            if (safe)
            {
                safe->setValue ("routing", 2.0f);
                safe->setValue ("order", (float) i);
            }
        });

    menu.addSubMenu ("Routing", routes);
    menu.addSubMenu ("Custom order", orders);

    juce::PopupMenu pitchMenu, shiftMenu, ringMenu;
    pitchMenu.addItem ("Poly", true, value ("pitchMode") < 0.5f, [safe] { if (safe) safe->setValue ("pitchMode", 0.0f); });
    pitchMenu.addItem ("Mono", true, value ("pitchMode") > 0.5f, [safe] { if (safe) safe->setValue ("pitchMode", 1.0f); });
    pitchMenu.addItem ("Keep formants", true, value ("keepFormants") > 0.5f, [safe, keep = value ("keepFormants") > 0.5f] { if (safe) safe->setValue ("keepFormants", keep ? 0.0f : 1.0f); });
    pitchMenu.addSeparator();

    for (int i = 0; i < PitchShifter::numQualities; ++i)
        pitchMenu.addItem ("Quality: " + pitch.parameters.getParameter ("quality")->getText ((float) i / (float) (PitchShifter::numQualities - 1), 0),
                           true, (int) value ("quality") == i, [safe, i] { if (safe) safe->setValue ("quality", (float) i); });

    pitchMenu.addSeparator();
    pitchMenu.addItem ("An octave up", [safe] { if (safe) safe->setValue ("pitch", juce::jlimit (-24.0f, 24.0f, safe->value ("pitch") + 12.0f)); });
    pitchMenu.addItem ("An octave down", [safe] { if (safe) safe->setValue ("pitch", juce::jlimit (-24.0f, 24.0f, safe->value ("pitch") - 12.0f)); });
    pitchMenu.addItem ("Pitch back to 0", [safe] { if (safe) { safe->setValue ("pitch", 0.0f); safe->setValue ("cents", 0.0f); } });

    shiftMenu.addItem ("Up", true, value ("direction") < 0.5f, [safe] { if (safe) safe->setValue ("direction", 0.0f); });
    shiftMenu.addItem ("Down", true, value ("direction") > 0.5f, [safe] { if (safe) safe->setValue ("direction", 1.0f); });
    shiftMenu.addSeparator();

    for (int i = 0; i < PitchProcessor::numRanges; ++i)
        shiftMenu.addItem ("Range: " + rangeButtons[(size_t) i].getButtonText() + " Hz", true, (int) value ("range") == i, [safe, i] { if (safe) safe->setValue ("range", (float) i); });

    shiftMenu.addItem ("Feedback off", [safe] { if (safe) safe->setValue ("feedback", 0.0f); });

    for (int i = 0; i < PitchProcessor::numWaves; ++i)
        ringMenu.addItem (PitchProcessor::waveName ((Wave) i), true, (int) value ("source") == 0 && (int) value ("wave") == i, [safe, i]
        {
            if (safe)
            {
                safe->setValue ("wave", (float) i);
                safe->setValue ("source", 0.0f);
            }
        });

    ringMenu.addItem ("Sync to the song", true, value ("sync") > 0.5f, [safe, on = value ("sync") > 0.5f] { if (safe) safe->setValue ("sync", on ? 0.0f : 1.0f); });
    ringMenu.addItem ("Key: another channel...", [safe] { if (safe) safe->showKeyMenu(); });

    menu.addSubMenu ("Pitch", pitchMenu);
    menu.addSubMenu ("Freq Shift", shiftMenu);
    menu.addSubMenu ("Ring Mod", ringMenu);
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void PitchEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto at = event.position;
    juce::String tip;
    const auto route = (int) value ("routing");

    for (int slot = 0; slot < PitchProcessor::numModules; ++slot)
    {
        if (cardArea (slot).contains (at))
            tip = juce::Rectangle<float> (cardArea (slot).getX(), cardArea (slot).getY(), 22.0f, 20.0f).contains (at)
                      ? juce::String ("The light switches the module on or off")
                      : juce::String ("Click: its knobs below. Right-click: all the commands");

        if (slot < PitchProcessor::numModules - 1 && route == 2 && connectorArea (slot).contains (at))
            tip = "Swap these two modules";
    }

    if (spectrumArea.contains (at.toInt()))
        tip = "The spectrum: grey is what comes in, violet what comes out. Pitch spreads the harmonics in proportion, Freq Shift moves them all by the same Hz";

    if (presetArea.toFloat().contains (at))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    if (protectArea.toFloat().contains (at))
        tip = "Protect: lights up when the Feedback is held back or a peak is rounded, so nothing runs away or clips";

    setTooltip (tip);
}

void PitchEditor::mouseDown (const juce::MouseEvent& event)
{
    const auto at = event.position;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    const auto route = (int) value ("routing");
    const auto modules = pitch.chain();

    for (int slot = 0; slot < PitchProcessor::numModules; ++slot)
    {
        if (route == 2 && slot < PitchProcessor::numModules - 1 && connectorArea (slot).contains (at))
        {
            swap (slot);
            return;
        }

        if (cardArea (slot).contains (at))
        {
            const auto module = route == 1 ? (Module) slot : modules[(size_t) slot];

            if (juce::Rectangle<float> (cardArea (slot).getX(), cardArea (slot).getY(), 22.0f, 20.0f).contains (at))
                setValue (PitchProcessor::onId (module), isOn (module) ? 0.0f : 1.0f);

            select (module);
            return;
        }
    }

    const auto presets = presetArea.toFloat();

    if (presets.contains (at))
    {
        if (at.x < presets.getX() + 24.0f)
            stepPreset (-1);
        else if (at.x > presets.getRight() - 24.0f)
            stepPreset (1);
        else
            showMenu();
    }
}
