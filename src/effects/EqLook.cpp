#include "EqLook.h"
#include "EqFilters.h"

namespace EqLook
{
    juce::Colour bandColour (int band)
    {
        static const std::array<juce::Colour, 8> colours { juce::Colour (0xffff3b45), juce::Colour (0xffff7a3b), juce::Colour (0xffffb43b),
                                                           juce::Colour (0xffffe066), juce::Colour (0xffff5fa2), juce::Colour (0xffe07cff),
                                                           juce::Colour (0xffb07cff), juce::Colour (0xff8f7cff) };
        return colours[(size_t) juce::jlimit (0, 7, band)];
    }

    float Plot::x (double hzValue) const
    {
        return area.getX() + (float) EqFilters::positionForHz (hzValue) * area.getWidth();
    }

    double Plot::hz (float xValue) const
    {
        return EqFilters::hzForPosition ((double) ((xValue - area.getX()) / area.getWidth()));
    }

    float Plot::y (float dbValue) const
    {
        return juce::jmap (juce::jlimit (-range * 1.1f, range * 1.1f, dbValue), -range, range, area.getBottom(), area.getY());
    }

    float Plot::db (float yValue) const
    {
        return juce::jmap (yValue, area.getBottom(), area.getY(), -range, range);
    }

    void paintGrid (juce::Graphics& g, const Plot& plot)
    {
        const auto& area = plot.area;
        g.setColour (juce::Colour (0xff1a1d22));

        for (auto hz : { 30.0, 40.0, 50.0, 100.0, 200.0, 300.0, 400.0, 500.0, 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 10000.0 })
            g.drawVerticalLine ((int) plot.x (hz), area.getY(), area.getBottom());

        for (auto db : { -plot.range, -plot.range / 2.0f, plot.range / 2.0f, plot.range })
            g.drawHorizontalLine ((int) plot.y (db), area.getX(), area.getRight());

        g.setColour (FxLook::edge);
        g.drawHorizontalLine ((int) plot.y (0.0f), area.getX(), area.getRight());

        for (auto [hz, text] : { std::pair { 50.0, "50" }, std::pair { 100.0, "100" }, std::pair { 200.0, "200" }, std::pair { 500.0, "500" },
                                 std::pair { 1000.0, "1k" }, std::pair { 2000.0, "2k" }, std::pair { 5000.0, "5k" }, std::pair { 10000.0, "10k" } })
            FxLook::smallText (g, text, { plot.x (hz) + 2.0f, area.getBottom() - 13.0f, 30.0f, 12.0f }, juce::Justification::centredLeft,
                               FxLook::dim.withAlpha (0.7f));

        for (auto db : { plot.range / 2.0f, -plot.range / 2.0f })
            FxLook::smallText (g, (db > 0.0f ? "+" : "") + juce::String ((int) db), { area.getX() + 3.0f, plot.y (db) - 12.0f, 30.0f, 12.0f },
                               juce::Justification::centredLeft, FxLook::dim.withAlpha (0.7f));
    }

