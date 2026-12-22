#include "SweepEditor.h"

namespace
{
    constexpr float topDb = 12.0f, bottomDb = -36.0f, readoutWidth = 72.0f;
    constexpr int tabHeight = 26;
    const std::array<const char*, 2> tabNames { "LFO", "ENVELOPE" };
    const std::array<const char*, 2> tabParameters { "lfoOn", "envOn" };

    juce::Rectangle<float> shapeBox (int shape) { return { 508.0f + (float) shape * 30.0f, 92.0f, 27.0f, 22.0f }; }
}

SweepEditor::SweepEditor (SweepEffect& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), effect (processorToShow), looks (processorToShow.look()),
      mainKnob (processorToShow.parameters, looks.knobIds[0], looks.knobTitles[0]),
      smallKnob (processorToShow.parameters, looks.knobIds[1], looks.knobTitles[1]),
      feedbackKnob (processorToShow.parameters, looks.knobIds[2], looks.knobTitles[2]),
      rate (processorToShow.parameters, "rate", "RATE"),
      note (processorToShow.parameters, "note", "RATE"),
      depth (processorToShow.parameters, "depth", "DEPTH"),
      stereo (processorToShow.parameters, "stereo", "STEREO"),
      phase (processorToShow.parameters, "phase", "PHASE"),
      envAmount (processorToShow.parameters, "envAmount", "AMOUNT"),
      envSense (processorToShow.parameters, "envSense", "SENSE"),
      envAttack (processorToShow.parameters, "envAttack", "ATTACK"),
      envRelease (processorToShow.parameters, "envRelease", "RELEASE"),
      lowCut (processorToShow.parameters, "lowCut", "LOW CUT"),
      warmth (processorToShow.parameters, "warmth", "WARMTH"),
      mix (processorToShow.parameters, "mix", "Mix "),
      sync (processorToShow.parameters, "sync", "Sync"),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain")
{
    for (auto* component : std::initializer_list<juce::Component*> { &mainKnob, &smallKnob, &feedbackKnob, &mix, &riseButton, &fallButton,
                                                                      &monoButton, &drawerButton })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &rate, &note, &depth, &stereo, &phase, &sync, &envAmount, &envSense,
                                                                      &envAttack, &envRelease, &lowCut, &warmth, &autoGain })
        addChildComponent (*component);

    if (looks.throughZero)
    {
        throughZero = std::make_unique<FxLook::Toggle> (effect.parameters, "throughZero", "Through zero");
        throughZero->setTooltip ("Through zero: the clean sound is delayed 6 ms, so the copy can catch it and pass it (the deep hole of two tapes crossing). The track plays 6 ms late");
        addAndMakeVisible (*throughZero);
    }

    const auto isPhaser = looks.knobIds[0] == "center";
    mainKnob.setTooltip (isPhaser ? "Center: where the notches work (the movement goes around it)" : "Delay: how late the copy is: shorter = higher notches");
    smallKnob.setTooltip (isPhaser ? "Notches: how many (1 to 6)" : "Damp: the jet gets darker (the highs fade in the feedback)");
    feedbackKnob.setTooltip ("Feedback: positive = deeper notches and singing peaks, negative = a hollow sound with the peaks in between");
    rate.setTooltip ("How fast it moves (Endless: how fast it rises or falls)");
    note.setTooltip ("How fast it moves, in time with the song (Endless: one rise per note)");
    depth.setTooltip ("How far it moves (Endless: how wide the scan is)");
    stereo.setTooltip (juce::String::fromUTF8 ("Stereo: 0\xc2\xb0 = the same movement on both sides, 90\xc2\xb0 = different, 180\xc2\xb0 = opposite"));
    phase.setTooltip ("Phase: where the movement starts (in time with the song: from the bar)");
    sync.setTooltip ("Sync: the Rate follows the tempo of the song (notes) instead of Hz");
    envAmount.setTooltip ("How far the volume moves it: positive = playing loud raises the notches, negative = lowers them");
    envSense.setTooltip ("Sensitivity: up = quiet sounds move it too");
    envAttack.setTooltip ("How fast it follows when the sound gets louder");
    envRelease.setTooltip ("How slowly it goes back when the sound gets quieter");
    lowCut.setTooltip ("Below this frequency the sound stays dry, out of the effect: the bass stays solid");
    warmth.setTooltip ("The analog colour: softer highs and a little grit");
    autoGain.setTooltip ("Auto gain: the level stays even (slowly)");
    mix.setTooltip ("How much effect: at 50 % the deepest notches (drag up or down)");
    riseButton.setTooltip ("Endless rise: the notches rise for ever, without ever coming back (build-ups, transitions)");
    fallButton.setTooltip ("Endless fall: the notches fall for ever, without ever coming back");
    monoButton.setTooltip ("Mono check: listen in mono (left and right together). Not saved");

    riseButton.setButtonText (juce::String::fromUTF8 ("Endless  \xe2\x86\x91 Rise"));
    fallButton.setButtonText (juce::String::fromUTF8 ("Endless  \xe2\x86\x93 Fall"));
    monoButton.setButtonText ("Mono check");
    riseButton.onClick = [this] { setEndless (value ("endless") > 0.5f && value ("endless") < 1.5f ? 0 : 1); };
    fallButton.onClick = [this] { setEndless (value ("endless") > 1.5f ? 0 : 2); };
    monoButton.onClick = [this] { setMonoCheck (! effect.isMonoCheck()); };
    drawerButton.onClick = [this] { setDrawerOpen (! drawerOpen); };

    for (auto* button : { &riseButton, &fallButton, &monoButton, &drawerButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    updateButtons();
    showTab (effect.parameters.state.getProperty ("tab", 0));
    setDrawerOpen (effect.parameters.state.getProperty ("drawerOpen", false));
    trail.fill (effect.getCoreValue (0, 0));
    startTimerHz (30);
}

SweepEditor::~SweepEditor()
{
    stopTimer();

    for (auto* button : { &riseButton, &fallButton, &monoButton, &drawerButton })
        button->setLookAndFeel (nullptr);
}

void SweepEditor::setDrawerOpen (bool shouldBeOpen)
{
    drawerOpen = shouldBeOpen;
    effect.parameters.state.setProperty ("drawerOpen", drawerOpen, nullptr);
    drawerButton.setButtonText (drawerOpen ? juce::String::fromUTF8 ("Close \xe2\x97\x82") : juce::String::fromUTF8 ("Advanced \xe2\x96\xb8"));
    drawerButton.setTooltip (drawerOpen ? "Close the drawer" : "Advanced: Low cut, Warmth, Auto gain");

    for (auto* component : std::initializer_list<juce::Component*> { &lowCut, &warmth, &autoGain })
        component->setVisible (drawerOpen);

    setSize (editorWidth + (drawerOpen ? drawerWidth : 0), editorHeight);
}

void SweepEditor::showTab (int which)
{
    tab = juce::jlimit (0, 1, which);
    effect.parameters.state.setProperty ("tab", tab, nullptr);

    for (auto* component : std::initializer_list<juce::Component*> { &depth, &stereo, &phase, &sync })
        component->setVisible (tab == 0);

    for (auto* component : std::initializer_list<juce::Component*> { &envAmount, &envSense, &envAttack, &envRelease })
        component->setVisible (tab == 1);

    updateButtons();
    repaint();
}

//==============================================================================
// Disposizione

void SweepEditor::resized()
{
    inMeter = { 6, 8, 50, 220 };
    screen = { 60, 10, 328, 144 };
    modulationArea = { 500, 8, 258, 220 };
    previewArea = { 508, 40, 242, 46 };
    outMeter = { 762, 8, 50, 220 };

    riseButton.setBounds (60, 162, 112, 22);
    fallButton.setBounds (176, 162, 112, 22);

    if (throughZero != nullptr)
        throughZero->setBounds (292, 162, 96, 22);

    monoButton.setBounds (60, 198, 86, 22);
    mix.setBounds (152, 198, 84, 22);
    drawerButton.setBounds (242, 198, 86, 22);

    mainKnob.setBounds (396, 6, 92, 106);
    smallKnob.setBounds (392, 118, 52, 78);
    feedbackKnob.setBounds (444, 118, 52, 78);

    sync.setBounds (604, 92, 52, 22);

    for (auto* knob : { &rate, &note, &envAmount })
        knob->setBounds (508, 124, 60, 80);

    depth.setBounds (569, 124, 60, 80);
    stereo.setBounds (630, 124, 60, 80);
    phase.setBounds (691, 124, 60, 80);
    envSense.setBounds (569, 124, 60, 80);
    envAttack.setBounds (630, 124, 60, 80);
    envRelease.setBounds (691, 124, 60, 80);

    drawerArea = { editorWidth, 8, drawerWidth - 8, 220 };
    lowCut.setBounds (drawerArea.getX() + 8, 40, 84, 100);
    warmth.setBounds (drawerArea.getX() + 100, 40, 84, 100);
    autoGain.setBounds (drawerArea.getX() + 10, 150, drawerArea.getWidth() - 20, 22);
}

//==============================================================================
// Lo schermo

juce::Rectangle<float> SweepEditor::plotArea() const
{
    return screen.toFloat().withTrimmedRight (readoutWidth).reduced (4.0f, 0.0f).withTrimmedTop (22.0f).withTrimmedBottom (36.0f);
}

float SweepEditor::xForHz (double hz) const
{
    const auto area = plotArea();
    return area.getX() + (float) EqFilters::positionForHz (hz) * area.getWidth();
}

double SweepEditor::hzForX (float x) const
{
    const auto area = plotArea();
    return EqFilters::hzForPosition (juce::jlimit (0.0, 1.0, (double) ((x - area.getX()) / area.getWidth())));
}

float SweepEditor::yForDb (float db) const
{
    const auto area = plotArea();
    return juce::jmap (juce::jlimit (bottomDb, topDb, db), bottomDb, topDb, area.getBottom(), area.getY());
}

juce::Path SweepEditor::curvePath (double at) const
{
    const auto area = plotArea();
    juce::Path path;
    path.startNewSubPath (area.getX(), yForDb (effect.responseDb (hzForX (area.getX()), at)));

    for (auto x = area.getX() + 1.5f; x <= area.getRight(); x += 1.5f)
        path.lineTo (x, yForDb (effect.responseDb (hzForX (x), at)));

    return path;
}

void SweepEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().withWidth (editorWidth).toFloat());

    FxLook::Meter::paint (g, inMeter, "IN", effect.getInputLevel (0), effect.getInputLevel (1), 0.0f, true, false, false);
    const auto outputDb = value ("output");
    FxLook::Meter::paint (g, outMeter, "OUT", effect.getOutputLevel (0), effect.getOutputLevel (1), outputDb, false,
                          dragging.kind == Kind::outputArrow || hovered.kind == Kind::outputArrow);

    paintScreen (g);
    paintModulation (g);

    if (dragging.kind == Kind::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + effect.parameters.getParameter ("output")->getCurrentValueAsText());

    if (drawerOpen)
    {
        FxLook::paintPanel (g, drawerArea.toFloat(), FxLook::violet);
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("ADVANCED", juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 12.0f, 120.0f, 18.0f), juce::Justification::centredLeft, false);
        const auto notes = juce::Rectangle<float> ((float) drawerArea.getX() + 10.0f, 180.0f, (float) drawerArea.getWidth() - 20.0f, 44.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText ("Low cut: the bass stays dry. Warmth: the analog colour. Auto gain: the level stays even.",
                          notes.toNearestInt(), juce::Justification::topLeft, 3);
    }
}

