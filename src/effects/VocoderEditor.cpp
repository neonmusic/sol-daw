#include "VocoderEditor.h"

namespace
{
    using Node = VocoderEditor::Node;
    using Source = VocoderProcessor::Source;
    using Algorithm = VocoderProcessor::Algorithm;
}

VocoderEditor::VocoderEditor (VocoderProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), vocoder (processorToShow),
      modGain (processorToShow.parameters, "modGain", "GAIN"),
      modLowCut (processorToShow.parameters, "modLowCut", "LOW CUT"),
      droneNote (processorToShow.parameters, "droneNote", "DRONE NOTE"),
      wave1 (processorToShow.parameters, "wave1", "OSC 1"),
      wave2 (processorToShow.parameters, "wave2", "OSC 2"),
      tune2 (processorToShow.parameters, "tune2", "TUNE 2"),
      oscMix (processorToShow.parameters, "oscMix", "OSC MIX"),
      unison (processorToShow.parameters, "unison", "UNISON"),
      detune (processorToShow.parameters, "detune", "DETUNE"),
      cutoff (processorToShow.parameters, "cutoff", "CUTOFF"),
      resonance (processorToShow.parameters, "resonance", "RESO"),
      synthAttack (processorToShow.parameters, "synthAttack", "ATTACK"),
      synthDecay (processorToShow.parameters, "synthDecay", "DECAY"),
      synthSustain (processorToShow.parameters, "synthSustain", "SUSTAIN"),
      synthRelease (processorToShow.parameters, "synthRelease", "RELEASE"),
      glide (processorToShow.parameters, "glide", "GLIDE"),
      formant (processorToShow.parameters, "formant", "FORMANT"),
      attack (processorToShow.parameters, "attack", "ATTACK"),
      release (processorToShow.parameters, "release", "RELEASE"),
      mix (processorToShow.parameters, "mix", "MIX"),
      bands (processorToShow.parameters, "bands", "BANDS"),
      sens (processorToShow.parameters, "sens", "SENS"),
      response (processorToShow.parameters, "response", "RESPONSE"),
      unvoiced (processorToShow.parameters, "unvoiced", "UNVOICED"),
      hfThru (processorToShow.parameters, "hfThru", "HF THRU"),
      stereo (processorToShow.parameters, "stereo", "STEREO"),
      bright (processorToShow.parameters, "bright", "BRIGHT"),
      nasal (processorToShow.parameters, "nasal", "NASAL"),
      breath (processorToShow.parameters, "breath", "BREATH"),
      robot (processorToShow.parameters, "robot", "ROBOT"),
      choir (processorToShow.parameters, "choir", "CHOIR"),
      pitch (processorToShow.parameters, "pitch", "PITCH"),
      chorus (processorToShow.parameters, "chorus", "CHORUS"),
      reverb (processorToShow.parameters, "reverb", "REVERB"),
      roomSize (processorToShow.parameters, "roomSize", "SIZE"),
      width (processorToShow.parameters, "width", "WIDTH"),
      outMix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      drone (processorToShow.parameters, "drone", "Drone"),
      freeze (processorToShow.parameters, "freeze", "Freeze")
{
    // Tutti i comandi di tutti i blocchi (il synth ha due pagine); si vedono quelli del blocco scelto
    for (auto page : { true, false })
    {
        filterPage = page;

        for (int n = 0; n < numNodes; ++n)
            for (auto* component : controlsOf ((Node) n))
                if (component->getParentComponent() == nullptr)
                    addChildComponent (component);
    }

    modGain.setTooltip ("Gain: how loud the voice goes into the vocoder");
    modLowCut.setTooltip ("Low cut: takes the rumble out of the voice");
    droneNote.setTooltip ("Drone note: the note the synth holds when no notes arrive");
    drone.setTooltip ("Drone: without notes the synth holds a note, so you hear the vocoder straight away");
    wave1.setTooltip ("Osc 1: Saw (bright, the classic), Square, Pulse, Sine, Noise (whisper)");
    wave2.setTooltip ("Osc 2: the second oscillator");
    tune2.setTooltip ("Tune 2: the second oscillator, in semitones (12 = an octave)");
    oscMix.setTooltip ("Osc mix: from only Osc 1 to only Osc 2");
    unison.setTooltip ("Unison: how many voices per oscillator (wider and thicker)");
    detune.setTooltip ("Detune: how far apart the Unison voices are");
    cutoff.setTooltip ("Cutoff: the synth's low pass filter");
    resonance.setTooltip ("Reso: the peak of the filter");
    glide.setTooltip ("Glide: in Mono, the note slides to the next one");
    formant.setTooltip ("Formant: the voice gets smaller (up) or bigger (down), without changing the notes");
    attack.setTooltip ("Attack: how quickly the bands follow the voice (short = crisp consonants)");
    release.setTooltip ("Release: how quickly the bands let go (long = smooth, short = choppy)");
    mix.setTooltip ("Mix: the vocoder with the original sound of the track");
    outMix.setTooltip ("Mix: the vocoder with the original sound of the track");
    bands.setTooltip ("Bands: how many (8 = rough and robotic, 32 = clear and detailed)");
    sens.setTooltip ("Sens: below this level a band stays quiet (less noise between the words)");
    response.setTooltip ("Response: wide, soft bands (left) or narrow, sharp ones (right)");
    unvoiced.setTooltip ("Unvoiced: on S, F, T the carrier becomes noise, so they're understood");
    hfThru.setTooltip ("HF thru: the very top of the voice passes straight through: brighter, clearer");
    stereo.setTooltip ("Stereo: the bands go left and right");
    bright.setTooltip ("Bright: more presence and air");
    nasal.setTooltip ("Nasal: a voice through the nose");
    breath.setTooltip ("Breath: the breath of the voice, a soft noise that follows it");
    robot.setTooltip ("Robot: the bands move in steps, like a machine");
    choir.setTooltip ("Choir: many voices, every band breathes on its own");
    freeze.setTooltip ("Freeze: the bands stop where they are: a held vowel, a texture");
    pitch.setTooltip ("Pitch: moves the synth (so the processed voice) up or down, in semitones");
    chorus.setTooltip ("Chorus: light, wide");
    reverb.setTooltip ("Reverb: light");
    roomSize.setTooltip ("Size: how big the room is");
    width.setTooltip ("Width: 0 % mono, 100 % as it is, 200 % wider");
    output.setTooltip ("Output: the final level");

    modulatorButtons[0].setButtonText ("This track");
    modulatorButtons[0].setTooltip ("The voice is the sound of this track");
    modulatorButtons[0].onClick = [this] { setValue ("modulator", 0.0f); };
    modulatorButtons[1].setButtonText (juce::String::fromUTF8 ("Key \xe2\x96\xbe"));
    modulatorButtons[1].setTooltip ("The voice comes from another track, group or return");
    modulatorButtons[1].onClick = [this] { showKeyMenu (&modulatorButtons[1]); setValue ("modulator", 1.0f); };

    carrierButtons[0].setButtonText ("Synth");
    carrierButtons[0].setTooltip ("The carrier is the vocoder's synth, played by the notes (or Drone)");
    carrierButtons[0].onClick = [this] { setValue ("carrier", 0.0f); };
    carrierButtons[1].setButtonText ("Track");
    carrierButtons[1].setTooltip ("The carrier is the sound of this track (the voice comes from Key)");
    carrierButtons[1].onClick = [this] { setValue ("carrier", 1.0f); setValue ("modulator", 1.0f); };
    carrierButtons[2].setButtonText (juce::String::fromUTF8 ("Key \xe2\x96\xbe"));
    carrierButtons[2].setTooltip ("The carrier is another track, group or return (a pad, a synth)");
    carrierButtons[2].onClick = [this] { showKeyMenu (&carrierButtons[2]); setValue ("carrier", 2.0f); setValue ("modulator", 0.0f); };

    pageButtons[0].setButtonText ("Osc");
    pageButtons[1].setButtonText (juce::String::fromUTF8 ("Filter \xc2\xb7 Env"));

    for (int i = 0; i < 2; ++i)
    {
        pageButtons[(size_t) i].onClick = [this, i] { filterPage = i == 1; select (Node::synth); };
        modeButtons[(size_t) i].setButtonText (i == 0 ? "Poly" : "Mono");
        modeButtons[(size_t) i].setTooltip (i == 0 ? "Poly: chords" : "Mono: one note at a time, with Glide");
        modeButtons[(size_t) i].onClick = [this, i] { setValue ("voiceMode", (float) i); };
    }

    const std::array<const char*, 3> sizes { "Small", "Normal", "Large" };

    for (int i = 0; i < 3; ++i)
    {
        sizeButtons[(size_t) i].setButtonText (sizes[(size_t) i]);
        sizeButtons[(size_t) i].setTooltip ("Vocal size: a smaller or bigger voice");
        sizeButtons[(size_t) i].onClick = [this, i] { setValue ("size", (float) i); };
    }

    const std::array<const char*, VocoderProcessor::numAlgorithms> tips {
        "Classic: the traditional vocoder, clear", "Smooth: wide, soft bands, less metallic", "Vintage: softer bands, a little saturation, analog",
        "Robotic: the bands move in steps, a clean robot", "Choir: every band breathes on its own, the synth multiplies",
        "Spectral: works on the whole spectrum, the clearest (about 21 ms of delay, compensated)", "Creative: bands upside down and dragged, sound design" };

    for (int i = 0; i < VocoderProcessor::numAlgorithms; ++i)
    {
        algorithmButtons[(size_t) i].setButtonText (VocoderProcessor::algorithmName ((Algorithm) i));
        algorithmButtons[(size_t) i].setTooltip (tips[(size_t) i]);
        algorithmButtons[(size_t) i].onClick = [this, i] { setValue ("algorithm", (float) i); };
    }

    notesButton.setTooltip ("Notes from: the MIDI track whose notes play the synth (arm it to play live)");
    notesButton.onClick = [this] { showNotesMenu (&notesButton); };

    for (auto* button : allButtons())
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    select ((Node) juce::jlimit (0, numNodes - 1, (int) vocoder.parameters.state.getProperty ("selected", (int) Node::vocoder)));
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

VocoderEditor::~VocoderEditor()
{
    stopTimer();

    for (auto* button : allButtons())
        button->setLookAndFeel (nullptr);
}

std::vector<juce::Button*> VocoderEditor::allButtons()
{
    std::vector<juce::Button*> buttons { &notesButton };

    for (auto* group : { &modulatorButtons[0], &modulatorButtons[1], &carrierButtons[0], &carrierButtons[1], &carrierButtons[2], &pageButtons[0],
                         &pageButtons[1], &modeButtons[0], &modeButtons[1], &sizeButtons[0], &sizeButtons[1], &sizeButtons[2] })
        buttons.push_back (group);

    for (auto& button : algorithmButtons)
        buttons.push_back (&button);

    return buttons;
}

std::vector<juce::Component*> VocoderEditor::controlsOf (Node node)
{
    switch (node)
    {
        case Node::modulator:   return { &modulatorButtons[0], &modulatorButtons[1], &modGain, &modLowCut };
        case Node::notes:       return { &notesButton, &drone, &droneNote };
        case Node::bands:       return { &bands, &sens, &response, &unvoiced, &hfThru, &stereo };
        case Node::character:   return { &sizeButtons[0], &sizeButtons[1], &sizeButtons[2], &bright, &nasal, &breath, &robot, &choir };
        case Node::freezePitch: return { &freeze, &pitch };
        case Node::fx:          return { &chorus, &reverb, &roomSize };
        case Node::out:         return { &width, &outMix, &output };

        case Node::vocoder:
        {
            std::vector<juce::Component*> list { &formant, &attack, &release, &mix };

            for (auto& button : algorithmButtons)
                list.push_back (&button);

            return list;
        }

        case Node::synth:
        {
            std::vector<juce::Component*> list { &carrierButtons[0], &carrierButtons[1], &carrierButtons[2], &pageButtons[0], &pageButtons[1],
                                                 &modeButtons[0], &modeButtons[1] };

            if (filterPage)
                list.insert (list.end(), { &cutoff, &resonance, &synthAttack, &synthDecay, &synthSustain, &synthRelease, &glide });
            else
                list.insert (list.end(), { &wave1, &wave2, &tune2, &oscMix, &unison, &detune });

            return list;
        }
    }

    return {};
}

void VocoderEditor::select (Node node)
{
    chosen = node;
    vocoder.parameters.state.setProperty ("selected", (int) node, nullptr);

    for (auto* child : getChildren())
        child->setVisible (false);

    for (auto* component : controlsOf (node))
        component->setVisible (true);

    updateButtons();
    repaint();
}

//==============================================================================
// Disposizione

juce::Rectangle<float> VocoderEditor::nodeArea (Node node)
{
    switch (node)
    {
        case Node::modulator:   return { 22.0f, 24.0f, 112.0f, 40.0f };
        case Node::notes:       return { 22.0f, 84.0f, 112.0f, 40.0f };
        case Node::bands:       return { 152.0f, 24.0f, 112.0f, 40.0f };
        case Node::synth:       return { 152.0f, 84.0f, 112.0f, 40.0f };
        case Node::vocoder:     return { 284.0f, 22.0f, 196.0f, 104.0f };
        case Node::character:   return { 500.0f, 24.0f, 112.0f, 40.0f };
        case Node::freezePitch: return { 500.0f, 84.0f, 112.0f, 40.0f };
        case Node::fx:          return { 632.0f, 24.0f, 96.0f, 40.0f };
        case Node::out:         return { 632.0f, 84.0f, 96.0f, 40.0f };
    }

    return {};
}

juce::String VocoderEditor::nodeName (Node node)
{
    static const std::array<const char*, numNodes> names { "MODULATOR", "NOTES", "BANDS", "SYNTH", "VOCODER", "CHARACTER",
                                                           "FREEZE \xc2\xb7 PITCH", "FX", "OUT" };
    return juce::String::fromUTF8 (names[(size_t) node]);
}

bool VocoderEditor::hasLight (Node node)
{
    return node == Node::character || node == Node::freezePitch || node == Node::fx;
}

juce::String VocoderEditor::lightId (Node node) const
{
    return node == Node::character ? "characterOn" : node == Node::freezePitch ? "freeze" : "fxOn";
}

void VocoderEditor::resized()
{
    screenArea = { 12, 10, 796, 124 };
    presetArea = { 520, 10, 210, 13 };

    const auto row = [] (std::initializer_list<juce::Component*> knobs, int x)
    {
        for (auto* knob : knobs)
        {
            knob->setBounds (x, 150, 60, 80);
            x += 84;
        }
    };

    // MODULATOR
    modulatorButtons[0].setBounds (48, 160, 84, 22);
    modulatorButtons[1].setBounds (48, 188, 84, 22);
    row ({ &modGain, &modLowCut }, 150);

    // NOTES
    notesButton.setBounds (48, 160, 170, 22);
    drone.setBounds (48, 188, 80, 22);
    row ({ &droneNote }, 236);

    // SYNTH: il carrier, le due pagine, Poly/Mono; le manopole della pagina
    for (int i = 0; i < 3; ++i)
        carrierButtons[(size_t) i].setBounds (46 + i * 54, 154, 52, 22);

    pageButtons[0].setBounds (46, 180, 52, 22);
    pageButtons[1].setBounds (100, 180, 106, 22);
    modeButtons[0].setBounds (46, 206, 52, 20);
    modeButtons[1].setBounds (100, 206, 52, 20);
    row ({ &wave1, &wave2, &tune2, &oscMix, &unison, &detune }, 220);
    row ({ &cutoff, &resonance, &synthAttack, &synthDecay, &synthSustain, &synthRelease, &glide }, 220);

    // BANDS
    row ({ &bands, &sens, &response, &unvoiced, &hfThru, &stereo }, 48);

    // VOCODER: gli algoritmi, poi le manopole di base
    for (int i = 0; i < VocoderProcessor::numAlgorithms; ++i)
        algorithmButtons[(size_t) i].setBounds (46 + (i % 4) * 76, 166 + (i / 4) * 30, 72, 24);

    row ({ &formant, &attack, &release, &mix }, 380);

    // CHARACTER
    for (int i = 0; i < 3; ++i)
        sizeButtons[(size_t) i].setBounds (46 + i * 64, 176, 60, 24);

    row ({ &bright, &nasal, &breath, &robot, &choir }, 250);

    // FREEZE · PITCH, FX, OUT
    freeze.setBounds (48, 172, 110, 30);
    row ({ &pitch }, 180);
    row ({ &chorus, &reverb, &roomSize }, 48);
    row ({ &width, &outMix, &output }, 48);
}

//==============================================================================
// Disegno

void VocoderEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());
    FxLook::paintWell (g, screenArea.toFloat());

    // Le righe orizzontali, come un vecchio schermo
    g.setColour (juce::Colour (0xff111318));

    for (auto y = (float) screenArea.getY() + 3.0f; y < (float) screenArea.getBottom(); y += 4.0f)
        g.drawHorizontalLine ((int) y, (float) screenArea.getX() + 2.0f, (float) screenArea.getRight() - 2.0f);

    // I fili: la voce entra dall'alto, il carrier dal basso, poi verso OUT
    const auto voiceOn = vocoder.getModulatorLevel() > 0.001f;
    const auto synthOn = vocoder.carrierSource() == Source::synth;
    paintWire (g, { { 134.0f, 44.0f }, { 284.0f, 44.0f } }, voiceOn);
    paintWire (g, { { 134.0f, 104.0f }, { 152.0f, 104.0f } }, synthOn);
    paintWire (g, { { 264.0f, 104.0f }, { 284.0f, 104.0f } }, true);
    paintWire (g, { { 208.0f, 64.0f }, { 208.0f, 74.0f }, { 284.0f, 74.0f } }, false);
    paintWire (g, { { 480.0f, 74.0f }, { 490.0f, 74.0f }, { 490.0f, 44.0f }, { 500.0f, 44.0f } }, true);
    paintWire (g, { { 556.0f, 64.0f }, { 556.0f, 84.0f } }, true);
    paintWire (g, { { 612.0f, 104.0f }, { 622.0f, 104.0f }, { 622.0f, 44.0f }, { 632.0f, 44.0f } }, true);
    paintWire (g, { { 680.0f, 64.0f }, { 680.0f, 84.0f } }, true);
    paintWire (g, { { 728.0f, 104.0f }, { 744.0f, 104.0f } }, true);


    for (int n = 0; n < numNodes; ++n)
        if ((Node) n != Node::vocoder)
            paintNode (g, (Node) n);

    paintVocoder (g);

    // I livelli a destra: la voce, il carrier, quello che esce
    const auto meter = [&g] (float x, float level, juce::Colour colour, const juce::String& name)
    {
        const auto area = juce::Rectangle<float> (x, 26.0f, 8.0f, 84.0f);
        g.setColour (juce::Colour (0xff050608));
        g.fillRect (area);
        const auto height = area.getHeight() * juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -100.0f) + 48.0f) / 48.0f);
        g.setColour (colour);
        g.fillRect (area.withTop (area.getBottom() - height));
        FxLook::smallText (g, name, { x - 8.0f, 112.0f, 24.0f, 11.0f }, juce::Justification::centred);
    };

    meter (752.0f, vocoder.getModulatorLevel(), FxLook::dim, "V");
    meter (770.0f, vocoder.getCarrierLevel(), FxLook::violetDark, "C");
    meter (788.0f, vocoder.getOutputLevel(), FxLook::violet, "OUT");

    // I punti di partenza, in alto
    const auto name = vocoder.parameters.state.getProperty ("startingPoint").toString();
    FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x80\xb9  ") + (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase())
                              + juce::String::fromUTF8 ("  \xe2\x80\xba"),
                       presetArea.toFloat(), juce::Justification::centred, FxLook::magenta);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (142, 12.0f, (float) editorWidth - 12.0f);

    // La linguetta col nome del blocco scelto, in verticale
    const auto tab = juce::Rectangle<float> (12.0f, 150.0f, 26.0f, 78.0f);
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (tab, 4.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (tab, 4.0f), juce::PathStrokeType (1.0f));
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, tab.getCentreX(), tab.getCentreY()));
        g.setColour (FxLook::red);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (nodeName (chosen).upToFirstOccurrenceOf (" ", false, false), juce::Rectangle<float> (78.0f, 26.0f).withCentre (tab.getCentre()),
                    juce::Justification::centred, false);
    }

    if (chosen == Node::vocoder)
        FxLook::smallText (g, "ALGORITHM", { 46.0f, 150.0f, 300.0f, 14.0f }, juce::Justification::centred);

    if (chosen == Node::character)
        FxLook::smallText (g, "VOCAL SIZE", { 46.0f, 158.0f, 188.0f, 14.0f }, juce::Justification::centred);

    if (chosen == Node::synth && vocoder.carrierSource() != Source::synth)
        FxLook::smallText (g, "the carrier is not the synth: these knobs wait", { 220.0f, 230.0f - 8.0f, 500.0f, 10.0f }, juce::Justification::centredLeft);
}

