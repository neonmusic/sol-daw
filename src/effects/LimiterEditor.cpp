#include "LimiterEditor.h"
#include <numeric>

namespace
{
    constexpr float graphBottomDb = -18.0f; // il grafico va da 0 dB (in alto) a -18 dB (in basso)
    constexpr float streamTarget = -14.0f, clubTarget = -9.0f;

    juce::String lufsText (float value) { return value > -70.0f ? juce::String (value, 1) : juce::String::fromUTF8 ("\xe2\x80\x94"); }
}

LimiterEditor::LimiterEditor (LimiterProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), limiter (processorToShow),
      gainKnob (processorToShow.parameters, "gain", "Gain"),
      attackKnob (processorToShow.parameters, "attack", "Attack"),
      releaseKnob (processorToShow.parameters, "release", "Release"),
      linkKnob (processorToShow.parameters, "link", "Link"),
      saturateKnob (processorToShow.parameters, "saturate", "Saturate"),
      ceilingKnob (processorToShow.parameters, "ceiling", "Ceiling"),
      autoRelease (processorToShow.parameters, "autoRelease", "AUTO"),
      truePeak (processorToShow.parameters, "truePeak", "True peak")
{
    for (auto* component : std::initializer_list<juce::Component*> { &gainKnob, &attackKnob, &releaseKnob, &linkKnob, &saturateKnob, &ceilingKnob,
                                                                     &autoRelease, &truePeak })
        addAndMakeVisible (*component);

    gainKnob.setTooltip ("How much louder: the limiter keeps the peaks under the ceiling");
    attackKnob.setTooltip ("How far ahead it looks: Fast keeps kicks and snares lively, Slow is the smoothest");
    releaseKnob.setTooltip ("How quickly it comes back up after a peak (with AUTO it decides by itself)");
    autoRelease.setTooltip ("AUTO: after a short hit it comes back quickly, when it squeezes for long it comes back slowly (no pumping)");
    linkKnob.setTooltip ("100 %: left and right go down together, the stereo stays still. Lower: each side on its own");
    saturateKnob.setTooltip ("A soft clipper before the limiter: rounds the peaks, louder without squashing, a little grit");
    ceilingKnob.setTooltip ("The ceiling: nothing goes above it (also: drag the arrow on the OUT meter)");
    truePeak.setTooltip ("True peak: also the peaks between samples, the ones that distort MP3s and streaming. Keep it on");

    resetLoudness();
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

LimiterEditor::~LimiterEditor()
{
    stopTimer();
}

//==============================================================================
// Disposizione

void LimiterEditor::resized()
{
    graphArea = { 8, 8, 640, 196 };
    plotArea = graphArea.reduced (2).withTrimmedRight (30);
    reductionMeter = { 654, 8, 40, 220 };
    outMeter = { 698, 8, 50, 220 };
    barArea = { 8, 208, 640, 20 };

    // I comandi stanno sopra il grafico, in basso, in tre riquadri; poi la loudness
    controlBoxes[0] = { 20, 116, 74, 84 };
    controlBoxes[1] = { 100, 116, 280, 84 };
    controlBoxes[2] = { 386, 116, 74, 84 };
    loudnessBox = { 466, 116, 146, 84 };

    gainKnob.setBounds (controlBoxes[0].reduced (4, 3));
    const auto x = controlBoxes[1].getX() + 6;
    attackKnob.setBounds (x, 119, 62, 78);
    releaseKnob.setBounds (x + 68, 119, 62, 78);
    linkKnob.setBounds (x + 136, 119, 62, 78);
    saturateKnob.setBounds (x + 204, 119, 62, 78);
    autoRelease.setBounds (x + 76, 100, 46, 15);
    ceilingKnob.setBounds (controlBoxes[2].reduced (4, 3));
    truePeak.setBounds (barArea.getRight() - 86, barArea.getY() + 1, 84, 18);
}

float LimiterEditor::yFor (float db) const
{
    return juce::jmap (juce::jlimit (graphBottomDb, 0.0f, db), 0.0f, graphBottomDb, (float) plotArea.getY(), (float) plotArea.getBottom());
}

//==============================================================================
// Disegno

void LimiterEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());
    paintGraph (g);

    // I riquadri dei comandi, un po' trasparenti sopra il grafico
    for (const auto& box : controlBoxes)
    {
        const auto shape = FxLook::chamfered (box.toFloat(), 6.0f);
        g.setColour (FxLook::panel.withAlpha (0.88f));
        g.fillPath (shape);
        g.setColour (FxLook::edge);
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    paintLoudness (g);
    paintReductionMeter (g);

    const auto ceilingDb = limiter.parameters.getRawParameterValue ("ceiling")->load();
    FxLook::Meter::paint (g, outMeter, "OUT", limiter.getLevel (0), limiter.getLevel (1), ceilingDb, false,
                          dragging == Target::ceilingArrow || hovered == Target::ceilingArrow);

    if (dragging == Target::ceilingArrow)
        FxLook::Meter::paintDragLabel (g, outMeter, false, ceilingDb, "Ceiling " + limiter.parameters.getParameter ("ceiling")->getCurrentValueAsText());

    paintBar (g);
}

