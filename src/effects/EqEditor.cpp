#include "EqEditor.h"

namespace
{
    constexpr int editorWidth = 736, editorHeight = 236;
    constexpr int chipTop = 180, chipWidth = 59, chipHeight = 48, chipGap = 4;
    constexpr float dotRadius = 10.0f;

    using EqFilters::Type;

    juce::String typeTip (Type type)
    {
        switch (type)
        {
            case Type::lowCut:    return "Low cut: removes everything below the frequency (rumble, mud)";
            case Type::lowShelf:  return "Low shelf: raises or lowers everything below the frequency";
            case Type::bell:      return "Bell: raises or lowers a band around the frequency (Q: how wide)";
            case Type::notch:     return "Notch: cuts a very narrow band away (a whistle, a hum)";
            case Type::highShelf: return "High shelf: raises or lowers everything above the frequency";
            case Type::highCut:   return "High cut: removes everything above the frequency (hiss, harshness)";
        }

        return {};
    }
}

//==============================================================================
// Un pulsante del tipo di filtro: il disegno della sua curva

class EqEditor::TypeButton final : public juce::Button
{
public:
    explicit TypeButton (Type filterType) : juce::Button (EqFilters::nameOf (filterType)), type (filterType)
    {
        setWantsKeyboardFocus (false);
        setTooltip (typeTip (filterType));
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = FxLook::chamfered (area, 4.0f);
        const auto on = getToggleState();
        g.setColour (on ? FxLook::red.withAlpha (0.35f) : (highlighted ? juce::Colour (0xff1f2228) : FxLook::panel));
        g.fillPath (shape);
        g.setColour (on ? FxLook::red : FxLook::edge);
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto box = area.reduced (12.0f, 5.0f);
        const auto x = [&box] (float t) { return box.getX() + t * box.getWidth(); };
        const auto y = [&box] (float t) { return box.getY() + t * box.getHeight(); };
        juce::Path icon;

        switch (type)
        {
            case Type::lowCut:    icon.startNewSubPath (x (0.0f), y (1.0f)); icon.quadraticTo (x (0.3f), y (0.95f), x (0.45f), y (0.25f)); icon.lineTo (x (1.0f), y (0.25f)); break;
            case Type::highCut:   icon.startNewSubPath (x (0.0f), y (0.25f)); icon.lineTo (x (0.55f), y (0.25f)); icon.quadraticTo (x (0.7f), y (0.95f), x (1.0f), y (1.0f)); break;
            case Type::lowShelf:  icon.startNewSubPath (x (0.0f), y (0.15f)); icon.lineTo (x (0.3f), y (0.15f)); icon.cubicTo (x (0.5f), y (0.15f), x (0.5f), y (0.65f), x (0.7f), y (0.65f)); icon.lineTo (x (1.0f), y (0.65f)); break;
            case Type::highShelf: icon.startNewSubPath (x (0.0f), y (0.65f)); icon.lineTo (x (0.3f), y (0.65f)); icon.cubicTo (x (0.5f), y (0.65f), x (0.5f), y (0.15f), x (0.7f), y (0.15f)); icon.lineTo (x (1.0f), y (0.15f)); break;
            case Type::bell:      icon.startNewSubPath (x (0.0f), y (0.75f)); icon.lineTo (x (0.2f), y (0.75f)); icon.quadraticTo (x (0.5f), y (-0.45f), x (0.8f), y (0.75f)); icon.lineTo (x (1.0f), y (0.75f)); break;
            case Type::notch:     icon.startNewSubPath (x (0.0f), y (0.2f)); icon.lineTo (x (0.38f), y (0.2f)); icon.quadraticTo (x (0.5f), y (2.0f), x (0.62f), y (0.2f)); icon.lineTo (x (1.0f), y (0.2f)); break;
        }

        g.setColour (on ? juce::Colours::white : FxLook::text);
        g.strokePath (icon, juce::PathStrokeType (1.6f));
    }

private:
    const Type type;
};

//==============================================================================

