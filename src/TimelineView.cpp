#include "TimelineView.h"

#include <algorithm>
#include <cmath>

float TimelineView::beatToX (double beat) const
{
    return (float) ((beat - firstVisibleBeat) * pixelsPerBeat);
}

double TimelineView::xToBeat (float x) const
{
    return firstVisibleBeat + x / pixelsPerBeat;
}

double TimelineView::snapFloor (double beat) const
{
    return gridStep > 0.0 ? std::floor (beat / gridStep) * gridStep : beat;
}

double TimelineView::snapNearest (double beat) const
{
    return gridStep > 0.0 ? std::round (beat / gridStep) * gridStep : beat;
}

double TimelineView::editStep() const
{
    return gridStep > 0.0 ? gridStep : 0.25;
}

double TimelineView::minimumLength() const
{
    return gridStep > 0.0 ? gridStep : 1.0 / 16.0; // in modalità libera, minimo 1/64
}

void TimelineView::zoom (double factor, float anchorX)
{
    const auto anchorBeat = xToBeat (anchorX);
    pixelsPerBeat = std::clamp (pixelsPerBeat * factor, minimumZoom, maxPixelsPerBeat);
    scrollTo (anchorBeat - anchorX / pixelsPerBeat);
}

void TimelineView::scrollTo (double beat)
{
    firstVisibleBeat = std::max (0.0, beat);
}
