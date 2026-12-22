#include "TimelineRuler.h"
#include "SolColours.h"

TimelineRuler::TimelineRuler (const TimelineView& viewToFollow, const Transport& transportToFollow)
    : view (viewToFollow), transport (transportToFollow)
{
}

void TimelineRuler::setMarker (double beat)
{
    marker = beat;
    repaint();
}

void TimelineRuler::paint (juce::Graphics& g)
{
    const auto height = (float) getHeight();

    g.setGradientFill (SolColours::verticalShade (SolColours::raised, getLocalBounds().toFloat()));
    g.fillAll();

    if (const auto region = getRegion != nullptr ? getRegion() : juce::Range<double>(); ! region.isEmpty())
    {
        const auto regionStartX = view.beatToX (region.getStart());
        const auto regionEndX = view.beatToX (region.getEnd());
        g.setColour (SolColours::accent.withAlpha (0.18f));
        g.fillRect (regionStartX, 0.0f, regionEndX - regionStartX, height);
        g.setColour (SolColours::accent);
        g.fillRect (regionStartX, 0.0f, regionEndX - regionStartX, 2.0f); // linea rossa sopra la zona

        // I bordi che si trascinano hanno una maniglia: una barretta rossa per tutta l'altezza
        if (onRegionStartDragged != nullptr)
            g.fillRect (regionStartX, 0.0f, 3.0f, height);

        if (onRegionEndDragged != nullptr)
            g.fillRect (regionEndX - 3.0f, 0.0f, 3.0f, height);
    }

    // Se le battute sono strette, numera solo una battuta ogni tanto
    const auto pixelsPerBar = view.pixelsPerBeat * Transport::beatsPerBar;
    auto labelEvery = 1;

    while (pixelsPerBar * labelEvery < 32.0)
        labelEvery *= 2;

    const auto firstBar = (int) std::floor (view.firstVisibleBeat / Transport::beatsPerBar);
    const auto lastBar = (int) std::ceil (view.xToBeat ((float) getWidth()) / Transport::beatsPerBar);

    // Il timecode accanto ai numeri vuole più posto: lo si scrive ogni tante battute numerate
    auto timecodeEvery = labelEvery;

    while (pixelsPerBar * timecodeEvery < 120.0)
        timecodeEvery *= 2;

    const juce::Font numbers (juce::FontOptions (11.0f));
    const juce::Font codes (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::plain));

    auto coveredUntil = -1.0e9f; // fin dove arriva l'ultimo timecode: i numeri sotto si saltano

    for (int bar = std::max (0, firstBar); bar <= lastBar; ++bar)
    {
        const auto x = view.beatToX (bar * (double) Transport::beatsPerBar);

        g.setColour (SolColours::textDim.withAlpha (0.6f));
        g.drawVerticalLine ((int) x, height / 2.0f, height);

        if (bar % labelEvery == 0 && x >= coveredUntil)
        {
            const auto number = juce::String (bar + 1);
            g.setFont (numbers);
            g.setColour (SolColours::text);
            g.drawText (number, juce::Rectangle<float> (x + 3.0f, 0.0f, 40.0f, height), juce::Justification::centredLeft);

            if (const auto code = timecodeAt != nullptr && bar % timecodeEvery == 0 ? timecodeAt (bar * (double) Transport::beatsPerBar) : juce::String();
                code.isNotEmpty())
            {
                const auto after = x + 3.0f + juce::GlyphArrangement::getStringWidth (numbers, number) + 6.0f;
                g.setFont (codes);
                g.setColour (SolColours::textDim);
                g.drawText (code, juce::Rectangle<float> (after, 0.0f, 100.0f, height), juce::Justification::centredLeft);
                coveredUntil = after + juce::GlyphArrangement::getStringWidth (codes, code) + 4.0f;
            }
        }
    }

    // Triangolo arancione: dove finisce "Incolla" a trasporto fermo
    if (markerVisible && ! transport.isPlaying())
    {
        const auto x = view.beatToX (marker);
        juce::Path triangle;
        triangle.addTriangle (x - 6.0f, height - 9.0f, x + 6.0f, height - 9.0f, x, height);
        g.setColour (SolColours::pasteMarker);
        g.fillPath (triangle);
    }

    paintPlayhead (g, view, getPlayhead != nullptr ? getPlayhead() : -1.0, getLocalBounds());

    // Triangolino violetto: da dove parte Play e dove torna Stop
    if (getCue != nullptr)
    {
        const auto x = view.beatToX (getCue());
        juce::Path triangle;
        triangle.addTriangle (x - 6.0f, height - 9.0f, x + 6.0f, height - 9.0f, x, height);
        g.setColour (SolColours::violet);
        g.fillPath (triangle);
    }
}