EqEditor::EqEditor (EqProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), eq (processorToShow)
{
    for (int i = 0; i < EqFilters::numTypes; ++i)
    {
        typeButtons[(size_t) i] = std::make_unique<TypeButton> ((Type) i);
        typeButtons[(size_t) i]->onClick = [this, i] { setBandValue ("type", selected, (float) i); };
        addAndMakeVisible (*typeButtons[(size_t) i]);
    }

    const std::array<const char*, 3> slopes { "12 dB", "24 dB", "48 dB" };

    for (int i = 0; i < 3; ++i)
    {
        auto& button = slopeButtons[(size_t) i];
        button.setButtonText (slopes[(size_t) i]);
        button.setTooltip ("How steep the cut is: 12 dB per octave is gentle, 48 is a wall");
        button.onClick = [this, i] { setBandValue ("slope", selected, (float) i); };
        addChildComponent (button);
    }

    const std::array<const char*, 5> places { "Stereo", "L", "R", "Mid", "Side" };
    const std::array<const char*, 5> placeTips { "The band works on both sides", "The band works only on the left", "The band works only on the right",
                                                 "The band works only on the centre (voice, kick, bass)",
                                                 "The band works only on the sides (the width: reverbs, wide synths)" };

    for (int i = 0; i < 5; ++i)
    {
        auto& button = whereButtons[(size_t) i];
        button.setButtonText (places[(size_t) i]);
        button.setTooltip (placeTips[(size_t) i]);
        button.onClick = [this, i] { setBandValue ("where", selected, (float) i); };
        addAndMakeVisible (button);
    }

    listenButton.setTooltip ("Listen: hear only what this band touches (to find the sound that bothers you)");
    listenButton.onClick = [this] { eq.setListenBand (eq.getListenBand() == selected ? -1 : selected); updateButtons(); };
    analyzerButton.setTooltip ("Show the spectrum of the sound coming out (violet)");
    analyzerButton.onClick = [this] { eq.parameters.state.setProperty ("analyzer", ! analyzerOn(), nullptr); updateButtons(); };
    addAndMakeVisible (listenButton);
    addAndMakeVisible (analyzerButton);

    for (auto* button : { &listenButton, &analyzerButton, &slopeButtons[0], &slopeButtons[1], &slopeButtons[2],
                          &whereButtons[0], &whereButtons[1], &whereButtons[2], &whereButtons[3], &whereButtons[4] })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    selectBand (juce::jlimit (0, EqProcessor::numBands - 1, (int) eq.parameters.state.getProperty ("selected", 0)));
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

EqEditor::~EqEditor()
{
    stopTimer();
    eq.setListenBand (-1); // pannello chiuso: si torna a sentire tutto

    for (auto* button : { &listenButton, &analyzerButton, &slopeButtons[0], &slopeButtons[1], &slopeButtons[2],
                          &whereButtons[0], &whereButtons[1], &whereButtons[2], &whereButtons[3], &whereButtons[4] })
        button->setLookAndFeel (nullptr);
}

void EqEditor::selectBand (int band)
{
    selected = juce::jlimit (0, EqProcessor::numBands - 1, band);
    eq.parameters.state.setProperty ("selected", selected, nullptr);

    if (eq.getListenBand() >= 0)
        eq.setListenBand (selected);

    // Le manopole si legano ai parametri della banda scelta
    frequencyKnob = std::make_unique<FxLook::Knob> (eq.parameters, EqProcessor::id ("freq", selected), "Freq");
    gainKnob = std::make_unique<FxLook::Knob> (eq.parameters, EqProcessor::id ("gain", selected), "Gain");
    qKnob = std::make_unique<FxLook::Knob> (eq.parameters, EqProcessor::id ("q", selected), "Q");
    frequencyKnob->setTooltip ("The frequency of the band (also: drag the dot left or right)");
    gainKnob->setTooltip ("How much the band raises or lowers (also: drag the dot up or down)");
    qKnob->setTooltip ("How wide the band is: low = wide and gentle, high = narrow (also: mouse wheel on the dot)");

    for (auto* knob : { frequencyKnob.get(), gainKnob.get(), qKnob.get() })
        addAndMakeVisible (*knob);

    resized();
    updateButtons();
    repaint();
}

//==============================================================================
// Disposizione

void EqEditor::resized()
{
    graphArea = { 8, 8, 500, 166 };
    sideArea = { 516, 8, 156, 220 };
    outMeter = { 680, 8, 50, 220 };

    const auto left = sideArea.getX();

    for (int i = 0; i < EqFilters::numTypes; ++i)
        typeButtons[(size_t) i]->setBounds (left + (i % 3) * 53, 26 + (i / 3) * 23, 50, 20);

    if (frequencyKnob != nullptr)
    {
        frequencyKnob->setBounds (left, 74, 50, 80);
        gainKnob->setBounds (left + 53, 74, 50, 80);
        qKnob->setBounds (left + 106, 74, 50, 80);
    }

    for (int i = 0; i < 3; ++i)
        slopeButtons[(size_t) i].setBounds (left + 53, 90 + i * 21, 50, 18);

    const std::array<int, 5> widths { 40, 24, 24, 32, 32 };
    auto x = left;

    for (int i = 0; i < 5; ++i)
    {
        whereButtons[(size_t) i].setBounds (x, 160, widths[(size_t) i], 18);
        x += widths[(size_t) i] + 1;
    }

    listenButton.setBounds (left, 184, 76, 20);
    analyzerButton.setBounds (left + 80, 184, 76, 20);
}

EqLook::Plot EqEditor::plot() const
{
    return { graphArea.toFloat().reduced (2.0f), scale() };
}

float EqEditor::scale() const
{
    return (float) (int) eq.parameters.state.getProperty ("scale", 12);
}

bool EqEditor::analyzerOn() const
{
    return eq.parameters.state.getProperty ("analyzer", true);
}

juce::Rectangle<int> EqEditor::chipArea (int band) const
{
    return { 8 + band * (chipWidth + chipGap), chipTop, chipWidth, chipHeight };
}

juce::Rectangle<float> EqEditor::scaleButton() const
{
    return { (float) graphArea.getRight() - 56.0f, (float) graphArea.getY() + 5.0f, 50.0f, 16.0f };
}

juce::Point<float> EqEditor::dotPosition (int band) const
{
    const auto settings = eq.settingsOf (band);
    const auto p = plot();
    auto y = p.y (0.0f);

    if (EqFilters::hasGain (settings.type))
        y = p.y (settings.gain);
    else if (EqFilters::isCut (settings.type))
        y = p.y (eq.bandDecibels (band, settings.frequency)); // sulla curva, dove il taglio comincia

    return { p.x (settings.frequency), juce::jlimit (p.area.getY() + 6.0f, p.area.getBottom() - 6.0f, y) };
}

//==============================================================================
// Disegno

void EqEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());
    paintGraph (g);
    paintChips (g);
    paintSide (g);

    const auto outputDb = eq.parameters.getRawParameterValue ("output")->load();
    const auto arrowActive = dragging.kind == Target::Kind::outputArrow || hovered.kind == Target::Kind::outputArrow;
    FxLook::Meter::paint (g, outMeter, "OUT", eq.getLevel (0), eq.getLevel (1), outputDb, false, arrowActive);

    if (dragging.kind == Target::Kind::outputArrow)
        if (auto* output = eq.parameters.getParameter ("output"))
            FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + output->getCurrentValueAsText());
}