void LimiterEditor::paintGraph (juce::Graphics& g)
{
    FxLook::paintWell (g, graphArea.toFloat());
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (graphArea.reduced (1));

    const auto plot = plotArea.toFloat();
    const auto count = LimiterProcessor::historySize;
    const auto x = [&plot, count] (int index) { return plot.getX() + plot.getWidth() * (float) index / (float) (count - 1); };

    // La scala
    for (int db = 0; db >= (int) graphBottomDb; db -= 3)
    {
        const auto y = yFor ((float) db);
        g.setColour (juce::Colour (0xff1a1d22));
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        FxLook::smallText (g, juce::String (db), { plot.getRight() + 2.0f, y - 6.0f, 26.0f, 12.0f }, juce::Justification::centredRight);
    }

    // I riferimenti della loudness, sulla scala
    for (auto [db, text] : { std::pair { streamTarget, "stream" }, std::pair { clubTarget, "club" } })
        FxLook::smallText (g, text, { plot.getRight() - 44.0f, yFor (db) - 12.0f, 42.0f, 11.0f }, juce::Justification::centredRight,
                           FxLook::magenta.withAlpha (0.6f));

    const auto line = [&] (LimiterProcessor::History which)
    {
        juce::Path path;

        for (int i = 0; i < count; ++i)
        {
            const juce::Point<float> point { x (i), yFor (limiter.getHistory (which, i)) };

            if (i == 0)
                path.startNewSubPath (point);
            else
                path.lineTo (point);
        }

        return path;
    };

    using History = LimiterProcessor::History;

    // Quello che entra (grigio) e quello che esce (violetto, pieno)
    g.setColour (FxLook::text.withAlpha (0.35f));
    g.strokePath (line (History::input), juce::PathStrokeType (1.0f));

    const auto out = line (History::output);
    juce::Path fill (out);
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (FxLook::magenta.withAlpha (0.32f), 0.0f, plot.getY(), FxLook::violetDark.withAlpha (0.05f), 0.0f, plot.getBottom(), false));
    g.fillPath (fill);
    FxLook::strokeGlowing (g, out, FxLook::violetLight, 1.1f);

    // La riduzione: scende dall'alto, rossa
    juce::Path reduction;
    reduction.startNewSubPath (plot.getX(), plot.getY());

    for (int i = 0; i < count; ++i)
        reduction.lineTo (x (i), yFor (-limiter.getHistory (History::reduction, i)));

    juce::Path reductionFill (reduction);
    reductionFill.lineTo (plot.getRight(), plot.getY());
    reductionFill.closeSubPath();
    g.setColour (FxLook::red.withAlpha (0.28f));
    g.fillPath (reductionFill);
    FxLook::strokeGlowing (g, reduction, FxLook::red, 1.3f);

    // La loudness (magenta)
    juce::Path loudnessLine;
    auto started = false;

    for (int i = 0; i < loudnessPoints; ++i)
    {
        const auto value = loudnessHistory[(size_t) ((loudnessWrite + i) % loudnessPoints)];

        if (value < -70.0f)
        {
            started = false;
            continue;
        }

        const juce::Point<float> point { plot.getX() + plot.getWidth() * (float) i / (float) (loudnessPoints - 1), yFor (value) };

        if (! started)
            loudnessLine.startNewSubPath (point);
        else
            loudnessLine.lineTo (point);

        started = true;
    }

    FxLook::strokeGlowing (g, loudnessLine, FxLook::magenta, 1.0f);

    // Il tetto
    const auto ceilingY = yFor (limiter.parameters.getRawParameterValue ("ceiling")->load());
    juce::Path ceilingLine, dashed;
    ceilingLine.startNewSubPath (plot.getX(), ceilingY);
    ceilingLine.lineTo (plot.getRight(), ceilingY);
    const float dashes[] { 3.0f, 3.0f };
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, ceilingLine, dashes, 2);
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillPath (dashed);

    // La legenda, a sinistra in colonna, su un fondo scuro
    const std::array<std::pair<const char*, juce::Colour>, 4> legend { std::pair { "IN", FxLook::text.withAlpha (0.7f) }, std::pair { "OUT", FxLook::violetLight },
                                                                       std::pair { "GR", FxLook::red }, std::pair { "LUFS", FxLook::magenta } };
    const auto legendArea = juce::Rectangle<float> (plot.getX() + 4.0f, plot.getY() + 30.0f, 44.0f, 4.0f * 13.0f + 4.0f);
    g.setColour (FxLook::well.withAlpha (0.75f));
    g.fillRect (legendArea);

    for (size_t i = 0; i < legend.size(); ++i)
    {
        const auto at = juce::Rectangle<float> (legendArea.getX() + 4.0f, legendArea.getY() + 2.0f + (float) i * 13.0f, 40.0f, 12.0f);
        g.setColour (legend[i].second);
        g.fillRect (at.getX(), at.getCentreY() - 1.0f, 8.0f, 2.0f);
        FxLook::smallText (g, legend[i].first, at.withTrimmedLeft (11.0f), juce::Justification::centredLeft, legend[i].second);
    }
}

