#include "LofiEditor.h"

namespace
{
    using Engine = LofiProcessor::Engine;
    using NoiseType = LofiProcessor::NoiseType;

    constexpr float cardWidth = 134.0f, cardHeight = 80.0f, cardTop = 30.0f;
}

LofiEditor::LofiEditor (LofiProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), lofi (processorToShow),
      tone (processorToShow.parameters, "tone", "TONE"),
      lowCut (processorToShow.parameters, "lowCut", "LOW CUT"),
      highCut (processorToShow.parameters, "highCut", "HIGH CUT"),
      mix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      bits (processorToShow.parameters, "bits", "BITS"),
      rate (processorToShow.parameters, "rate", "RATE"),
      jitter (processorToShow.parameters, "jitter", "JITTER"),
      aliasing (processorToShow.parameters, "aliasing", "ALIASING"),
      crush (processorToShow.parameters, "crush", "CRUSH"),
      reduxMix (processorToShow.parameters, "reduxMix", "MIX"),
      noise (processorToShow.parameters, "noise", "NOISE"),
      crackle (processorToShow.parameters, "crackle", "CRACKLE"),
      dust (processorToShow.parameters, "dust", "DUST"),
      wow (processorToShow.parameters, "wow", "WOW"),
      flutter (processorToShow.parameters, "flutter", "FLUTTER"),
      wear (processorToShow.parameters, "wear", "WEAR"),
      age (processorToShow.parameters, "age", "AGE"),
      stereo (processorToShow.parameters, "stereo", "STEREO"),
      vinylMix (processorToShow.parameters, "vinylMix", "MIX"),
      erosionNoise (processorToShow.parameters, "erosionNoise", "NOISE"),
      modulation (processorToShow.parameters, "modulation", "MOD"),
      frequency (processorToShow.parameters, "frequency", "FREQ"),
      width (processorToShow.parameters, "width", "WIDTH"),
      depth (processorToShow.parameters, "depth", "DEPTH"),
      texture (processorToShow.parameters, "texture", "TEXTURE"),
      erosionMix (processorToShow.parameters, "erosionMix", "MIX"),
      autoGain (processorToShow.parameters, "autoGain", "Auto gain")
{
    for (auto* component : std::initializer_list<juce::Component*> { &tone, &lowCut, &highCut, &mix, &output, &autoGain })
        addAndMakeVisible (*component);

    for (auto* component : std::initializer_list<juce::Component*> { &bits, &rate, &jitter, &aliasing, &crush, &reduxMix,
                                                                     &noise, &crackle, &dust, &wow, &flutter, &wear, &age, &stereo, &vinylMix,
                                                                     &erosionNoise, &modulation, &frequency, &width, &depth, &texture, &erosionMix })
        addChildComponent (*component);

    tone.setTooltip ("Tone: the colour after the engines. Left = warmer, right = brighter");
    lowCut.setTooltip ("Low cut: takes away the lows (with High cut: the old radio)");
    highCut.setTooltip ("High cut: takes away the highs");
    mix.setTooltip ("Mix: how much of the whole Lo-fi. Below 100 % part of the clean sound stays");
    output.setTooltip ("Output: the final level");
    autoGain.setTooltip ("Auto gain: the level stays the same as what comes in, so you compare by ear. In silence it doesn't raise the noise");
    bits.setTooltip ("Bits: the digital resolution. 16 = clean, 8 = old sampler, 4 or less = destroyed");
    rate.setTooltip ("Rate: how many samples per second. Lower = darker and with the hard digital tones of old samplers");
    jitter.setTooltip ("Jitter: the sample clock trembles: an unstable, rougher sound");
    aliasing.setTooltip ("Aliasing: how much of the hard \"wrong\" tones pass. 0 % = filtered and smooth, 100 % = raw");
    crush.setTooltip ("Crush: one knob that takes Bits and Rate from clean (0 %) to where you set them (100 %). Great to automate");
    reduxMix.setTooltip ("Redux mix: how much of the Redux");
    noise.setTooltip ("Noise: the hiss of the record. On its own: it doesn't touch the sound");
    crackle.setTooltip ("Crackle: the small, fast crackling");
    dust.setTooltip ("Dust: the bigger, darker pops");
    wow.setTooltip ("Wow: the speed slowly goes up and down (a warped record)");
    flutter.setTooltip ("Flutter: the speed trembles quickly (an old tape)");
    wear.setTooltip ("Wear: a worn record. The highs and the detail go, a little dirt comes");
    age.setTooltip ("Age: the colour of an old record. Thinner lows, forward mids, softer highs, almost mono");
    stereo.setTooltip ("Stereo: how wide the noise is. 0 % = in the centre, 100 % = wide and moving between left and right");
    vinylMix.setTooltip ("Vinyl mix: how much of the processed sound (the noises stay as they are)");
    erosionNoise.setTooltip ("Noise: you hear the erosion noise too. It follows the sound: on a pad it dirties, in silence almost nothing");
    modulation.setTooltip ("Mod: the erosion moves around by itself (where it works and how much)");
    frequency.setTooltip ("Freq: where in the spectrum the erosion works");
    width.setTooltip ("Width: how wide the zone is, in octaves");
    depth.setTooltip ("Depth: how much the erosion eats the sound");
    texture.setTooltip ("Texture: Fine = a hiss inside the sound, Grain = in small grains, Rough = gritty and unstable");
    erosionMix.setTooltip ("Erosion mix: how much of the Erosion");

    const std::array<const char*, LofiProcessor::numTypes> labels { "W", "P", "D", "M" };
    const std::array<const char*, LofiProcessor::numTypes> tips { "White: the classic, bright noise", "Pink: a softer, rounder noise",
                                                                  "Digital: noise in steps, glitchy", "Metallic: a ringing, metallic noise" };

    for (int i = 0; i < LofiProcessor::numTypes; ++i)
    {
        auto& button = typeButtons[(size_t) i];
        button.setButtonText (labels[(size_t) i]);
        button.setTooltip (tips[(size_t) i]);
        button.onClick = [this, i] { setValue ("erosionType", (float) i); };
        button.setLookAndFeel (&FxLook::look());
        button.setWantsKeyboardFocus (false);
        addChildComponent (button);
    }

    seenCrackles = lofi.getCrackles();
    seenDust = lofi.getDust();
    select ((Engine) juce::jlimit (0, LofiProcessor::numEngines - 1, (int) lofi.parameters.state.getProperty ("selected", 1)));
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

LofiEditor::~LofiEditor()
{
    stopTimer();

    for (auto& button : typeButtons)
        button.setLookAndFeel (nullptr);
}

void LofiEditor::select (Engine engine)
{
    chosen = engine;
    lofi.parameters.state.setProperty ("selected", (int) engine, nullptr);

    for (auto* knob : { &bits, &rate, &jitter, &aliasing, &crush, &reduxMix })
        knob->setVisible (engine == Engine::redux);

    for (auto* knob : { &noise, &crackle, &dust, &wow, &flutter, &wear, &age, &stereo, &vinylMix })
        knob->setVisible (engine == Engine::vinyl);

    for (auto* knob : { &erosionNoise, &modulation, &frequency, &width, &depth, &texture, &erosionMix })
        knob->setVisible (engine == Engine::erosion);

    for (auto& button : typeButtons)
        button.setVisible (engine == Engine::erosion);

    updateButtons();
    repaint();
}

//==============================================================================
// Disposizione

void LofiEditor::resized()
{
    screenArea = { 12, 10, 462, 124 };
    presetArea = { 484, 10, 244, 24 };
    autoGain.setBounds (734, 10, 74, 24);

    auto x = 488;

    for (auto* knob : { &tone, &lowCut, &highCut, &mix, &output })
    {
        knob->setBounds (x, 44, 60, 80);
        x += 64;
    }

    const auto row = [] (std::initializer_list<FxLook::Knob*> knobs, int firstSlot)
    {
        auto slot = firstSlot;

        for (auto* knob : knobs)
            knob->setBounds (48 + slot++ * 86, 150, 60, 80);
    };

    row ({ &bits, &rate, &jitter, &aliasing, &crush, &reduxMix }, 0);
    row ({ &noise, &crackle, &dust, &wow, &flutter, &wear, &age, &stereo, &vinylMix }, 0);
    row ({ &erosionNoise, &modulation, &frequency, &width, &depth, &texture, &erosionMix }, 1);

    for (int i = 0; i < LofiProcessor::numTypes; ++i)
        typeButtons[(size_t) i].setBounds (46 + (i % 2) * 34, 160 + (i / 2) * 26, 30, 22);
}

juce::Rectangle<float> LofiEditor::cardArea (int slot) const
{
    return { (float) screenArea.getX() + 16.0f + (float) slot * 146.0f, (float) screenArea.getY() + cardTop - 10.0f, cardWidth, cardHeight };
}

int LofiEditor::slotOf (Engine engine) const
{
    const auto engines = LofiProcessor::orderOf ((int) value ("order"));

    for (int i = 0; i < LofiProcessor::numEngines; ++i)
        if (engines[(size_t) i] == engine)
            return i;

    return 0;
}

bool LofiEditor::isOn (Engine engine) const
{
    return value (LofiProcessor::onId (engine)) > 0.5f;
}

//==============================================================================
// Disegno

void LofiEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    const auto screen = screenArea.toFloat();
    FxLook::paintWell (g, screen);
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("LO-FI", juce::Rectangle<float> (screen.getX() + 10.0f, screen.getY() + 4.0f, 60.0f, 14.0f), juce::Justification::centredLeft, false);
    FxLook::smallText (g, "IN", { screen.getX(), cardArea (0).getCentreY() - 6.0f, 16.0f, 12.0f }, juce::Justification::centred);
    FxLook::smallText (g, "OUT", { cardArea (2).getRight(), cardArea (0).getCentreY() - 6.0f, screen.getRight() - cardArea (2).getRight(), 12.0f },
                       juce::Justification::centred);

    const auto engines = LofiProcessor::orderOf ((int) value ("order"));
    juce::String chain;

    for (int slot = 0; slot < LofiProcessor::numEngines; ++slot)
    {
        paintCard (g, slot, engines[(size_t) slot]);

        if (isOn (engines[(size_t) slot]))
            chain << (chain.isEmpty() ? "" : juce::String::fromUTF8 (" \xe2\x86\x92 ")) << LofiProcessor::engineName (engines[(size_t) slot]).toLowerCase();

        if (slot < LofiProcessor::numEngines - 1)
            FxLook::smallText (g, juce::String::fromUTF8 ("\xe2\x86\x92"), { cardArea (slot).getRight(), cardArea (slot).getCentreY() - 6.0f, 12.0f, 12.0f },
                               juce::Justification::centred);
    }

    FxLook::smallText (g, chain.isEmpty() ? juce::String ("all engines off") : chain, { screen.getRight() - 250.0f, screen.getY() + 4.0f, 240.0f, 14.0f },
                       juce::Justification::centredRight, FxLook::violet);

    // Le frecce sotto la scheda scelta
    const auto card = cardArea (slotOf (chosen));
    const auto arrows = juce::Rectangle<float> (card.getX(), card.getBottom() + 2.0f, card.getWidth(), 14.0f);
    g.setColour (slotOf (chosen) > 0 ? FxLook::text : FxLook::edge);
    g.setFont (juce::FontOptions (15.0f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xb9"), arrows.withWidth (22.0f), juce::Justification::centred, false);
    g.setColour (slotOf (chosen) < LofiProcessor::numEngines - 1 ? FxLook::text : FxLook::edge);
    g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"), arrows.withTrimmedLeft (arrows.getWidth() - 22.0f), juce::Justification::centred, false);
    FxLook::smallText (g, "move", arrows, juce::Justification::centred);

    paintPresets (g);

    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (142, 12.0f, (float) editorWidth - 12.0f);

    // La linguetta col nome del motore scelto, in verticale
    const auto tab = juce::Rectangle<float> (12.0f, 150.0f, 26.0f, 78.0f);
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (tab, 4.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (tab, 4.0f), juce::PathStrokeType (1.0f));
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, tab.getCentreX(), tab.getCentreY()));
        g.setColour (isOn (chosen) ? FxLook::red : FxLook::dim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (LofiProcessor::engineName (chosen).toUpperCase(), juce::Rectangle<float> (78.0f, 26.0f).withCentre (tab.getCentre()), juce::Justification::centred, false);
    }

    if (chosen == Engine::erosion)
    {
        FxLook::smallText (g, "TYPE", { 46.0f, 146.0f, 64.0f, 12.0f }, juce::Justification::centred);
        const auto which = (NoiseType) juce::jlimit (0, LofiProcessor::numTypes - 1, (int) value ("erosionType"));
        FxLook::smallText (g, LofiProcessor::typeName (which), { 46.0f, 212.0f, 64.0f, 14.0f }, juce::Justification::centred, FxLook::text);
    }
}