void EqEditor::paintGraph (juce::Graphics& g)
{
    FxLook::paintWell (g, graphArea.toFloat());
    const auto p = plot();

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (graphArea.reduced (1));
    EqLook::paintGrid (g, p);

    if (analyzerOn())
        spectrum.paint (g, p.area);

    // Le curve di adesso, una volta sola
    const auto rate = eq.getSampleRate() > 0.0 ? eq.getSampleRate() : 48000.0;
    std::array<EqFilters::Design, EqProcessor::numBands> designs;
    std::array<EqProcessor::BandSettings, EqProcessor::numBands> settings;

    for (int band = 0; band < EqProcessor::numBands; ++band)
    {
        const auto& s = settings[(size_t) band] = eq.settingsOf (band);
        designs[(size_t) band] = EqFilters::design (s.type, rate, s.frequency, EqFilters::hasGain (s.type) ? s.gain : 0.0f, s.q, s.slope);
    }

    for (int band = 0; band < EqProcessor::numBands; ++band)
        if (settings[(size_t) band].on)
            EqLook::paintBandGlow (g, p, [&designs, band, rate] (double hz) { return (float) designs[(size_t) band].decibels (hz, rate); },
                                   EqLook::bandColour (band));

    const auto curve = EqLook::curvePath (p, [&] (double hz)
    {
        auto total = 0.0;

        for (int band = 0; band < EqProcessor::numBands; ++band)
            if (settings[(size_t) band].on)
                total += designs[(size_t) band].decibels (hz, rate);

        return (float) total;
    });

    FxLook::strokeGlowing (g, curve, FxLook::red, 1.8f);

    // I pallini: prima quelli spenti, poi gli accesi, la banda scelta sopra a tutti
    for (auto pass : { 0, 1, 2 })
        for (int band = 0; band < EqProcessor::numBands; ++band)
        {
            const auto& s = settings[(size_t) band];
            const auto isSelected = band == selected;

            if ((pass == 0 && (s.on || isSelected)) || (pass == 1 && (! s.on || isSelected)) || (pass == 2 && ! isSelected))
                continue;

            const auto centre = dotPosition (band);
            const auto isHovered = (hovered.kind == Target::Kind::dot && hovered.band == band) || (dragging.kind == Target::Kind::dot && dragging.band == band);
            EqLook::paintDot (g, centre, EqLook::bandColour (band), juce::String (band + 1), s.on, isSelected, isHovered);

            if (s.where != EqProcessor::Where::stereo)
                FxLook::smallText (g, EqProcessor::whereShort (s.where), { centre.x + 8.0f, centre.y - 16.0f, 12.0f, 12.0f },
                                   juce::Justification::centredLeft, EqLook::bandColour (band));
        }

    // La scala del grafico, in alto a destra (clic: cambia)
    const auto scaleBox = scaleButton();
    g.setColour (hovered.kind == Target::Kind::scale ? juce::Colour (0xff1f2228) : FxLook::panel.withAlpha (0.8f));
    g.fillPath (FxLook::chamfered (scaleBox, 3.0f));
    g.setColour (FxLook::edge);
    g.strokePath (FxLook::chamfered (scaleBox, 3.0f), juce::PathStrokeType (1.0f));
    FxLook::smallText (g, juce::String::fromUTF8 ("\xc2\xb1") + juce::String ((int) scale()) + " dB", scaleBox, juce::Justification::centred, FxLook::text);

    // Mentre trascini un pallino, i suoi valori; mentre ascolti una banda, lo dice
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    juce::String info;

    if (dragging.kind == Target::Kind::dot)
    {
        const auto& s = settings[(size_t) dragging.band];
        info << "Band " << (dragging.band + 1) << dot << EqFilters::hzText (s.frequency);

        if (EqFilters::hasGain (s.type))
            info << dot << (s.gain > 0.05f ? "+" : "") << juce::String (s.gain, 1) << " dB";

        info << dot << "Q " << juce::String (s.q, 2);
    }
    else if (eq.getListenBand() >= 0)
    {
        info << "LISTENING" << dot << "band " << (eq.getListenBand() + 1);
    }

    if (info.isNotEmpty())
    {
        const auto box = juce::Rectangle<float> ((float) graphArea.getX() + 6.0f, (float) graphArea.getY() + 5.0f, 230.0f, 18.0f);
        g.setColour (juce::Colour (0xff1f2228).withAlpha (0.9f));
        g.fillRect (box);
        g.setColour (FxLook::violet);
        g.drawRect (box, 1.0f);
        FxLook::smallText (g, info, box.reduced (6.0f, 0.0f), juce::Justification::centredLeft, FxLook::text);
    }
}