TimelineRuler::Edge TimelineRuler::edgeNear (float x) const
{
    if (getRegion == nullptr)
        return Edge::none;

    const auto region = getRegion();

    if (region.isEmpty())
        return Edge::none;

    const auto toStart = std::abs (x - view.beatToX (region.getStart()));
    const auto toEnd = std::abs (x - view.beatToX (region.getEnd()));

    // Se i due bordi sono vicini vince il più vicino al mouse
    if (onRegionEndDragged != nullptr && toEnd <= 5.0f && (onRegionStartDragged == nullptr || toEnd <= toStart))
        return Edge::end;

    if (onRegionStartDragged != nullptr && toStart <= 5.0f)
        return Edge::start;

    return Edge::none;
}

void TimelineRuler::mouseDown (const juce::MouseEvent& event)
{
    if (! isEnabled()) // durante la registrazione
        return;

    if (const auto edge = edgeNear (event.position.x); edge != Edge::none && ! event.mods.isPopupMenu())
    {
        draggingEdge = edge;

        if (edge == Edge::end && onRegionEndDragStarted != nullptr)
            onRegionEndDragStarted();

        return;
    }

    lastDrag = event.position;
    dragAnchor = event.position.x;

    if (onClicked != nullptr)
    {
        onClicked (std::max (0.0, view.xToBeat (event.position.x)), event.mods.isPopupMenu(), event.mods.isShiftDown());
        return;
    }

    if (! markerVisible)
        return;

    setMarker (std::max (0.0, view.snapFloor (view.xToBeat (event.position.x))));
}

void TimelineRuler::mouseDrag (const juce::MouseEvent& event)
{
    if (draggingEdge == Edge::end && onRegionEndDragged != nullptr)
        onRegionEndDragged (view.xToBeat (event.position.x));
    else if (draggingEdge == Edge::start && onRegionStartDragged != nullptr)
        onRegionStartDragged (view.xToBeat (event.position.x));
    else if (draggingEdge == Edge::none && onDragView != nullptr && ! event.mods.isPopupMenu())
    {
        onDragView (event.position.y - lastDrag.y, event.position.x - lastDrag.x, dragAnchor);
        dragAnchor += event.position.x - lastDrag.x; // il punto preso segue il mouse
        lastDrag = event.position;
    }
}

void TimelineRuler::mouseUp (const juce::MouseEvent&)
{
    draggingEdge = Edge::none;
}

void TimelineRuler::mouseMove (const juce::MouseEvent& event)
{
    setMouseCursor (isEnabled() && edgeNear (event.position.x) != Edge::none ? juce::MouseCursor::LeftRightResizeCursor
                                                                       : juce::MouseCursor::NormalCursor);
}

void TimelineRuler::paintPlayhead (juce::Graphics& g, const TimelineView& view, double position,
                                   juce::Rectangle<int> area)
{
    if (position < 0.0)
        return;

    // Violetta, con un alone leggero
    const auto x = (float) area.getX() + view.beatToX (position);
    g.setColour (SolColours::playhead.withAlpha (0.18f));
    g.fillRect (x - 2.0f, (float) area.getY(), 5.0f, (float) area.getHeight());
    g.setColour (SolColours::playhead.withAlpha (0.35f));
    g.fillRect (x - 1.0f, (float) area.getY(), 3.0f, (float) area.getHeight());
    g.setColour (SolColours::playhead);
    g.drawVerticalLine ((int) x, (float) area.getY(), (float) area.getBottom());
}