void LofiEditor::paintCard (juce::Graphics& g, int slot, Engine engine)
{
    const auto area = cardArea (slot);
    const auto on = isOn (engine);
    const auto shape = FxLook::chamfered (area, 6.0f);
    g.setColour (juce::Colour (0xff0d0e12));
    g.fillPath (shape);

    // Le righe orizzontali, come un vecchio schermo
    const auto inside = area.reduced (1.0f).withTrimmedTop (17.0f).withTrimmedBottom (15.0f);
    g.setColour ((on ? FxLook::violet : FxLook::dim).withAlpha (on ? 0.08f : 0.04f));

    for (auto y = inside.getY() + 2.0f; y < inside.getBottom(); y += 4.0f)
        g.drawHorizontalLine ((int) y, inside.getX(), inside.getRight());

    const auto light = on ? 1.0f : 0.25f;

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (inside.toNearestInt());

        switch (engine)
        {
            case Engine::redux:   paintRedux (g, inside, light); break;
            case Engine::vinyl:   paintVinyl (g, inside, light); break;
            case Engine::erosion: paintErosion (g, inside, light); break;
        }
    }

    g.setColour (chosen == engine ? FxLook::red : FxLook::edge);
    g.strokePath (shape, juce::PathStrokeType (chosen == engine ? 1.4f : 1.0f));

    // La luce (acceso o spento), il nome, il posto nella catena, il riassunto
    const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ area.getX() + 12.0f, area.getY() + 9.0f });

    if (on)
    {
        g.setColour (FxLook::red.withAlpha (0.3f));
        g.fillEllipse (led.expanded (3.0f));
    }

    g.setColour (on ? FxLook::red : juce::Colour (0xff3a1d20));
    g.fillEllipse (led);
    g.setColour (on ? FxLook::text : FxLook::dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (LofiProcessor::engineName (engine).toUpperCase(), juce::Rectangle<float> (area.getX() + 22.0f, area.getY() + 2.0f, 90.0f, 14.0f),
                juce::Justification::centredLeft, false);
    FxLook::smallText (g, juce::String (slot + 1), { area.getRight() - 20.0f, area.getY() + 2.0f, 12.0f, 14.0f }, juce::Justification::centredRight);
    FxLook::smallText (g, summary (engine), { area.getX() + 4.0f, area.getBottom() - 15.0f, area.getWidth() - 8.0f, 13.0f }, juce::Justification::centred,
                       on ? FxLook::violetLight : FxLook::dim);
}