void VocoderEditor::paintWire (juce::Graphics& g, std::initializer_list<juce::Point<float>> points, bool active)
{
    juce::Path wire;
    std::vector<juce::Point<float>> list (points);
    wire.startNewSubPath (list.front());

    for (size_t i = 1; i < list.size(); ++i)
        wire.lineTo (list[i]);

    g.setColour (active ? FxLook::violet.withAlpha (0.5f) : FxLook::dim.withAlpha (0.3f));
    g.strokePath (wire, juce::PathStrokeType (1.4f));

    if (! active)
        return;

    // Due puntini che scorrono lungo il filo
    const auto length = wire.getLength();

    for (int k = 0; k < 2; ++k)
    {
        const auto at = std::fmod (time * 60.0f + (float) k * length * 0.5f, length);
        const auto point = wire.getPointAlongPath (at);
        g.setColour (FxLook::violetLight.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (point));
        g.setColour (FxLook::violetLight);
        g.fillEllipse (juce::Rectangle<float> (3.5f, 3.5f).withCentre (point));
    }
}

void VocoderEditor::paintNode (juce::Graphics& g, Node node)
{
    const auto area = nodeArea (node);
    const auto shape = FxLook::chamfered (area, 6.0f);
    g.setColour (juce::Colour (0xff0d0e12));
    g.fillPath (shape);
    g.setColour (chosen == node ? FxLook::red : FxLook::edge);
    g.strokePath (shape, juce::PathStrokeType (chosen == node ? 1.4f : 1.0f));

    auto x = area.getX() + 8.0f;

    if (hasLight (node))
    {
        const auto on = value (lightId (node)) > 0.5f;
        const auto led = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ area.getX() + 11.0f, area.getY() + 10.0f });

        if (on)
        {
            g.setColour (FxLook::red.withAlpha (0.3f));
            g.fillEllipse (led.expanded (3.0f));
        }

        g.setColour (on ? FxLook::red : juce::Colour (0xff3a1d20));
        g.fillEllipse (led);
        x += 10.0f;
    }

    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText (nodeName (node), juce::Rectangle<float> (x, area.getY() + 3.0f, area.getRight() - x - 4.0f, 14.0f), juce::Justification::centredLeft, true);
    FxLook::smallText (g, summary (node), { area.getX() + 4.0f, area.getBottom() - 16.0f, area.getWidth() - 8.0f, 13.0f }, juce::Justification::centred,
                       FxLook::violetLight);

    // MODULATOR: il livello della voce, una riga sotto il nome
    if (node == Node::modulator)
    {
        const auto level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (vocoder.getModulatorLevel(), -100.0f) + 48.0f) / 48.0f);
        g.setColour (FxLook::violet.withAlpha (0.7f));
        g.fillRect (area.getX() + 8.0f, area.getY() + 19.0f, (area.getWidth() - 16.0f) * level, 2.0f);
    }

    // SYNTH: le note che suonano, come tasti accesi
    if (node == Node::synth)
    {
        const auto& synth = vocoder.getSynth();
        const auto keys = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 18.0f, area.getWidth() - 16.0f, 4.0f);

        for (int note = 36; note < 96; ++note)
            if (synth.isHeld (note) || (synth.isDroning() && note == juce::roundToInt (value ("droneNote"))))
            {
                g.setColour (FxLook::magenta);
                g.fillRect (keys.getX() + keys.getWidth() * (float) (note - 36) / 60.0f, keys.getY(), 2.0f, keys.getHeight());
            }
    }
}

