#include "TempoMap.h"

#include <cmath>

namespace
{
    // Fra due punti con la rampa i BPM salgono dritti: slope BPM per battito. Sotto questo è come fermo
    constexpr double flatSlope = 1.0e-9;

    // Secondi da b0 a b0 + beats partendo da bpm0 con la pendenza slope
    double secondsOver (double bpm0, double slope, double beats)
    {
        if (std::abs (slope) < flatSlope)
            return beats * 60.0 / bpm0;

        return 60.0 / slope * std::log ((bpm0 + slope * beats) / bpm0);
    }

    // Il contrario: quanti battiti passano in seconds
    double beatsOver (double bpm0, double slope, double seconds)
    {
        if (std::abs (slope) < flatSlope)
            return seconds * bpm0 / 60.0;

        return bpm0 * (std::exp (slope * seconds / 60.0) - 1.0) / slope;
    }
}

TempoMap::TempoMap (double bpm)
    : TempoMap (std::vector<Point> { { 0.0, bpm, false } })
{
}

TempoMap::TempoMap (std::vector<Point> newPoints)
    : points (std::move (newPoints))
{
    tidy();
}

void TempoMap::tidy()
{
    if (points.empty())
        points.push_back ({});

    std::stable_sort (points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });

    for (auto& point : points)
    {
        point.bpm = juce::jlimit (minimumBpm, maximumBpm, std::isfinite (point.bpm) ? point.bpm : 120.0);
        point.beat = std::max (0.0, point.beat);
    }

    points.front().beat = 0.0;
    points.front().ramp = false;

    // Sullo stesso battito vince l'ultimo
    for (size_t i = 1; i < points.size();)
    {
        if (points[i].beat - points[i - 1].beat < 1.0e-6)
        {
            points[i - 1].bpm = points[i].bpm;
            points.erase (points.begin() + (std::ptrdiff_t) i);
        }
        else
        {
            ++i;
        }
    }

    secondsAtPoint.assign (points.size(), 0.0);

    for (size_t i = 1; i < points.size(); ++i)
    {
        const auto& from = points[i - 1];
        const auto& to = points[i];
        const auto beats = to.beat - from.beat;
        const auto slope = to.ramp ? (to.bpm - from.bpm) / beats : 0.0;
        secondsAtPoint[i] = secondsAtPoint[i - 1] + secondsOver (from.bpm, slope, beats);
    }
}

namespace
{
    // L'ultimo punto che sta a beat o prima
    template <typename Points>
    size_t pointBefore (const Points& points, double beat)
    {
        const auto after = std::upper_bound (points.begin(), points.end(), beat, [] (double b, const auto& p) { return b < p.beat; });
        return after == points.begin() ? 0 : (size_t) (after - points.begin() - 1);
    }
}

double TempoMap::bpmAt (double beat) const
{
    const auto i = pointBefore (points, beat);

    if (i + 1 < points.size() && points[i + 1].ramp && beat > points[i].beat)
    {
        const auto& from = points[i];
        const auto& to = points[i + 1];
        return from.bpm + (to.bpm - from.bpm) * (beat - from.beat) / (to.beat - from.beat);
    }

    return points[i].bpm;
}

double TempoMap::secondsAt (double beat) const
{
    if (beat <= 0.0)
        return beat * 60.0 / points.front().bpm;

    const auto i = pointBefore (points, beat);
    const auto& from = points[i];
    const auto slope = i + 1 < points.size() && points[i + 1].ramp ? (points[i + 1].bpm - from.bpm) / (points[i + 1].beat - from.beat) : 0.0;
    return secondsAtPoint[i] + secondsOver (from.bpm, slope, beat - from.beat);
}

double TempoMap::beatAt (double seconds) const
{
    if (seconds <= 0.0)
        return seconds * points.front().bpm / 60.0;

    const auto after = std::upper_bound (secondsAtPoint.begin(), secondsAtPoint.end(), seconds);
    const auto i = (size_t) (after - secondsAtPoint.begin() - 1);
    const auto& from = points[i];
    const auto slope = i + 1 < points.size() && points[i + 1].ramp ? (points[i + 1].bpm - from.bpm) / (points[i + 1].beat - from.beat) : 0.0;
    auto beat = from.beat + beatsOver (from.bpm, slope, seconds - secondsAtPoint[i]);

    // Un millesimo di battito oltre il punto dopo (arrotondamenti): resta prima
    if (i + 1 < points.size())
        beat = std::min (beat, points[i + 1].beat);

    return beat;
}

TempoMap TempoMap::shifted (double delta) const
{
    auto moved = points;

    for (auto& point : moved)
        point.bpm += delta;

    return TempoMap (std::move (moved));
}

bool TempoMap::changesBetween (double fromBeat, double toBeat) const
{
    const auto bpm = bpmAt (fromBeat);

    for (const auto& point : points)
    {
        if (point.beat <= fromBeat)
            continue;

        if (std::abs (point.bpm - bpm) > 1.0e-6 && (point.ramp || point.beat < toBeat))
            return true; // la rampa verso questo punto passa già da qui, o il salto cade dentro

        if (point.beat >= toBeat)
            break;
    }

    return false;
}
