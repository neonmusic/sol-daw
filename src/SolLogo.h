#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "SolColours.h"

// Il logo di Sol DAW (Franco ha scelto "F", 13/12): un sole che sorge fatto di barre di equalizzatore, dal rosso al
// violetto, e accanto SOL (chiaro, grassetto) e DAW (rosso, sottile). Disegnato, non un'immagine: nitido a ogni misura.
// Sta al centro della riga del menu; lo stesso sole è l'icona della finestra
class SolLogo final : public juce::Component
{
public:
    SolLogo()
    {
        setInterceptsMouseClicks (false, false);
    }

    // Quante barre ha il sole largo width: più barre se c'è posto, sempre almeno 7
    static int barsFor (float width) { return juce::jlimit (7, 13, (int) (width / 3.2f)); }

    // L'altezza della barra i nel sole fermo, da 0 a 1 (1 = il raggio)
    static float shapeOf (int i, int bars)
    {
        const auto dx = -1.0f + ((float) i + 0.5f) * 2.0f / (float) bars;
        const auto wave = std::sin ((float) i * 1.7f);
        return std::sqrt (std::max (0.0f, 1.0f - dx * dx)) * (0.75f + 0.25f * wave * wave);
    }

    // Il sole di barre dentro area (si appoggia sul fondo)
    static void paintMark (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto bars = barsFor (area.getWidth());
        paintBars (g, area, bars, [bars] (int i) { return shapeOf (i, bars); });
    }

    // Le stesse barre con le altezze che si vogliono (da 0 a 1): l'introduzione le fa ballare. peak, se c'è, è il
    // trattino che resta un attimo in alto, come sui meter del mixer
    static void paintBars (juce::Graphics& g, juce::Rectangle<float> area, int bars, const std::function<float (int)>& heightOf,
                           const std::function<float (int)>& peakOf = {}, float peakAlpha = 0.0f)
    {
        const auto radius = std::min (area.getWidth() * 0.5f, area.getHeight());
        const auto centre = area.getCentreX(), base = area.getBottom();
        const auto step = 2.0f * radius / (float) bars;
        const auto barWidth = std::max (1.0f, step * 0.62f);

        for (int i = 0; i < bars; ++i)
        {
            const auto x = centre - radius + ((float) i + 0.5f) * step;
            const auto height = std::max (1.0f, heightOf (i) * radius);
            const auto colour = SolColours::accentLight.interpolatedWith (SolColours::violet, (float) i / (float) (bars - 1));

            g.setColour (colour);
            g.fillRect (juce::Rectangle<float> (x - barWidth * 0.5f, base - height, barWidth, height));

            if (peakOf != nullptr && peakAlpha > 0.0f)
            {
                g.setColour (colour.withMultipliedAlpha (peakAlpha));
                g.fillRect (juce::Rectangle<float> (x - barWidth * 0.5f, base - peakOf (i) * radius - std::max (2.0f, step * 0.25f), barWidth,
                                                    std::max (1.0f, step * 0.12f)));
            }
        }
    }

    // L'icona della finestra: il sole su un quadrato scuro con gli angoli smussati
    static juce::Image icon (int size)
    {
        juce::Image image (juce::Image::ARGB, size, size, true);
        juce::Graphics g (image);
        const auto bounds = juce::Rectangle<float> ((float) size, (float) size);
        const auto cut = (float) size * 0.18f;
        juce::Path badge;
        badge.startNewSubPath (cut, 0.0f);
        badge.lineTo ((float) size - cut, 0.0f);
        badge.lineTo ((float) size, cut);
        badge.lineTo ((float) size, (float) size - cut);
        badge.lineTo ((float) size - cut, (float) size);
        badge.lineTo (cut, (float) size);
        badge.lineTo (0.0f, (float) size - cut);
        badge.lineTo (0.0f, cut);
        badge.closeSubPath();
        g.setColour (SolColours::window);
        g.fillPath (badge);
        // Il sole largo quasi tutto il quadrato e alto la metà: le barre lo riempiono
        const auto side = (float) size * 0.78f;
        paintMark (g, juce::Rectangle<float> (side, side * 0.5f).withCentre (bounds.getCentre().translated (0.0f, (float) size * 0.04f)));
        return image;
    }

    // Le misure del logo per un'altezza h: il sole, lo spazio, SOL, lo spazio, DAW
    static juce::Font solFont (float h) { return juce::Font (juce::FontOptions (h * 0.82f, juce::Font::bold)); }
    static juce::Font dawFont (float h) { return juce::Font (juce::FontOptions (h * 0.82f)); }

    static int widthFor (int h)
    {
        const auto height = (float) h;
        return juce::roundToInt (height * 1.5f + height * 0.35f + juce::GlyphArrangement::getStringWidth (solFont (height), "SOL") + height * 0.22f
                                 + juce::GlyphArrangement::getStringWidth (dawFont (height), "DAW") + 2.0f);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        paintMark (g, markArea (area));
        paintWords (g, area, 1.0f);
    }

    // Dove sta il sole in un logo grande area (alto quanto area): a sinistra, largo una volta e mezzo l'altezza
    static juce::Rectangle<float> markArea (juce::Rectangle<float> area)
    {
        const auto h = area.getHeight();
        return area.removeFromLeft (h * 1.5f).reduced (0.0f, h * 0.12f);
    }

    // SOL e DAW a destra del sole; alpha per farle apparire piano. Scritte sulla riga di base, mai tagliate (con
    // drawText, da grande, la W di DAW poteva non entrare per mezzo pixel)
    static void paintWords (juce::Graphics& g, juce::Rectangle<float> area, float alpha)
    {
        const auto h = area.getHeight();
        const auto sol = solFont (h), daw = dawFont (h);
        const auto baseline = area.getCentreY() + (sol.getAscent() - sol.getDescent()) * 0.5f;
        auto x = area.getX() + h * 1.5f + h * 0.35f;
        g.setFont (sol);
        g.setColour (SolColours::text.withMultipliedAlpha (alpha));
        g.drawSingleLineText ("SOL", juce::roundToInt (x), juce::roundToInt (baseline));
        x += juce::GlyphArrangement::getStringWidth (sol, "SOL") + h * 0.22f;
        g.setFont (daw);
        g.setColour (SolColours::accentLight.withMultipliedAlpha (alpha));
        g.drawSingleLineText ("DAW", juce::roundToInt (x), juce::roundToInt (baseline));
    }
};