void VocoderEditor::paintVocoder (juce::Graphics& g)
{
    const auto area = nodeArea (Node::vocoder);
    const auto shape = FxLook::chamfered (area, 8.0f);
    g.setColour (juce::Colour (0xff0d0e12));
    g.fillPath (shape);
    g.setColour (chosen == Node::vocoder ? FxLook::red : FxLook::edge);
    g.strokePath (shape, juce::PathStrokeType (chosen == Node::vocoder ? 1.4f : 1.0f));

    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("VOCODER", juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 3.0f, 80.0f, 14.0f), juce::Justification::centredLeft, false);

    const auto which = (Algorithm) juce::jlimit (0, VocoderProcessor::numAlgorithms - 1, (int) value ("algorithm"));
    g.setColour (FxLook::magenta);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9   ") + VocoderProcessor::algorithmName (which).toUpperCase() + juce::String::fromUTF8 ("   \xe2\x80\xba"),
                juce::Rectangle<float> (area.getX(), area.getY() + 18.0f, area.getWidth(), 16.0f), juce::Justification::centred, false);

    // Le bande, con la loro cima che brilla
    const auto count = vocoder.getNumBands();
    const auto plot = juce::Rectangle<float> (area.getX() + 12.0f, area.getY() + 40.0f, area.getWidth() - 24.0f, 46.0f);
    const auto step = plot.getWidth() / (float) count;

    for (int b = 0; b < count; ++b)
    {
        const auto level = vocoder.getBandLevel (b);
        const auto height = plot.getHeight() * level;
        const auto bar = juce::Rectangle<float> (plot.getX() + (float) b * step + step * 0.15f, plot.getBottom() - height, step * 0.7f, height);
        g.setColour (FxLook::violet.withAlpha (0.35f + 0.6f * level));
        g.fillRect (bar);
        g.setColour (FxLook::magenta);
        g.fillRect (bar.withHeight (1.5f));
    }

    const auto frozen = value ("freeze") > 0.5f;
    const auto shift = value ("formant");
    FxLook::smallText (g, (frozen ? juce::String ("FROZEN") : "formant " + juce::String (shift > 0.05f ? "+" : "") + juce::String (shift, 1) + " st")
                              + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (count) + " bands"
                              + (vocoder.getUnvoiced() > 0.3f ? juce::String::fromUTF8 (" \xc2\xb7 S") : juce::String()),
                       { area.getX(), area.getBottom() - 15.0f, area.getWidth(), 12.0f }, juce::Justification::centred,
                       frozen ? FxLook::magenta : FxLook::dim);
}