void EqEditor::paintChips (juce::Graphics& g)
{
    for (int band = 0; band < EqProcessor::numBands; ++band)
    {
        const auto area = chipArea (band).toFloat();
        const auto s = eq.settingsOf (band);
        const auto colour = EqLook::bandColour (band);
        const auto isSelected = band == selected;
        const auto isHovered = (hovered.kind == Target::Kind::chip || hovered.kind == Target::Kind::chipPower) && hovered.band == band;
        const auto shape = FxLook::chamfered (area.reduced (0.5f), 5.0f);

        g.setColour (isSelected ? juce::Colour (0xff1f2228) : (isHovered ? juce::Colour (0xff17191d) : juce::Colour (0xff101215)));
        g.fillPath (shape);
        g.setColour (isSelected ? colour : FxLook::edge);
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        // Il quadratino: acceso o spento
        const auto power = juce::Rectangle<float> (area.getX() + 6.0f, area.getY() + 6.0f, 9.0f, 9.0f);

        if (s.on)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.fillRect (power.expanded (2.0f));
        }

        g.setColour (s.on ? colour : FxLook::edge);
        g.fillRect (power);
        g.setColour (s.on ? FxLook::text : FxLook::dim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (juce::String (band + 1), juce::Rectangle<float> (area.getX() + 19.0f, area.getY() + 3.0f, 20.0f, 14.0f), juce::Justification::centredLeft, false);
        FxLook::smallText (g, EqProcessor::whereShort (s.where), { area.getRight() - 16.0f, area.getY() + 3.0f, 12.0f, 14.0f },
                           juce::Justification::centredRight, colour);

        FxLook::smallText (g, EqFilters::nameOf (s.type), { area.getX() + 6.0f, area.getY() + 18.0f, area.getWidth() - 8.0f, 12.0f },
                           juce::Justification::centredLeft, s.on ? colour : FxLook::dim);
        FxLook::smallText (g, EqFilters::hzText (s.frequency), { area.getX() + 6.0f, area.getY() + 31.0f, area.getWidth() - 8.0f, 12.0f },
                           juce::Justification::centredLeft, s.on ? FxLook::text : FxLook::dim.withAlpha (0.7f));
    }
}

