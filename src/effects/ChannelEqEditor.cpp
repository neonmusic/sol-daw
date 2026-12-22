#include "ChannelEqEditor.h"

namespace
{
    constexpr int editorWidth = 488, editorHeight = 236;
    constexpr float graphRange = 16.0f;

    // Il colore di ogni parte, come le bande dell'EQ: Low cut, Low, Mid, High
    juce::Colour partColour (int part)
    {
        return EqLook::bandColour (std::array<int, 4> { 0, 1, 4, 6 }[(size_t) juce::jlimit (0, 3, part)]);
    }
}

ChannelEqEditor::ChannelEqEditor (ChannelEqProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), channelEq (processorToShow),
      low (processorToShow.parameters, "low", "Low"),
      midFrequency (processorToShow.parameters, "midFreq", "Mid freq"),
      mid (processorToShow.parameters, "mid", "Mid"),
      high (processorToShow.parameters, "high", "High"),
      output (processorToShow.parameters, "output", "Output"),
      lowCut (processorToShow.parameters, "lowCut", "80 Hz")
{
    for (auto* component : std::initializer_list<juce::Component*> { &low, &midFrequency, &mid, &high, &output, &lowCut })
        addAndMakeVisible (*component);

    lowCut.setTooltip ("Low cut: removes the rumble below 80 Hz (on almost everything except kick and bass)");
    low.setTooltip ("The lows (shelf at 100 Hz): body and weight. Pushed hard, it keeps them full without mud");
    midFrequency.setTooltip ("Where the Mid works: 120 Hz to 7.5 kHz (also: drag the M dot left or right)");
    mid.setTooltip ("Raises or lowers the mids: a gentle move is wide, a big one gets narrow and precise");
    high.setTooltip ("The highs (shelf at 7 kHz): pushed, they become air instead of harshness");
    output.setTooltip ("The volume after the EQ (also: drag the arrow on the OUT meter)");

    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

ChannelEqEditor::~ChannelEqEditor()
{
    stopTimer();
}

void ChannelEqEditor::resized()
{
    graphArea = { 8, 8, 416, 128 };
    outMeter = { 432, 8, 50, 220 };
    lowCut.setBounds (12, 166, 54, 24);

    auto x = 72;

    for (auto* knob : { &low, &midFrequency, &mid, &high, &output })
    {
        knob->setBounds (x, 144, 66, 84);
        x += 70;
    }
}

EqLook::Plot ChannelEqEditor::plot() const
{
    return { graphArea.toFloat().reduced (2.0f), graphRange };
}

bool ChannelEqEditor::analyzerOn() const
{
    return channelEq.parameters.state.getProperty ("analyzer", true);
}

juce::Point<float> ChannelEqEditor::dotPosition (Target dot) const
{
    const auto p = plot();
    const auto value = [this] (const char* id) { return channelEq.parameters.getRawParameterValue (id)->load(); };

    switch (dot)
    {
        case Target::low:  return { p.x (ChannelEqProcessor::lowHz), p.y (value ("low")) };
        case Target::mid:  return { p.x (value ("midFreq")), p.y (value ("mid")) };
        case Target::high: return { p.x (ChannelEqProcessor::highHz), p.y (value ("high")) };
        case Target::none:
        case Target::outputArrow:
        case Target::graph: break;
    }

    return {};
}

juce::RangedAudioParameter* ChannelEqEditor::gainParameter (Target dot) const
{
    return channelEq.parameters.getParameter (dot == Target::low ? "low" : (dot == Target::mid ? "mid" : "high"));
}

//==============================================================================

void ChannelEqEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());
    FxLook::paintWell (g, graphArea.toFloat());
    FxLook::smallText (g, "LOW CUT", { 8.0f, 146.0f, 62.0f, 14.0f }, juce::Justification::centred);

    {
        const auto p = plot();
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (graphArea.reduced (1));
        EqLook::paintGrid (g, p);

        if (analyzerOn())
            spectrum.paint (g, p.area);

        const auto rate = channelEq.getSampleRate() > 0.0 ? channelEq.getSampleRate() : 48000.0;
        const auto cutting = channelEq.parameters.getRawParameterValue ("lowCut")->load() > 0.5f;
        std::array<EqFilters::Design, 4> designs;

        for (int part = 0; part < 4; ++part)
            designs[(size_t) part] = channelEq.designOf (part);

        for (int part = cutting ? 0 : 1; part < 4; ++part)
            EqLook::paintBandGlow (g, p, [&designs, part, rate] (double hz) { return (float) designs[(size_t) part].decibels (hz, rate); },
                                   partColour (part));

        const auto curve = EqLook::curvePath (p, [&] (double hz)
        {
            auto total = 0.0;

            for (int part = cutting ? 0 : 1; part < 4; ++part)
                total += designs[(size_t) part].decibels (hz, rate);

            return (float) total;
        });

        FxLook::strokeGlowing (g, curve, FxLook::red, 1.8f);

        const std::array<std::pair<Target, const char*>, 3> dots { std::pair { Target::low, "L" }, std::pair { Target::mid, "M" },
                                                                   std::pair { Target::high, "H" } };

        for (size_t i = 0; i < dots.size(); ++i)
        {
            const auto [dot, label] = dots[i];
            const auto active = hovered == dot || dragging == dot;
            EqLook::paintDot (g, dotPosition (dot), partColour ((int) i + 1), label, true, active, active);
        }

        // Mentre trascini, il valore
        if (dragging == Target::low || dragging == Target::mid || dragging == Target::high)
        {
            juce::String info;
            const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");

            if (dragging == Target::mid)
                info << "Mid" << dot << channelEq.parameters.getParameter ("midFreq")->getCurrentValueAsText() << dot
                     << gainParameter (dragging)->getCurrentValueAsText();
            else
                info << (dragging == Target::low ? "Low" : "High") << dot << gainParameter (dragging)->getCurrentValueAsText();

            const auto box = juce::Rectangle<float> ((float) graphArea.getX() + 6.0f, (float) graphArea.getY() + 5.0f, 160.0f, 18.0f);
            g.setColour (juce::Colour (0xff1f2228).withAlpha (0.9f));
            g.fillRect (box);
            g.setColour (FxLook::violet);
            g.drawRect (box, 1.0f);
            FxLook::smallText (g, info, box.reduced (6.0f, 0.0f), juce::Justification::centredLeft, FxLook::text);
        }
    }

    const auto outputDb = channelEq.parameters.getRawParameterValue ("output")->load();
    FxLook::Meter::paint (g, outMeter, "OUT", channelEq.getLevel (0), channelEq.getLevel (1), outputDb, false,
                          dragging == Target::outputArrow || hovered == Target::outputArrow);

    if (dragging == Target::outputArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, outputDb, "Output " + channelEq.parameters.getParameter ("output")->getCurrentValueAsText());
}