// Redux: un'onda a gradini, tanto più larghi quanto meno campioni, tanto più alti quanto meno bit
void LofiEditor::paintRedux (juce::Graphics& g, juce::Rectangle<float> area, float light)
{
    const auto rateRatio = (float) lofi.getSampleRate() > 0.0f ? lofi.getSampleRate() / std::max (1.0, (double) lofi.effectiveRate()) : 1.0;
    const auto stepPx = juce::jlimit (1.0f, 24.0f, (float) rateRatio * 1.2f);
    const auto levels = juce::jlimit (2.0f, 40.0f, std::pow (2.0f, (lofi.effectiveBits() - 1.0f) * 0.45f));
    const auto centreY = area.getCentreY();
    const auto height = area.getHeight() * 0.4f;
    juce::Path wave, smooth;

    for (auto x = 0.0f; x <= area.getWidth() - 8.0f; x += 1.0f)
    {
        const auto t = (x + time * 30.0f) / 18.0f;
        const auto held = std::floor ((x + time * 30.0f) / stepPx) * stepPx / 18.0f;
        const auto v = std::round (std::sin (held) * levels) / levels;
        const juce::Point<float> point { area.getX() + 4.0f + x, centreY - v * height };
        const juce::Point<float> clean { area.getX() + 4.0f + x, centreY - std::sin (t) * height };

        if (x == 0.0f)
        {
            wave.startNewSubPath (point);
            smooth.startNewSubPath (clean);
        }
        else
        {
            wave.lineTo (point);
            smooth.lineTo (clean);
        }
    }

    g.setColour (FxLook::dim.withAlpha (0.3f * light));
    g.strokePath (smooth, juce::PathStrokeType (1.0f));
    FxLook::strokeGlowing (g, wave, FxLook::violetLight.withAlpha (light), 1.2f);
}