void EqEditor::paintSide (juce::Graphics& g)
{
    const auto s = eq.settingsOf (selected);
    const auto left = (float) sideArea.getX();

    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("BAND " + juce::String (selected + 1), juce::Rectangle<float> (left, 6.0f, 60.0f, 16.0f), juce::Justification::centredLeft, false);
    FxLook::smallText (g, EqFilters::nameOf (s.type) + (s.on ? "" : " (off)"), { left + 60.0f, 6.0f, 96.0f, 16.0f },
                       juce::Justification::centredLeft, s.on ? EqLook::bandColour (selected) : FxLook::dim);

    if (s.type == Type::notch)
        FxLook::smallText (g, "no gain", { left + 53.0f, 100.0f, 50.0f, 14.0f }, juce::Justification::centred);
    else if (EqFilters::isCut (s.type))
        FxLook::smallText (g, "Slope", { left + 53.0f, 74.0f, 50.0f, 14.0f }, juce::Justification::centred);

    FxLook::smallText (g, juce::String::fromUTF8 ("Drag the dots \xc2\xb7 wheel: Q"), { left, 208.0f, 156.0f, 10.0f });
    FxLook::smallText (g, "Right-click: more", { left, 218.0f, 156.0f, 10.0f });
}

//==============================================================================

void EqEditor::timerCallback()
{
    if (analyzerOn())
        spectrum.update (eq.getSpectrum(), eq.getSampleRate());

    updateButtons();
    repaint();
}

void EqEditor::updateButtons()
{
    const auto s = eq.settingsOf (selected);

    for (int i = 0; i < EqFilters::numTypes; ++i)
        typeButtons[(size_t) i]->setToggleState ((int) s.type == i, juce::dontSendNotification);

    const auto cut = EqFilters::isCut (s.type);
    const auto slopeIndex = s.slope >= 48 ? 2 : (s.slope >= 24 ? 1 : 0);

    for (int i = 0; i < 3; ++i)
    {
        slopeButtons[(size_t) i].setVisible (cut);
        slopeButtons[(size_t) i].setToggleState (i == slopeIndex, juce::dontSendNotification);
    }

    if (gainKnob != nullptr)
        gainKnob->setVisible (EqFilters::hasGain (s.type));

    for (int i = 0; i < 5; ++i)
        whereButtons[(size_t) i].setToggleState ((int) s.where == i, juce::dontSendNotification);

    listenButton.setToggleState (eq.getListenBand() == selected, juce::dontSendNotification);
    analyzerButton.setToggleState (analyzerOn(), juce::dontSendNotification);
}