void LimiterEditor::paintLoudness (juce::Graphics& g)
{
    const auto box = loudnessBox.toFloat();
    const auto shape = FxLook::chamfered (box, 6.0f);
    g.setColour (FxLook::panel.withAlpha (0.88f));
    g.fillPath (shape);
    g.setColour (FxLook::edge);
    g.strokePath (shape, juce::PathStrokeType (1.0f));

    FxLook::smallText (g, "LOUDNESS (LUFS)", { box.getX() + 8.0f, box.getY() + 4.0f, box.getWidth() - 16.0f, 12.0f }, juce::Justification::centredLeft, FxLook::text);

    g.setFont (juce::FontOptions (20.0f));
    g.setColour (FxLook::violetLight);
    g.drawText (lufsText (shortTerm), juce::Rectangle<float> (box.getX(), box.getY() + 18.0f, box.getWidth() * 0.5f, 24.0f), juce::Justification::centred, false);
    g.setColour (hovered == Target::wholeSong ? FxLook::violetLight : FxLook::text);
    g.drawText (lufsText (wholeSong), juce::Rectangle<float> (box.getCentreX(), box.getY() + 18.0f, box.getWidth() * 0.5f, 24.0f), juce::Justification::centred, false);
    FxLook::smallText (g, "now", { box.getX(), box.getY() + 42.0f, box.getWidth() * 0.5f, 11.0f }, juce::Justification::centred);
    FxLook::smallText (g, "whole song", { box.getCentreX(), box.getY() + 42.0f, box.getWidth() * 0.5f, 11.0f }, juce::Justification::centred);

    // Dove sta adesso fra -24 e -6, con i due riferimenti
    const auto bar = juce::Rectangle<float> (box.getX() + 8.0f, box.getY() + 58.0f, box.getWidth() - 16.0f, 6.0f);
    const auto position = [&bar] (float lufs) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (lufs + 24.0f) / 18.0f); };
    g.setColour (FxLook::background);
    g.fillRect (bar);

    if (shortTerm > -70.0f)
    {
        g.setColour (FxLook::violet.withAlpha (0.8f));
        g.fillRect (bar.withRight (position (shortTerm)));
    }

    // I due riferimenti: lo streaming scritto a sinistra della sua tacca, il club a destra
    for (auto lufs : { streamTarget, clubTarget })
    {
        const auto at = position (lufs);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.drawVerticalLine ((int) at, bar.getY() - 2.0f, bar.getBottom() + 2.0f);
    }

    FxLook::smallText (g, "stream -14", { position (streamTarget) - 70.0f, bar.getBottom() + 2.0f, 74.0f, 11.0f }, juce::Justification::centredRight);
    FxLook::smallText (g, "-9 club", { position (clubTarget) - 4.0f, bar.getBottom() + 2.0f, 60.0f, 11.0f }, juce::Justification::centredLeft);
}