// Vinyl: i solchi del disco, l'onda che ondeggia con Wow e Flutter, le scintille dei crepitii e della polvere
void LofiEditor::paintVinyl (juce::Graphics& g, juce::Rectangle<float> area, float light)
{
    const auto centre = juce::Point<float> (area.getCentreX(), area.getBottom() + 44.0f);

    for (auto radius = 46.0f; radius < 92.0f; radius += 5.0f)
    {
        juce::Path groove;
        groove.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, -1.2f, 1.2f, true);
        g.setColour (FxLook::violet.withAlpha (0.25f * light));
        g.strokePath (groove, juce::PathStrokeType (1.0f));
    }

    const auto wowAmount = value ("wow"), flutterAmount = value ("flutter");
    const auto phase = lofi.getWowPhase() * juce::MathConstants<float>::twoPi;
    juce::Path wave;

    for (auto x = 0.0f; x <= area.getWidth() - 8.0f; x += 1.0f)
    {
        const auto bend = 7.0f * wowAmount * std::sin (phase + x / 30.0f) + 2.0f * flutterAmount * std::sin (x / 3.0f + time * 9.0f);
        const auto y = area.getCentreY() - 6.0f + std::sin (x / 5.0f) * 4.0f + bend;

        if (x == 0.0f)
            wave.startNewSubPath (area.getX() + 4.0f, y);
        else
            wave.lineTo (area.getX() + 4.0f + x, y);
    }

    FxLook::strokeGlowing (g, wave, FxLook::magenta.withAlpha (light), 1.1f);

    for (const auto& spark : sparks)
    {
        const auto at = area.getTopLeft() + spark.at.toFloat() * juce::Point<float> (area.getWidth(), area.getHeight());
        const auto size = spark.big ? 3.0f : 1.6f;
        g.setColour ((spark.big ? juce::Colours::white : FxLook::violetLight).withAlpha (spark.life * light));
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (at));
    }
}