//==============================================================================
// I parametri

juce::RangedAudioParameter* EqEditor::parameter (const char* name, int band) const
{
    return eq.parameters.getParameter (EqProcessor::id (name, band));
}

void EqEditor::setValue (juce::RangedAudioParameter* target, float plainValue)
{
    if (target == nullptr)
        return;

    target->beginChangeGesture();
    target->setValueNotifyingHost (target->convertTo0to1 (plainValue));
    target->endChangeGesture();
    repaint();
}

void EqEditor::toggleBand (int band)
{
    setBandValue ("on", band, eq.settingsOf (band).on ? 0.0f : 1.0f);
}

void EqEditor::resetBand (int band)
{
    for (auto* name : { "on", "type", "freq", "gain", "q", "slope", "where" })
        if (auto* target = parameter (name, band))
        {
            target->beginChangeGesture();
            target->setValueNotifyingHost (target->getDefaultValue());
            target->endChangeGesture();
        }

    repaint();
}

void EqEditor::addBandAt (juce::Point<float> point)
{
    // Una banda spenta, prima quelle di mezzo (i Bell)
    for (auto band : { 2, 3, 4, 5, 1, 6, 0, 7 })
        if (! eq.settingsOf (band).on)
        {
            const auto p = plot();
            setBandValue ("type", band, (float) Type::bell);
            setBandValue ("freq", band, (float) p.hz (point.x));
            setBandValue ("gain", band, std::round (juce::jlimit (-p.range, p.range, p.db (point.y)) * 10.0f) / 10.0f);
            setBandValue ("on", band, 1.0f);
            selectBand (band);
            return;
        }
}

//==============================================================================
// I menu del tasto destro