void LimiterEditor::paintReductionMeter (juce::Graphics& g)
{
    const auto area = reductionMeter.toFloat();
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("GR", area.withHeight (18.0f), juce::Justification::centred, false);

    const auto bars = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 22.0f, 24.0f, area.getHeight() - 46.0f);
    auto deepest = 0.0f;

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto bar = juce::Rectangle<float> (bars.getX() + (float) channel * 13.0f, bars.getY(), 11.0f, bars.getHeight());
        const auto reduction = limiter.getReduction (channel);
        deepest = std::max (deepest, reduction);
        g.setColour (FxLook::well);
        g.fillRect (bar);
        const auto filled = bar.withHeight (bar.getHeight() * juce::jlimit (0.0f, 1.0f, reduction / -graphBottomDb));
        g.setGradientFill (juce::ColourGradient (FxLook::red.brighter (0.3f), 0.0f, bar.getY(), FxLook::red.darker (0.6f), 0.0f, bar.getBottom(), false));
        g.fillRect (filled);
    }

    const auto box = juce::Rectangle<float> (area.getX() + 2.0f, area.getBottom() - 18.0f, area.getWidth() - 4.0f, 16.0f);
    g.setColour (FxLook::well);
    g.fillRect (box);
    g.setColour (FxLook::edge);
    g.drawRect (box, 1.0f);
    FxLook::smallText (g, deepest > 0.05f ? "-" + juce::String (deepest, 1) : juce::String ("0.0"), box, juce::Justification::centred, FxLook::text);
}

void LimiterEditor::paintBar (juce::Graphics& g)
{
    const auto area = barArea.toFloat();
    g.setColour (juce::Colour (0xff1a1418));
    g.fillPath (FxLook::chamfered (area, 5.0f));
    g.setColour (FxLook::redEdge);
    g.strokePath (FxLook::chamfered (area, 5.0f), juce::PathStrokeType (1.0f));
    g.setColour (FxLook::violetLight);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (summary(), area.withTrimmedLeft (10.0f).withTrimmedRight (96.0f), juce::Justification::centredLeft, true);
}

juce::String LimiterEditor::summary() const
{
    const auto text = [this] (const char* id) { return limiter.parameters.getParameter (id)->getCurrentValueAsText(); };
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto deepest = std::max (limiter.getReduction (0), limiter.getReduction (1));
    juce::String line;
    line << "Gain " << text ("gain") << dot << "Ceiling " << text ("ceiling") << dot << "Attack " << text ("attack") << dot << "Release "
         << (limiter.parameters.getRawParameterValue ("autoRelease")->load() > 0.5f ? juce::String ("Auto") : text ("release"));

    if (limiter.parameters.getRawParameterValue ("saturate")->load() > 0.005f)
        line << dot << "Saturate " << text ("saturate");

    line << dot << (deepest > 0.05f ? "reducing " + juce::String (deepest, 1) + " dB" : juce::String ("not reducing"));
    line << dot << "Right-click: starting points";
    return line;
}

//==============================================================================

void LimiterEditor::resetLoudness()
{
    steps.clear();
    std::vector<double> discarded;
    limiter.getLoudness().takeSteps (discarded);
    shortTerm = wholeSong = -100.0f;
    loudnessHistory.fill (-100.0f);
}