// Erosion: la zona dello spettro dove rosicchia (si muove con Mod), con i granelli del rumore dentro
void LofiEditor::paintErosion (juce::Graphics& g, juce::Rectangle<float> area, float light)
{
    const auto xFor = [area] (float hz) { return area.getX() + area.getWidth() * std::log (hz / 50.0f) / std::log (15000.0f / 50.0f); };
    const auto hz = isOn (Engine::erosion) ? lofi.getErosionHz() : value ("frequency");
    const auto halfWidth = value ("width") * 0.5f;
    const auto amount = juce::jlimit (0.15f, 1.0f, value ("depth") + value ("erosionNoise") * 0.5f);
    const auto low = xFor (hz / std::pow (2.0f, halfWidth)), high = xFor (hz * std::pow (2.0f, halfWidth));
    const auto bottom = area.getBottom() - 2.0f;
    const auto top = area.getY() + 4.0f;

    juce::Path hill;
    hill.startNewSubPath (area.getX(), bottom);

    for (auto x = area.getX(); x <= area.getRight(); x += 1.0f)
    {
        const auto distance = (x - xFor (hz)) / std::max (4.0f, (high - low) * 0.5f);
        hill.lineTo (x, bottom - (bottom - top) * amount * std::exp (-distance * distance));
    }

    hill.lineTo (area.getRight(), bottom);
    hill.closeSubPath();
    g.setColour (FxLook::magenta.withAlpha (0.18f * light));
    g.fillPath (hill);
    FxLook::strokeGlowing (g, hill, FxLook::magenta.withAlpha (0.8f * light), 1.0f);

    const auto grains = (int) (12.0f + 50.0f * amount * lofi.getGrain());
    juce::Random dots ((juce::int64) (time * 20.0f));

    for (int i = 0; i < grains; ++i)
    {
        const auto x = low + (high - low) * dots.nextFloat();
        const auto y = bottom - (bottom - top) * amount * dots.nextFloat();
        g.setColour (FxLook::violetLight.withAlpha (dots.nextFloat() * light));
        g.fillRect (x, y, 1.5f, 1.5f);
    }
}