void EqEditor::showBandMenu (int band)
{
    const auto s = eq.settingsOf (band);
    juce::Component::SafePointer<EqEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Band " + juce::String (band + 1));
    menu.addItem ("On", true, s.on, [safe, band] { if (safe) safe->toggleBand (band); });
    menu.addItem ("Listen to this band", true, eq.getListenBand() == band, [safe, band]
    {
        if (safe)
        {
            safe->selectBand (band);
            safe->eq.setListenBand (safe->eq.getListenBand() == band ? -1 : band);
        }
    });
    menu.addSeparator();

    for (int i = 0; i < EqFilters::numTypes; ++i)
        menu.addItem (EqFilters::nameOf ((Type) i), true, (int) s.type == i, [safe, band, i] { if (safe) safe->setBandValue ("type", band, (float) i); });

    if (EqFilters::isCut (s.type))
    {
        juce::PopupMenu slopes;

        for (int i = 0; i < 3; ++i)
            slopes.addItem (juce::String (std::array<int, 3> { 12, 24, 48 }[(size_t) i]) + " dB per octave", true, s.slope == std::array<int, 3> { 12, 24, 48 }[(size_t) i],
                            [safe, band, i] { if (safe) safe->setBandValue ("slope", band, (float) i); });

        menu.addSubMenu ("Slope", slopes);
    }

    juce::PopupMenu places;

    for (int i = 0; i < 5; ++i)
        places.addItem (EqProcessor::whereName ((EqProcessor::Where) i), true, (int) s.where == i,
                        [safe, band, i] { if (safe) safe->setBandValue ("where", band, (float) i); });

    menu.addSubMenu ("Apply to", places);
    menu.addSeparator();

    if (EqFilters::hasGain (s.type))
        menu.addItem ("Make it flat (0 dB)", true, false, [safe, band] { if (safe) safe->setBandValue ("gain", band, 0.0f); });

    menu.addItem ("Reset band", true, false, [safe, band] { if (safe) safe->resetBand (band); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

void EqEditor::showGraphMenu (juce::Point<float> point)
{
    juce::Component::SafePointer<EqEditor> safe (this);
    juce::PopupMenu menu;
    auto anyOff = false;

    for (int band = 0; band < EqProcessor::numBands; ++band)
        anyOff = anyOff || ! eq.settingsOf (band).on;

    menu.addItem ("Add a band here", anyOff, false, [safe, point] { if (safe) safe->addBandAt (point); });
    menu.addSeparator();
    menu.addItem ("Analyzer", true, analyzerOn(), [safe]
    {
        if (safe)
            safe->eq.parameters.state.setProperty ("analyzer", ! safe->analyzerOn(), nullptr);
    });

    juce::PopupMenu scales;

    for (auto range : { 6, 12, 24 })
        scales.addItem (juce::String::fromUTF8 ("\xc2\xb1") + juce::String (range) + " dB", true, (int) scale() == range,
                        [safe, range] { if (safe) safe->eq.parameters.state.setProperty ("scale", range, nullptr); });

    menu.addSubMenu ("Scale", scales);
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", true, false, [safe] { if (safe) safe->setValue (safe->eq.parameters.getParameter ("output"), 0.0f); });
    menu.addItem ("Reset all bands", true, false, [safe]
    {
        if (safe)
            for (int band = 0; band < EqProcessor::numBands; ++band)
                safe->resetBand (band);
    });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

EqEditor::Target EqEditor::targetAt (juce::Point<float> point) const
{
    const auto outputDb = eq.parameters.getRawParameterValue ("output")->load();

    if (FxLook::Meter::grip (outMeter, false, outputDb).contains (point))
        return { Target::Kind::outputArrow, -1 };

    if (graphArea.toFloat().contains (point))
    {
        if (scaleButton().contains (point))
            return { Target::Kind::scale, -1 };

        // La banda scelta per prima (se due pallini si toccano, vince lei), poi le accese
        auto best = -1;
        auto bestDistance = dotRadius;

        for (auto pass : { 0, 1, 2 })
            for (int band = 0; band < EqProcessor::numBands; ++band)
            {
                const auto on = eq.settingsOf (band).on;

                if ((pass == 0 && band != selected) || (pass == 1 && (band == selected || ! on)) || (pass == 2 && (band == selected || on)))
                    continue;

                const auto distance = dotPosition (band).getDistanceFrom (point);

                if (distance < bestDistance && best < 0)
                {
                    best = band;
                    bestDistance = distance;
                }
            }

        if (best >= 0)
            return { Target::Kind::dot, best };

        return { Target::Kind::graph, -1 };
    }

    for (int band = 0; band < EqProcessor::numBands; ++band)
    {
        const auto area = chipArea (band).toFloat();

        if (area.contains (point))
            return { juce::Rectangle<float> (area.getX(), area.getY(), 22.0f, 20.0f).contains (point) ? Target::Kind::chipPower : Target::Kind::chip, band };
    }

    return {};
}

void EqEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now.kind == hovered.kind && now.band == hovered.band)
        return;

    hovered = now;

    switch (now.kind)
    {
        case Target::Kind::dot:
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            setTooltip ("Band " + juce::String (now.band + 1) + ": drag it (left-right: frequency, up-down: gain), mouse wheel: Q, "
                        "double-click: flat, right-click: more");
            break;
        case Target::Kind::outputArrow:
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
            setTooltip ("Output: drag up or down (double-click: back to 0 dB)");
            break;
        case Target::Kind::chip:
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("Band " + juce::String (now.band + 1) + ": click to choose it, right-click: more");
            break;
        case Target::Kind::chipPower:
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("Turn band " + juce::String (now.band + 1) + " on or off");
            break;
        case Target::Kind::scale:
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("How tall the graph is: click to change");
            break;
        case Target::Kind::graph:
            setMouseCursor (juce::MouseCursor::NormalCursor);
            setTooltip ("Double-click: a new band here. Right-click: analyzer, scale, reset");
            break;
        case Target::Kind::none:
            setMouseCursor (juce::MouseCursor::NormalCursor);
            setTooltip ({});
            break;
    }

    repaint();
}

void EqEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging.kind == Target::Kind::none && hovered.kind != Target::Kind::none)
    {
        hovered = {};
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void EqEditor::mouseDown (const juce::MouseEvent& event)
{
    const auto target = targetAt (event.position);
    dragging = {};

    if (event.mods.isPopupMenu())
    {
        if (target.kind == Target::Kind::dot || target.kind == Target::Kind::chip || target.kind == Target::Kind::chipPower)
        {
            selectBand (target.band);
            showBandMenu (target.band);
        }
        else if (target.kind == Target::Kind::graph || target.kind == Target::Kind::scale)
        {
            showGraphMenu (event.position);
        }

        return;
    }

    switch (target.kind)
    {
        case Target::Kind::dot:
        {
            if (target.band != selected)
                selectBand (target.band);

            if (! eq.settingsOf (target.band).on)
                setBandValue ("on", target.band, 1.0f); // trascinare una banda spenta la accende

            dragOffset = dotPosition (target.band) - event.position;
            dragging = target;

            for (auto* name : { "freq", "gain" })
                if (auto* p = parameter (name, target.band))
                    p->beginChangeGesture();
            break;
        }

        case Target::Kind::outputArrow:
            dragging = target;

            if (auto* p = eq.parameters.getParameter ("output"))
                p->beginChangeGesture();
            break;

        case Target::Kind::chip:      selectBand (target.band); break;
        case Target::Kind::chipPower: selectBand (target.band); toggleBand (target.band); break;

        case Target::Kind::scale:
        {
            const auto now = (int) scale();
            eq.parameters.state.setProperty ("scale", now == 6 ? 12 : (now == 12 ? 24 : 6), nullptr);
            repaint();
            break;
        }

        case Target::Kind::graph:
        case Target::Kind::none:
            break;
    }
}

void EqEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging.kind == Target::Kind::dot)
    {
        const auto p = plot();
        const auto at = event.position + dragOffset;
        const auto band = dragging.band;

        if (auto* frequency = parameter ("freq", band))
            frequency->setValueNotifyingHost (frequency->convertTo0to1 ((float) p.hz (juce::jlimit (p.area.getX(), p.area.getRight(), at.x))));

        if (EqFilters::hasGain (eq.settingsOf (band).type))
            if (auto* gain = parameter ("gain", band))
                gain->setValueNotifyingHost (gain->convertTo0to1 (std::round (juce::jlimit (-p.range, p.range, p.db (at.y)) * 10.0f) / 10.0f));

        repaint();
    }
    else if (dragging.kind == Target::Kind::outputArrow)
    {
        if (auto* output = eq.parameters.getParameter ("output"))
        {
            const auto& range = output->getNormalisableRange();
            const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
            output->setValueNotifyingHost (output->convertTo0to1 (std::round (db * 2.0f) / 2.0f)); // a mezzi dB
        }

        repaint();
    }
}

void EqEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging.kind == Target::Kind::dot)
    {
        for (auto* name : { "freq", "gain" })
            if (auto* p = parameter (name, dragging.band))
                p->endChangeGesture();
    }
    else if (dragging.kind == Target::Kind::outputArrow)
    {
        if (auto* p = eq.parameters.getParameter ("output"))
            p->endChangeGesture();
    }

    dragging = {};
    repaint();
}

void EqEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        return;

    const auto target = targetAt (event.position);

    switch (target.kind)
    {
        case Target::Kind::dot:
            // Bell e shelf tornano piatti; tagli e Notch si spengono
            if (EqFilters::hasGain (eq.settingsOf (target.band).type))
                setBandValue ("gain", target.band, 0.0f);
            else
                setBandValue ("on", target.band, 0.0f);
            break;

        case Target::Kind::graph:       addBandAt (event.position); break;
        case Target::Kind::outputArrow: setValue (eq.parameters.getParameter ("output"), 0.0f); break;

        case Target::Kind::none:
        case Target::Kind::chip:
        case Target::Kind::chipPower:
        case Target::Kind::scale:
            break;
    }
}

void EqEditor::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto target = targetAt (event.position);

    if (target.kind != Target::Kind::dot)
    {
        juce::Component::mouseWheelMove (event, wheel);
        return;
    }

    if (target.band != selected)
        selectBand (target.band);

    // Rotellina su: più stretta (Q più alto)
    const auto q = eq.settingsOf (target.band).q * std::exp (wheel.deltaY * 1.5f);
    setBandValue ("q", target.band, juce::jlimit (0.1f, 18.0f, q));
}