void SweepEditor::paintScreen (juce::Graphics& g)
{
    const auto area = screen.toFloat();
    const auto plot = plotArea();
    FxLook::paintWell (g, area);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (FxLook::chamfered (area.reduced (1.0f), 6.0f));

        g.setColour (juce::Colour (0xff17191f));

        for (auto hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
            g.drawVerticalLine ((int) xForHz (hz), plot.getY() - 2.0f, plot.getBottom());

        g.setColour (juce::Colour (0xff23262d));
        g.drawHorizontalLine ((int) yForDb (0.0f), plot.getX(), plot.getRight());

        // La scia, poi le copie di adesso: con Endless le tre che salgono (ognuna quanto si sente), sennò sinistra
        // (lilla, che brilla) e destra (magenta)
        for (size_t i = 0; i + 1 < trail.size(); ++i)
        {
            g.setColour (FxLook::violet.withAlpha (0.04f + 0.2f * (float) i / (float) trail.size()));
            g.strokePath (curvePath (trail[i]), juce::PathStrokeType (1.0f));
        }

        for (int core = 1; core < SweepEffect::numCores; ++core)
        {
            const auto weight = effect.getCoreWeight (core) * 1.5f;

            if (weight > 0.02f)
                FxLook::strokeGlowing (g, curvePath (effect.getCoreValue (core, 0)), FxLook::violetLight.withAlpha (juce::jlimit (0.0f, 1.0f, weight)), 1.4f);
        }

        const auto mainWeight = effect.getCoreWeight (0);

        if (mainWeight > 0.02f)
        {
            if (! effect.isMonoCheck() && value ("stereo") > 0.5f)
            {
                g.setColour (FxLook::magenta.withAlpha (0.6f * mainWeight));
                g.strokePath (curvePath (effect.getCoreValue (0, 1)), juce::PathStrokeType (1.2f));
            }

            FxLook::strokeGlowing (g, curvePath (effect.getCoreValue (0, 0)), FxLook::violetLight.withAlpha (mainWeight), 1.7f);
        }

        for (auto [hz, label] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
            FxLook::smallText (g, label, { xForHz (hz) + 3.0f, plot.getBottom() - 12.0f, 30.0f, 12.0f }, juce::Justification::centredLeft,
                               juce::Colour (0xff4b4f57));

        // Il numero grande
        const auto readout = juce::Rectangle<float> (area.getRight() - readoutWidth, area.getY(), readoutWidth, area.getHeight() - 30.0f);
        g.setColour (juce::Colour (0xe614161a));
        g.fillRect (readout);
        g.setColour (FxLook::edge);
        g.drawVerticalLine ((int) readout.getX(), readout.getY() + 6.0f, readout.getBottom());
        const auto number = effect.bigNumber();
        g.setFont (juce::FontOptions (number.length() > 2 ? 26.0f : 36.0f));
        g.setColour (FxLook::violet.withAlpha (0.25f));
        g.drawText (number, readout.withY (readout.getY() + 16.0f).withHeight (40.0f).translated (0.0f, 1.0f), juce::Justification::centred, false);
        g.setColour (juce::Colours::white);
        g.drawText (number, readout.withY (readout.getY() + 16.0f).withHeight (40.0f), juce::Justification::centred, false);
        FxLook::smallText (g, looks.bigLabel, readout.withY (readout.getY() + 58.0f).withHeight (12.0f), juce::Justification::centred, FxLook::text);
        g.setColour (FxLook::edge);
        g.fillRect (juce::Rectangle<float> (readout.getCentreX() - 22.0f, readout.getY() + 78.0f, 44.0f, 1.0f));
        const auto endless = value ("endless") > 0.5f;
        FxLook::smallText (g, effect.statusText(), readout.withY (readout.getY() + 86.0f).withHeight (14.0f), juce::Justification::centred,
                           endless ? FxLook::magenta : FxLook::violetLight);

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

    FxLook::smallText (g, looks.title, { area.getX() + 9.0f, area.getY() + 4.0f, 160.0f, 12.0f }, juce::Justification::centredLeft, FxLook::violetLight);
    FxLook::smallText (g, effect.isMonoCheck() ? "MONO" : "L / R", { plot.getRight() - 64.0f, area.getY() + 4.0f, 60.0f, 12.0f },
                       juce::Justification::centredRight, FxLook::magenta);
}

void SweepEditor::paintModulation (juce::Graphics& g)
{
    const auto box = modulationArea.toFloat();
    g.setColour (juce::Colour (0xff101216));
    g.fillPath (FxLook::chamfered (box, 6.0f));
    g.setColour (FxLook::edge);
    g.strokePath (FxLook::chamfered (box, 6.0f), juce::PathStrokeType (1.0f));

    const auto width = box.getWidth() / 2.0f;

    for (int i = 0; i < 2; ++i)
    {
        const auto x = box.getX() + (float) i * width;
        const auto on = value (tabParameters[(size_t) i]) > 0.5f;
        const juce::Point<float> led { x + 15.0f, box.getY() + 13.0f };

        if (on)
        {
            g.setColour (FxLook::red.withAlpha (hovered == Target { Kind::led, i } ? 0.45f : 0.25f));
            g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (led));
        }

        g.setColour (on ? FxLook::red : (hovered == Target { Kind::led, i } ? FxLook::dim : FxLook::edge));
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (led));
        g.setColour (tab == i ? juce::Colours::white : (hovered == Target { Kind::tab, i } ? FxLook::text : FxLook::dim));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (tabNames[(size_t) i], juce::Rectangle<float> (x + 25.0f, box.getY() + 4.0f, width - 27.0f, 18.0f), juce::Justification::centredLeft, false);

        if (tab == i)
        {
            g.setColour (FxLook::red);
            g.fillRect (juce::Rectangle<float> (x + 6.0f, box.getY() + (float) tabHeight - 3.0f, width - 12.0f, 2.0f));
        }
    }

    if (tab == 1)
    {
        const auto notes = juce::Rectangle<float> (510.0f, 44.0f, 236.0f, 50.0f);
        g.setColour (FxLook::dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText ("The movement follows the volume of the sound, smoothly (not every peak). It adds to the LFO or to Endless.",
                          notes.toNearestInt(), juce::Justification::topLeft, 3);
        return;
    }

    // La forma: un giro dell'LFO, o la rampa di Endless (due salite), con il pallino dove è adesso
    const auto area = previewArea.toFloat();
    FxLook::paintWell (g, area);
    const auto inside = area.reduced (6.0f, 8.0f);
    const auto which = (int) value ("endless");
    const auto form = (int) value ("shape");
    const auto valueAt = [which, form] (float position)
    {
        if (which > 0)
        {
            auto ramp = position * 2.0f;
            ramp -= std::floor (ramp);
            return (which == 1 ? ramp : 1.0f - ramp) * 2.0f - 1.0f;
        }

        return SweepEffect::shapeValue (form, form == 2 ? 3.0 + (double) position * 2.0 : (double) position);
    };

    juce::Path wave;

    for (int n = 0; n <= 120; ++n)
    {
        const auto position = (float) n / 120.0f;
        const juce::Point<float> point { inside.getX() + position * inside.getWidth(), inside.getCentreY() - valueAt (position) * inside.getHeight() * 0.5f };

        if (n == 0)
            wave.startNewSubPath (point);
        else
            wave.lineTo (point);
    }

    FxLook::strokeGlowing (g, wave, value ("lfoOn") > 0.5f || which > 0 ? FxLook::violet : FxLook::dim, 1.4f);

    const auto now = which > 0 ? (which == 1 ? effect.getEndlessPhase() : 1.0f - effect.getEndlessPhase()) * 0.5f : effect.getLfoPhase();
    const auto dotPosition = form == 2 && which == 0 ? now * 0.5f : now;
    const juce::Point<float> dot { inside.getX() + dotPosition * inside.getWidth(), inside.getCentreY() - valueAt (dotPosition) * inside.getHeight() * 0.5f };
    g.setColour (FxLook::magenta.withAlpha (0.3f));
    g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (dot));
    g.setColour (FxLook::magenta);
    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (dot));

    // Le tre forme
    for (int i = 0; i < SweepEffect::numShapes; ++i)
    {
        const auto shapeArea = shapeBox (i);
        const auto selected = which == 0 && form == i;
        g.setColour (selected ? FxLook::red : FxLook::panel);
        g.fillPath (FxLook::chamfered (shapeArea, 3.0f));
        g.setColour (selected ? FxLook::red.brighter (0.3f) : (hovered == Target { Kind::shape, i } ? FxLook::red.withAlpha (0.7f) : FxLook::edge));
        g.strokePath (FxLook::chamfered (shapeArea, 3.0f), juce::PathStrokeType (1.0f));
        juce::Path icon;

        for (int n = 0; n <= 20; ++n)
        {
            const auto t = (double) n / 20.0;
            const auto v = SweepEffect::shapeValue (i, i == 2 ? 5.0 + t * 4.0 : t);
            const juce::Point<float> point { shapeArea.getX() + 4.0f + (float) t * (shapeArea.getWidth() - 8.0f), shapeArea.getCentreY() - v * 6.0f };

            if (n == 0)
                icon.startNewSubPath (point);
            else
                icon.lineTo (point);
        }

        g.setColour (selected ? juce::Colours::white : FxLook::text);
        g.strokePath (icon, juce::PathStrokeType (1.3f));
    }

    if (which > 0)
        FxLook::smallText (g, "Rate = speed", { 662.0f, 92.0f, 90.0f, 22.0f }, juce::Justification::centredLeft, juce::Colour (0xff4b4f57));
}