void ChannelEqEditor::timerCallback()
{
    if (analyzerOn())
        spectrum.update (channelEq.getSpectrum(), channelEq.getSampleRate());

    repaint();
}

//==============================================================================

void ChannelEqEditor::setValue (juce::RangedAudioParameter* target, float plainValue)
{
    if (target == nullptr)
        return;

    target->beginChangeGesture();
    target->setValueNotifyingHost (target->convertTo0to1 (plainValue));
    target->endChangeGesture();
    repaint();
}

void ChannelEqEditor::showMenu (Target target)
{
    juce::Component::SafePointer<ChannelEqEditor> safe (this);
    juce::PopupMenu menu;

    if (target == Target::low || target == Target::mid || target == Target::high)
    {
        menu.addItem ("Back to 0 dB", true, false, [safe, target] { if (safe) safe->setValue (safe->gainParameter (target), 0.0f); });
        menu.addSeparator();
    }

    const auto cutting = channelEq.parameters.getRawParameterValue ("lowCut")->load() > 0.5f;
    menu.addItem ("Low cut (80 Hz)", true, cutting, [safe, cutting] { if (safe) safe->setValue (safe->channelEq.parameters.getParameter ("lowCut"), cutting ? 0.0f : 1.0f); });
    menu.addItem ("Analyzer", true, analyzerOn(), [safe]
    {
        if (safe)
            safe->channelEq.parameters.state.setProperty ("analyzer", ! safe->analyzerOn(), nullptr);
    });
    menu.addSeparator();
    menu.addItem ("Output back to 0 dB", true, false, [safe] { if (safe) safe->setValue (safe->channelEq.parameters.getParameter ("output"), 0.0f); });
    menu.addItem ("Make it all flat", true, false, [safe]
    {
        if (safe)
            for (auto* id : { "low", "mid", "high" })
                safe->setValue (safe->channelEq.parameters.getParameter (id), 0.0f);
    });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

ChannelEqEditor::Target ChannelEqEditor::targetAt (juce::Point<float> point) const
{
    const auto outputDb = channelEq.parameters.getRawParameterValue ("output")->load();

    if (FxLook::Meter::grip (outMeter, false, outputDb).contains (point))
        return Target::outputArrow;

    if (! graphArea.toFloat().contains (point))
        return Target::none;

    for (auto dot : { Target::mid, Target::low, Target::high })
        if (dotPosition (dot).getDistanceFrom (point) < 10.0f)
            return dot;

    return Target::graph;
}

void ChannelEqEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::mid ? juce::MouseCursor::DraggingHandCursor
                  : (now == Target::low || now == Target::high || now == Target::outputArrow) ? juce::MouseCursor::UpDownResizeCursor
                                                                                              : juce::MouseCursor::NormalCursor);
    setTooltip (now == Target::low  ? "Low: drag up or down (double-click: back to 0 dB)"
              : now == Target::mid  ? "Mid: drag it (left-right: frequency, up-down: gain); double-click: back to 0 dB"
              : now == Target::high ? "High: drag up or down (double-click: back to 0 dB)"
              : now == Target::outputArrow ? "Output: drag up or down (double-click: back to 0 dB)"
              : now == Target::graph ? "Right-click: low cut, analyzer, reset" : juce::String());
    repaint();
}

void ChannelEqEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ChannelEqEditor::mouseDown (const juce::MouseEvent& event)
{
    const auto target = targetAt (event.position);
    dragging = Target::none;

    if (event.mods.isPopupMenu())
    {
        if (target != Target::none && target != Target::outputArrow)
            showMenu (target);

        return;
    }

    if (target == Target::low || target == Target::mid || target == Target::high)
    {
        dragging = target;
        dragOffset = dotPosition (target) - event.position;
        gainParameter (target)->beginChangeGesture();

        if (target == Target::mid)
            channelEq.parameters.getParameter ("midFreq")->beginChangeGesture();
    }
    else if (target == Target::outputArrow)
    {
        dragging = target;
        channelEq.parameters.getParameter ("output")->beginChangeGesture();
    }
}

void ChannelEqEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging == Target::low || dragging == Target::mid || dragging == Target::high)
    {
        const auto p = plot();
        const auto at = event.position + dragOffset;
        auto* gain = gainParameter (dragging);
        const auto& range = gain->getNormalisableRange();
        gain->setValueNotifyingHost (gain->convertTo0to1 (std::round (juce::jlimit (range.start, range.end, p.db (at.y)) * 10.0f) / 10.0f));

        if (dragging == Target::mid)
        {
            auto* frequency = channelEq.parameters.getParameter ("midFreq");
            frequency->setValueNotifyingHost (frequency->convertTo0to1 ((float) p.hz (at.x)));
        }

        repaint();
    }
    else if (dragging == Target::outputArrow)
    {
        auto* outputParameter = channelEq.parameters.getParameter ("output");
        const auto& range = outputParameter->getNormalisableRange();
        const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
        outputParameter->setValueNotifyingHost (outputParameter->convertTo0to1 (std::round (db * 2.0f) / 2.0f));
        repaint();
    }
}

void ChannelEqEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::low || dragging == Target::mid || dragging == Target::high)
    {
        gainParameter (dragging)->endChangeGesture();

        if (dragging == Target::mid)
            channelEq.parameters.getParameter ("midFreq")->endChangeGesture();
    }
    else if (dragging == Target::outputArrow)
    {
        channelEq.parameters.getParameter ("output")->endChangeGesture();
    }

    dragging = Target::none;
    repaint();
}

void ChannelEqEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    const auto target = targetAt (event.position);

    if (target == Target::low || target == Target::mid || target == Target::high)
        setValue (gainParameter (target), 0.0f);
    else if (target == Target::outputArrow)
        setValue (channelEq.parameters.getParameter ("output"), 0.0f);
}