void LimiterEditor::timerCallback()
{
    // La loudness: "now" sono gli ultimi 3 secondi, "whole song" tutto quello che è passato (senza i silenzi)
    const auto before = steps.size();
    limiter.getLoudness().takeSteps (steps);

    if (steps.size() > before && steps.size() >= 4)
    {
        const auto take = std::min<size_t> (30, steps.size());
        const auto mean = std::accumulate (steps.end() - (std::ptrdiff_t) take, steps.end(), 0.0) / (double) take;
        shortTerm = mean > 1.0e-10 ? (float) (-0.691 + 10.0 * std::log10 (mean)) : -100.0f;
    }

    if (++ticks % 10 == 0)
        if (const auto whole = Loudness::integrated (steps))
            wholeSong = (float) *whole;

    loudnessHistory[(size_t) loudnessWrite] = shortTerm;
    loudnessWrite = (loudnessWrite + 1) % loudnessPoints;

    const auto automatic = limiter.parameters.getRawParameterValue ("autoRelease")->load() > 0.5f;
    releaseKnob.setAlpha (automatic ? 0.45f : 1.0f);
    repaint();
}

void LimiterEditor::setValue (const juce::String& id, float plainValue)
{
    if (auto* parameter = limiter.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
        parameter->endChangeGesture();
    }

    repaint();
}

void LimiterEditor::showMenu()
{
    juce::Component::SafePointer<LimiterEditor> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Starting points");

    for (const auto& point : LimiterProcessor::startingPoints())
        menu.addItem (point.name, [safe, name = point.name]
        {
            if (safe)
                for (const auto& each : LimiterProcessor::startingPoints())
                    if (each.name == name)
                        safe->limiter.applyStartingPoint (each);
        });

    menu.addSeparator();
    menu.addItem ("Measure the loudness again from now", [safe] { if (safe) safe->resetLoudness(); });
    menu.addItem ("Ceiling back to -1 dB", [safe] { if (safe) safe->setValue ("ceiling", -1.0f); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Il mouse

LimiterEditor::Target LimiterEditor::targetAt (juce::Point<float> point) const
{
    if (FxLook::Meter::grip (outMeter, false, limiter.parameters.getRawParameterValue ("ceiling")->load()).contains (point))
        return Target::ceilingArrow;

    if (juce::Rectangle<float> ((float) loudnessBox.getCentreX(), (float) loudnessBox.getY() + 16.0f, (float) loudnessBox.getWidth() * 0.5f, 38.0f).contains (point))
        return Target::wholeSong;

    return Target::none;
}

void LimiterEditor::mouseMove (const juce::MouseEvent& event)
{
    const auto now = targetAt (event.position);

    if (now == hovered)
        return;

    hovered = now;
    setMouseCursor (now == Target::ceilingArrow ? juce::MouseCursor::UpDownResizeCursor
                  : now == Target::wholeSong    ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (now == Target::ceilingArrow ? "Ceiling: drag up or down (double-click: back to -1 dB)"
              : now == Target::wholeSong    ? "The loudness of everything you played: click to measure again from now"
              : graphArea.contains (event.getPosition()) ? "Grey: what comes in. Violet: what comes out. Red: how much the limiter turns down. Magenta: the loudness"
                                                         : juce::String());
    repaint();
}

void LimiterEditor::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Target::none && hovered != Target::none)
    {
        hovered = Target::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void LimiterEditor::mouseDown (const juce::MouseEvent& event)
{
    dragging = Target::none;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    const auto target = targetAt (event.position);

    if (target == Target::ceilingArrow)
    {
        dragging = target;
        limiter.parameters.getParameter ("ceiling")->beginChangeGesture();
    }
    else if (target == Target::wholeSong)
    {
        resetLoudness();
    }
}

void LimiterEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging != Target::ceilingArrow)
        return;

    auto* parameter = limiter.parameters.getParameter ("ceiling");
    const auto& range = parameter->getNormalisableRange();
    const auto db = juce::jlimit (range.start, range.end, FxLook::Meter::dbFor (FxLook::Meter::bars (outMeter, false), event.position.y));
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (std::round (db * 10.0f) / 10.0f));
    repaint();
}

void LimiterEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Target::ceilingArrow)
        limiter.parameters.getParameter ("ceiling")->endChangeGesture();

    dragging = Target::none;
    repaint();
}

void LimiterEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (targetAt (event.position) == Target::ceilingArrow)
        setValue ("ceiling", -1.0f);
}