//==============================================================================

void SweepEditor::timerCallback()
{
    std::rotate (trail.begin(), trail.begin() + 1, trail.end());
    trail.back() = effect.getCoreValue (0, 0);
    shownCorrelation += (effect.getCorrelation() - shownCorrelation) * 0.25f;
    updateButtons();
    repaint();
}

void SweepEditor::updateButtons()
{
    const auto which = (int) value ("endless");
    riseButton.setToggleState (which == 1, juce::dontSendNotification);
    fallButton.setToggleState (which == 2, juce::dontSendNotification);
    monoButton.setToggleState (effect.isMonoCheck(), juce::dontSendNotification);

    const auto synced = value ("sync") > 0.5f;
    rate.setVisible (tab == 0 && ! synced);
    note.setVisible (tab == 0 && synced);
}

float SweepEditor::value (const char* id) const
{
    return effect.parameters.getRawParameterValue (id)->load();
}

void SweepEditor::setValue (const juce::String& id, float plainValue)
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

void SweepEditor::setEndless (int which)
{
    setValue ("endless", (float) which);
}

void SweepEditor::setMonoCheck (bool shouldListenInMono)
{
    effect.setMonoCheck (shouldListenInMono);
    updateButtons();
    repaint();
}

void SweepEditor::showMenu()
{
    juce::Component::SafePointer<SweepEditor> safe (this);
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
    const auto which = (int) value ("endless");
    menu.addItem (juce::String::fromUTF8 ("Endless rise \xe2\x86\x91"), true, which == 1, set ("endless", which == 1 ? 0.0f : 1.0f));
    menu.addItem (juce::String::fromUTF8 ("Endless fall \xe2\x86\x93"), true, which == 2, set ("endless", which == 2 ? 0.0f : 2.0f));

    if (looks.throughZero)
        menu.addItem ("Through zero", true, value ("throughZero") > 0.5f, set ("throughZero", value ("throughZero") > 0.5f ? 0.0f : 1.0f));

    menu.addSeparator();
    juce::PopupMenu shapes;

    for (int i = 0; i < SweepEffect::numShapes; ++i)
        shapes.addItem (SweepEffect::shapeName (i), true, which == 0 && (int) value ("shape") == i, [safe, i]
        {
            if (safe)
            {
                safe->setValue ("shape", (float) i);
                safe->setValue ("endless", 0.0f);
            }
        });

    menu.addItem ("LFO on", true, value ("lfoOn") > 0.5f, [safe] { if (safe) { safe->setValue ("lfoOn", safe->value ("lfoOn") > 0.5f ? 0.0f : 1.0f); safe->showTab (0); } });
    menu.addItem ("Envelope on", true, value ("envOn") > 0.5f, [safe] { if (safe) { safe->setValue ("envOn", safe->value ("envOn") > 0.5f ? 0.0f : 1.0f); safe->showTab (1); } });
    menu.addSubMenu ("LFO shape", shapes);
    menu.addItem ("Rate in time with the song (Sync)", true, value ("sync") > 0.5f, set ("sync", value ("sync") > 0.5f ? 0.0f : 1.0f));
    menu.addItem ("Mono check (listen in mono)", true, effect.isMonoCheck(), [safe] { if (safe) safe->setMonoCheck (! safe->effect.isMonoCheck()); });
    menu.addSeparator();
    menu.addItem (drawerOpen ? "Close Advanced" : "Open Advanced (Low cut, Warmth, Auto gain)", [safe] { if (safe) safe->setDrawerOpen (! safe->drawerOpen); });
    menu.addItem ("Output back to 0 dB", set ("output", 0.0f));
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

SweepEditor::Target SweepEditor::targetAt (juce::Point<float> point) const
{
    if (FxLook::Meter::grip (outMeter, false, value ("output")).contains (point))
        return { Kind::outputArrow, 0 };

    const auto box = modulationArea.toFloat();
    const auto width = box.getWidth() / 2.0f;

    for (int i = 0; i < 2; ++i)
    {
        const auto x = box.getX() + (float) i * width;

        if (juce::Rectangle<float> (x + 3.0f, box.getY(), 22.0f, (float) tabHeight).contains (point))
            return { Kind::led, i };

        if (juce::Rectangle<float> (x + 25.0f, box.getY(), width - 25.0f, (float) tabHeight).contains (point))
            return { Kind::tab, i };
    }

    if (tab == 0)
        for (int i = 0; i < SweepEffect::numShapes; ++i)
            if (shapeBox (i).contains (point))
                return { Kind::shape, i };

    return {};
}

void SweepEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);
    const auto overScreen = screen.contains (event.getPosition());

    switch (now.kind)
    {
        case Kind::outputArrow: setTooltip ("Output: drag up or down (double-click: back to 0 dB)"); break;
        case Kind::led:         setTooltip (now.index == 0 ? "Turn the LFO on or off" : "Turn the Envelope on or off (it adds to the LFO or Endless)"); break;
        case Kind::tab:         setTooltip (now.index == 0 ? "LFO: the movement in waves (or Endless)" : "Envelope: the movement follows the volume"); break;
        case Kind::shape:       setTooltip ("LFO shape: " + SweepEffect::shapeName (now.index)); break;
        case Kind::none:        setTooltip (overScreen ? "How the effect changes the sound right now (left lilac, right magenta) and where it has been. MONO: how it sounds summed in mono"
                                                       : previewArea.contains (event.getPosition()) && tab == 0 ? "The shape of the movement and where it is now" : juce::String()); break;
    }

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now.kind == Kind::outputArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now.kind == Kind::none        ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    repaint();
}

void SweepEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::none && hovered.kind != Kind::none)
    {
        hovered = {};
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SweepEditor::mouseDown (const juce::MouseEvent& event)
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
        case Kind::outputArrow:
            dragging = target;
            effect.parameters.getParameter ("output")->beginChangeGesture();
            break;

        case Kind::tab:
            showTab (target.index);
            break;

        case Kind::led:
            setValue (tabParameters[(size_t) target.index], value (tabParameters[(size_t) target.index]) > 0.5f ? 0.0f : 1.0f);
            showTab (target.index);
            break;

        case Kind::shape:
            setValue ("shape", (float) target.index);
            setValue ("endless", 0.0f);
            break;

        case Kind::none:
            break;
    }
}

void SweepEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging.kind != Kind::outputArrow)
        return;

    auto* parameter = effect.parameters.getParameter ("output");
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
    repaint();
}

void SweepEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging.kind == Kind::outputArrow)
        effect.parameters.getParameter ("output")->endChangeGesture();

    dragging = {};
    repaint();
}

void SweepEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position).kind == Kind::outputArrow)
        setValue ("output", 0.0f);
}