    void paintDot (juce::Graphics& g, juce::Point<float> centre, juce::Colour colour, const juce::String& label, bool on, bool selected, bool hovered)
    {
        if (selected || hovered)
        {
            g.setColour (colour.withAlpha (selected ? 0.25f : 0.15f));
            g.fillEllipse (juce::Rectangle<float> (26.0f, 26.0f).withCentre (centre));
            g.setColour (colour.withAlpha (0.7f));
            g.drawEllipse (juce::Rectangle<float> (22.0f, 22.0f).withCentre (centre), 1.0f);
        }

        const auto dot = juce::Rectangle<float> (15.0f, 15.0f).withCentre (centre);
        g.setColour (on ? colour : FxLook::panel);
        g.fillEllipse (dot);
        g.setColour (on ? colour.brighter (0.3f) : colour.withAlpha (0.6f));
        g.drawEllipse (dot, 1.0f);
        g.setColour (on ? FxLook::well : colour.withAlpha (0.8f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (label, dot.translated (0.0f, 0.5f), juce::Justification::centred, false);
    }

    void paintBandGlow (juce::Graphics& g, const Plot& plot, const std::function<float (double)>& decibelsAt, juce::Colour colour)
    {
        juce::Path fill;
        const auto zero = plot.y (0.0f);
        fill.startNewSubPath (plot.area.getX(), zero);

        for (int i = 0; i <= 160; ++i)
        {
            const auto x = plot.area.getX() + plot.area.getWidth() * (float) i / 160.0f;
            fill.lineTo (x, plot.y (decibelsAt (plot.hz (x))));
        }

        fill.lineTo (plot.area.getRight(), zero);
        fill.closeSubPath();

        // Più forte vicino alla curva, svanisce verso la riga dello 0
        const auto bounds = fill.getBounds();
        const auto up = bounds.getCentreY() < zero;
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.38f), 0.0f, up ? bounds.getY() : bounds.getBottom(),
                                                 colour.withAlpha (0.04f), 0.0f, zero, false));
        g.fillPath (fill);
    }

    juce::Path curvePath (const Plot& plot, const std::function<float (double)>& decibelsAt)
    {
        juce::Path curve;

        for (int i = 0; i <= 240; ++i)
        {
            const auto x = plot.area.getX() + plot.area.getWidth() * (float) i / 240.0f;
            const juce::Point<float> point { x, plot.y (decibelsAt (plot.hz (x))) };

            if (i == 0)
                curve.startNewSubPath (point);
            else
                curve.lineTo (point);
        }

        return curve;
    }

    //==============================================================================

    void SpectrumView::update (const SpectrumTap& tap, double sampleRate)
    {
        auto loudest = 0.0f;

        for (int i = 0; i < fftSize; ++i)
        {
            const auto window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
            const auto sample = tap.get (SpectrumTap::size - fftSize + i);
            loudest = std::max (loudest, std::abs (sample));
            data[(size_t) i] = sample * window;
        }

        std::fill (data.begin() + fftSize, data.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (data.data());

        const auto binFor = [sampleRate] (double hz) { return hz / sampleRate * fftSize; };

        for (int i = 0; i < points; ++i)
        {
            const auto low = EqFilters::hzForPosition ((double) i / points), high = EqFilters::hzForPosition ((double) (i + 1) / points);
            const auto centre = std::sqrt (low * high);
            auto first = (int) std::floor (binFor (low)), last = (int) std::ceil (binFor (high));
            first = juce::jlimit (1, fftSize / 2 - 1, first);
            last = juce::jlimit (first, fftSize / 2 - 1, last);
            auto magnitude = 0.0f;

            if (last - first <= 1)
            {
                // Nei bassi un punto cade fra due "bin": la via di mezzo
                const auto at = juce::jlimit (1.0, (double) fftSize / 2 - 2, binFor (centre));
                const auto whole = (int) at;
                const auto part = (float) (at - whole);
                magnitude = data[(size_t) whole] * (1.0f - part) + data[(size_t) whole + 1] * part;
            }
            else
            {
                // Negli acuti un punto copre tanti "bin": la loro media (in potenza)
                auto power = 0.0f;

                for (int bin = first; bin <= last; ++bin)
                    power += data[(size_t) bin] * data[(size_t) bin];

                magnitude = std::sqrt (power / (float) (last - first + 1));
            }

            // +4.5 dB per ottava (da 1 kHz): la musica sembra piatta, come l'orecchio la sente
            auto db = juce::Decibels::gainToDecibels (magnitude / (float) fftSize * 4.0f, -120.0f);
            db += 4.5f * (float) std::log2 (centre / 1000.0);
            levels[(size_t) i] = std::max (db, levels[(size_t) i] - 1.8f);
        }

        if (loudest > 1.0e-5f)
            hasSound = true;
        else if (std::all_of (levels.begin(), levels.end(), [] (float db) { return db < floorDb; }))
            hasSound = false;

        // La scia: quello che c'era sbiadisce, lo spettro di adesso ci si disegna sopra
        if (lastArea.isEmpty())
            return;

        if (trail.getWidth() != (int) lastArea.getWidth() || trail.getHeight() != (int) lastArea.getHeight())
            trail = juce::Image (juce::Image::ARGB, std::max (1, (int) lastArea.getWidth()), std::max (1, (int) lastArea.getHeight()), true);

        trail.multiplyAllAlphas (0.78f);

        if (hasSound)
        {
            juce::Graphics g (trail);
            g.setColour (FxLook::violet.withAlpha (0.45f));
            g.strokePath (pathFor (trail.getBounds().toFloat()), juce::PathStrokeType (1.0f));
        }
    }

    juce::Path SpectrumView::pathFor (juce::Rectangle<float> area) const
    {
        juce::Path line;

        for (int i = 0; i < points; ++i)
        {
            const auto x = area.getX() + area.getWidth() * ((float) i + 0.5f) / (float) points;
            const auto y = juce::jmap (juce::jlimit (floorDb, topDb, levels[(size_t) i]), floorDb, topDb, area.getBottom(), area.getY());

            if (i == 0)
                line.startNewSubPath (area.getX(), y);

            line.lineTo (x, y);
        }

        line.lineTo (area.getRight(), juce::jmap (juce::jlimit (floorDb, topDb, levels.back()), floorDb, topDb, area.getBottom(), area.getY()));
        return line;
    }

    void SpectrumView::paint (juce::Graphics& g, juce::Rectangle<float> area)
    {
        lastArea = area;

        if (trail.isValid())
            g.drawImageAt (trail, (int) area.getX(), (int) area.getY());

        if (! hasSound)
            return;

        const auto line = pathFor (area);
        juce::Path fill (line);
        fill.lineTo (area.getRight(), area.getBottom());
        fill.lineTo (area.getX(), area.getBottom());
        fill.closeSubPath();

        g.setGradientFill (juce::ColourGradient (FxLook::magenta.withAlpha (0.30f), 0.0f, area.getY() + area.getHeight() * 0.3f,
                                                 FxLook::violetDark.withAlpha (0.02f), 0.0f, area.getBottom(), false));
        g.fillPath (fill);
        g.setColour (FxLook::violet.withAlpha (0.85f));
        g.strokePath (line, juce::PathStrokeType (1.2f));
    }
}