juce::String VocoderEditor::summary (Node node) const
{
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto text = [this] (const char* id) { return vocoder.parameters.getParameter (id)->getCurrentValueAsText(); };

    switch (node)
    {
        case Node::modulator: return vocoder.modulatorSource() == Source::key ? "Key: " + keyName() : juce::String ("This track");
        case Node::notes:     return value ("drone") > 0.5f ? notesName() + dot + "Drone " + text ("droneNote") : notesName();
        case Node::bands:     return text ("bands") + " bands" + dot + "Sens " + juce::String (juce::roundToInt (value ("sens")));

        case Node::synth:
            if (vocoder.carrierSource() == Source::thisTrack)
                return "This track";

            if (vocoder.carrierSource() == Source::key)
                return "Key: " + keyName();

            return text ("wave1") + " + " + text ("wave2") + dot + text ("voiceMode");

        case Node::character:   return text ("size") + dot + "Bright " + juce::String (juce::roundToInt (value ("bright") * 100.0f));
        case Node::freezePitch: return (value ("freeze") > 0.5f ? juce::String ("Frozen") : juce::String ("Pitch ") + text ("pitch"));
        case Node::fx:          return value ("fxOn") > 0.5f ? juce::String ("Chorus") + dot + "Verb" : juce::String ("off");
        case Node::out:         return "Mix " + text ("mix");
        case Node::vocoder:     break;
    }

    return {};
}