void LofiEditor::paintPresets (juce::Graphics& g)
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

    const auto name = lofi.parameters.state.getProperty ("startingPoint").toString();
    g.setColour (FxLook::magenta);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (name.isEmpty() ? juce::String ("STARTING POINTS") : name.toUpperCase(), area.reduced (24.0f, 0.0f), juce::Justification::centred, true);
}

juce::String LofiEditor::summary (Engine engine) const
{
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");

    switch (engine)
    {
        case Engine::redux:
            return juce::String (lofi.effectiveBits(), 1) + " bit" + dot + EqFilters::hzText (lofi.effectiveRate());

        case Engine::vinyl:
            return "Wear " + juce::String (juce::roundToInt (value ("wear") * 100.0f)) + dot + "Age " + juce::String (juce::roundToInt (value ("age") * 100.0f));

        case Engine::erosion:
            return LofiProcessor::typeName ((NoiseType) juce::jlimit (0, LofiProcessor::numTypes - 1, (int) value ("erosionType"))) + dot
                 + EqFilters::hzText (value ("frequency"));
    }

    return {};
}

//==============================================================================

void LofiEditor::timerCallback()
{
    time += 1.0f / 30.0f;

    for (auto& spark : sparks)
        spark.life *= 0.8f;

    sparks.erase (std::remove_if (sparks.begin(), sparks.end(), [] (const Spark& spark) { return spark.life < 0.05f; }), sparks.end());

    const auto add = [this] (int count, bool big)
    {
        for (int i = 0; i < std::min (count, 12) && sparks.size() < 60; ++i)
            sparks.push_back ({ { random.nextFloat(), random.nextFloat() }, 1.0f, big });
    };

    const auto crackles = lofi.getCrackles(), dusts = lofi.getDust();
    add (crackles - seenCrackles, false);
    add (dusts - seenDust, true);
    seenCrackles = crackles;
    seenDust = dusts;

    updateButtons();
    repaint();
}

void LofiEditor::updateButtons()
{
    const auto which = juce::jlimit (0, LofiProcessor::numTypes - 1, (int) value ("erosionType"));

    for (int i = 0; i < LofiProcessor::numTypes; ++i)
        typeButtons[(size_t) i].setToggleState (i == which, juce::dontSendNotification);
}

void LofiEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = lofi.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    updateButtons();
    repaint();
}

void LofiEditor::setOn (Engine engine, bool shouldBeOn)
{
    setValue (LofiProcessor::onId (engine), shouldBeOn ? 1.0f : 0.0f);
}

void LofiEditor::move (Engine engine, int direction)
{
    auto engines = LofiProcessor::orderOf ((int) value ("order"));
    const auto slot = slotOf (engine);
    const auto other = slot + direction;

    if (other < 0 || other >= LofiProcessor::numEngines)
        return;

    std::swap (engines[(size_t) slot], engines[(size_t) other]);
    setValue ("order", (float) LofiProcessor::orderFor (engines));
}

void LofiEditor::stepPreset (int direction)
{
    const auto& points = LofiProcessor::startingPoints();
    const auto name = lofi.parameters.state.getProperty ("startingPoint").toString();
    auto index = direction > 0 ? -1 : 0;

    for (int i = 0; i < (int) points.size(); ++i)
        if (points[(size_t) i].name == name)
            index = i;

    index = (index + direction + (int) points.size()) % (int) points.size();
    lofi.applyStartingPoint (points[(size_t) index]);
    repaint();
}