juce::String VocoderEditor::keyName() const
{
    const auto [kind, index] = vocoder.getKeySource();

    if (kind == Sidechain::Kind::none)
        return "none";

    if (Sidechain::listChoices != nullptr)
        for (const auto& choice : Sidechain::listChoices (&vocoder))
            if (choice.kind == kind && choice.index == index)
                return choice.name;

    return "(gone)";
}

juce::String VocoderEditor::notesName() const
{
    const auto track = vocoder.notesTrack();

    if (track == Sidechain::noNotes)
        return "no notes";

    if (track == Sidechain::thisTrackNotes)
        return "This track";

    if (Sidechain::listNoteChoices != nullptr)
        for (const auto& choice : Sidechain::listNoteChoices (&vocoder))
            if (choice.index == track)
                return choice.name;

    return "(gone)";
}

//==============================================================================

void VocoderEditor::timerCallback()
{
    time += 1.0f / 30.0f;
    updateButtons();
    repaint();
}

void VocoderEditor::updateButtons()
{
    const auto toggle = [] (auto& buttons, int which)
    {
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i].setToggleState ((int) i == which, juce::dontSendNotification);
    };

    toggle (modulatorButtons, vocoder.modulatorSource() == Source::key ? 1 : 0);
    const auto sound = vocoder.carrierSource();
    toggle (carrierButtons, sound == Source::synth ? 0 : sound == Source::thisTrack ? 1 : 2);
    toggle (pageButtons, filterPage ? 1 : 0);
    toggle (modeButtons, (int) value ("voiceMode"));
    toggle (sizeButtons, (int) value ("size"));
    toggle (algorithmButtons, (int) value ("algorithm"));
    notesButton.setButtonText ("Notes: " + notesName() + juce::String::fromUTF8 (" \xe2\x96\xbe"));
}

void VocoderEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = vocoder.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void VocoderEditor::stepPreset (int direction)
{
    const auto& points = VocoderProcessor::startingPoints();
    const auto name = vocoder.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    vocoder.applyStartingPoint (points[(size_t) index]);
    updateButtons();
    repaint();
}

void VocoderEditor::stepAlgorithm (int direction)
{
    const auto now = (int) value ("algorithm");
    setValue ("algorithm", (float) ((now + direction + VocoderProcessor::numAlgorithms) % VocoderProcessor::numAlgorithms));
}

void VocoderEditor::showKeyMenu (juce::Component* target)
{
    juce::Component::SafePointer<VocoderEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Key: the other channel (voice or carrier)");
    const auto [kind, index] = vocoder.getKeySource();
    const auto choices = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&vocoder) : std::vector<Sidechain::Choice>();

    if (choices.empty())
        menu.addItem ("(no other channels yet)", false, false, [] {});

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, choice.kind == kind && choice.index == index, [safe, choice]
        {
            if (safe)
            {
                safe->vocoder.setKeySource (choice.kind, choice.index);
                safe->repaint();
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void VocoderEditor::showNotesMenu (juce::Component* target)
{
    juce::Component::SafePointer<VocoderEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Notes from (the MIDI track that plays the synth)");
    const auto current = vocoder.notesTrack();
    menu.addItem ("No notes (only Drone)", true, current == Sidechain::noNotes, [safe] { if (safe) safe->vocoder.setNotesTrack (Sidechain::noNotes); });
    const auto choices = Sidechain::listNoteChoices != nullptr ? Sidechain::listNoteChoices (&vocoder) : std::vector<Sidechain::Choice>();

    if (! choices.empty())
        menu.addSeparator();

    for (const auto& choice : choices)
        menu.addItem (choice.name, true, choice.index == current, [safe, index = choice.index]
        {
            if (safe)
            {
                safe->vocoder.setNotesTrack (index);
                safe->updateButtons();
                safe->repaint();
            }
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void VocoderEditor::showMenu()
{
    juce::Component::SafePointer<VocoderEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : VocoderProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : VocoderProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->vocoder.applyStartingPoint (each);
                        safe->updateButtons();
                        safe->repaint();
                    }
        });

    menu.addSectionHeader ("Show");

    for (int n = 0; n < numNodes; ++n)
        menu.addItem (nodeName ((Node) n), true, chosen == (Node) n, [safe, n] { if (safe) safe->select ((Node) n); });

    juce::PopupMenu algorithms, voice, sound;
    const auto which = (int) value ("algorithm");

    for (int i = 0; i < VocoderProcessor::numAlgorithms; ++i)
        algorithms.addItem (VocoderProcessor::algorithmName ((Algorithm) i), true, i == which, [safe, i] { if (safe) safe->setValue ("algorithm", (float) i); });

    voice.addItem ("This track", true, vocoder.modulatorSource() == Source::thisTrack, [safe] { if (safe) safe->setValue ("modulator", 0.0f); });
    voice.addItem ("Key (another channel)...", [safe] { if (safe) { safe->setValue ("modulator", 1.0f); safe->showKeyMenu (safe.getComponent()); } });
    sound.addItem ("Synth", true, vocoder.carrierSource() == Source::synth, [safe] { if (safe) safe->setValue ("carrier", 0.0f); });
    sound.addItem ("This track (the voice from Key)", true, vocoder.carrierSource() == Source::thisTrack, [safe]
    {
        if (safe)
        {
            safe->setValue ("carrier", 1.0f);
            safe->setValue ("modulator", 1.0f);
        }
    });
    sound.addItem ("Key (another channel)...", [safe]
    {
        if (safe)
        {
            safe->setValue ("carrier", 2.0f);
            safe->setValue ("modulator", 0.0f);
            safe->showKeyMenu (safe.getComponent());
        }
    });

    menu.addSubMenu ("Algorithm", algorithms);
    menu.addSubMenu ("Voice (modulator)", voice);
    menu.addSubMenu ("Carrier", sound);
    menu.addItem ("Notes from...", [safe] { if (safe) safe->showNotesMenu (safe.getComponent()); });
    menu.addSeparator();
    menu.addItem ("Drone", true, value ("drone") > 0.5f, [safe, on = value ("drone") > 0.5f] { if (safe) safe->setValue ("drone", on ? 0.0f : 1.0f); });
    menu.addItem ("Freeze", true, value ("freeze") > 0.5f, [safe, on = value ("freeze") > 0.5f] { if (safe) safe->setValue ("freeze", on ? 0.0f : 1.0f); });
    menu.addItem ("Character", true, value ("characterOn") > 0.5f, [safe, on = value ("characterOn") > 0.5f] { if (safe) safe->setValue ("characterOn", on ? 0.0f : 1.0f); });
    menu.addItem ("FX (Chorus, Reverb)", true, value ("fxOn") > 0.5f, [safe, on = value ("fxOn") > 0.5f] { if (safe) safe->setValue ("fxOn", on ? 0.0f : 1.0f); });
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void VocoderEditor::mouseMove (const juce::MouseEvent& event)
{
    juce::String tip;

    for (int n = 0; n < numNodes; ++n)
        if (nodeArea ((Node) n).contains (event.position))
            tip = hasLight ((Node) n) && event.position.x < nodeArea ((Node) n).getX() + 20.0f && event.position.y < nodeArea ((Node) n).getY() + 20.0f
                      ? "The light switches it on or off"
                      : "Click: its knobs below. Right-click: all the commands";

    if (nodeArea (Node::vocoder).contains (event.position))
        if (juce::Rectangle<float> (nodeArea (Node::vocoder).getX(), nodeArea (Node::vocoder).getY() + 16.0f, nodeArea (Node::vocoder).getWidth(), 20.0f).contains (event.position))
            tip = "The algorithm: the arrows change it";

    if (presetArea.toFloat().contains (event.position))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    setTooltip (tip);
}

void VocoderEditor::mouseDown (const juce::MouseEvent& event)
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

    const auto box = nodeArea (Node::vocoder);
    const auto arrows = juce::Rectangle<float> (box.getX(), box.getY() + 16.0f, box.getWidth(), 20.0f);

    if (arrows.contains (at) && (at.x < box.getCentreX() - 40.0f || at.x > box.getCentreX() + 40.0f))
    {
        stepAlgorithm (at.x < box.getCentreX() ? -1 : 1);
        select (Node::vocoder);
        return;
    }

    for (int n = 0; n < numNodes; ++n)
    {
        const auto node = (Node) n;
        const auto area = nodeArea (node);

        if (! area.contains (at))
            continue;

        if (hasLight (node) && at.x < area.getX() + 20.0f && at.y < area.getY() + 20.0f)
            setValue (lightId (node), value (lightId (node)) > 0.5f ? 0.0f : 1.0f);

        select (node);
        return;
    }
}