void LofiEditor::showMenu()
{
    juce::Component::SafePointer<LofiEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : LofiProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : LofiProcessor::startingPoints())
                    if (each.name == name)
                    {
                        safe->lofi.applyStartingPoint (each);
                        safe->repaint();
                    }
        });

    menu.addSectionHeader ("Engines");

    for (int i = 0; i < LofiProcessor::numEngines; ++i)
    {
        const auto engine = (Engine) i;
        const auto on = isOn (engine);
        juce::PopupMenu sub;
        sub.addItem ("Show its knobs", [safe, engine] { if (safe) safe->select (engine); });
        sub.addItem (on ? "Switch off" : "Switch on", [safe, engine, on] { if (safe) safe->setOn (engine, ! on); });
        sub.addItem ("Move earlier", slotOf (engine) > 0, false, [safe, engine] { if (safe) safe->move (engine, -1); });
        sub.addItem ("Move later", slotOf (engine) < LofiProcessor::numEngines - 1, false, [safe, engine] { if (safe) safe->move (engine, 1); });
        menu.addSubMenu (LofiProcessor::engineName (engine) + (on ? "" : " (off)"), sub);
    }

    juce::PopupMenu orders;
    const auto current = (int) value ("order");

    for (int i = 0; i < LofiProcessor::numOrders; ++i)
        orders.addItem (LofiProcessor::orderName (i), true, i == current, [safe, i] { if (safe) safe->setValue ("order", (float) i); });

    menu.addSubMenu ("Order", orders);

    juce::PopupMenu types;
    const auto type = (int) value ("erosionType");

    for (int i = 0; i < LofiProcessor::numTypes; ++i)
        types.addItem (LofiProcessor::typeName ((NoiseType) i), true, i == type, [safe, i] { if (safe) safe->setValue ("erosionType", (float) i); });

    menu.addSubMenu ("Erosion type", types);
    menu.addSeparator();
    const auto automatic = value ("autoGain") > 0.5f;
    menu.addItem ("Auto gain", true, automatic, [safe, automatic] { if (safe) safe->setValue ("autoGain", automatic ? 0.0f : 1.0f); });
    menu.addItem ("Output back to 0 dB", [safe] { if (safe) safe->setValue ("output", 0.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

void LofiEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto at = event.position;
    juce::String tip;

    for (int slot = 0; slot < LofiProcessor::numEngines; ++slot)
        if (cardArea (slot).contains (at))
        {
            const auto engine = LofiProcessor::orderOf ((int) value ("order"))[(size_t) slot];
            tip = juce::Rectangle<float> (cardArea (slot).getX(), cardArea (slot).getY(), 24.0f, 20.0f).contains (at)
                      ? "The light switches " + LofiProcessor::engineName (engine) + " on or off"
                      : "Click: the knobs of " + LofiProcessor::engineName (engine) + " below. Right-click: all the commands";
        }

    const auto card = cardArea (slotOf (chosen));

    if (juce::Rectangle<float> (card.getX(), card.getBottom(), card.getWidth(), 18.0f).contains (at))
        tip = "Move " + LofiProcessor::engineName (chosen) + " earlier or later in the chain";

    if (presetArea.toFloat().contains (at))
        tip = "The starting points: the arrows step through them, a click on the name shows them all";

    setTooltip (tip);
}

void LofiEditor::mouseDown (const juce::MouseEvent& event)
{
    const auto at = event.position;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    // Le frecce della scheda scelta
    const auto card = cardArea (slotOf (chosen));
    const auto arrows = juce::Rectangle<float> (card.getX(), card.getBottom(), card.getWidth(), 18.0f);

    if (arrows.contains (at))
    {
        if (at.x < arrows.getX() + 26.0f)
            move (chosen, -1);
        else if (at.x > arrows.getRight() - 26.0f)
            move (chosen, 1);

        return;
    }

    for (int slot = 0; slot < LofiProcessor::numEngines; ++slot)
        if (cardArea (slot).contains (at))
        {
            const auto engine = LofiProcessor::orderOf ((int) value ("order"))[(size_t) slot];

            if (juce::Rectangle<float> (cardArea (slot).getX(), cardArea (slot).getY(), 24.0f, 20.0f).contains (at))
                setOn (engine, ! isOn (engine));

            select (engine);
            return;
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
