#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "SolColours.h"

// Il disegno di un meter verticale a tacche: da viola a magenta salendo, poi rosso vicino al massimo, rosso acceso
// sopra 0 dB.
// La scala è in dB: -60 in fondo, +6 in cima. Lo usano il Mixer e le intestazioni delle tracce.
namespace LevelMeter
{
    // Da livello (1 = 0 dB) ad altezza (0 = fondo, 1 = cima)
    inline float proportionFor (float level)
    {
        if (level <= 0.001f)
            return 0.0f;

        return juce::jlimit (0.0f, 1.0f, juce::jmap (juce::Decibels::gainToDecibels (level), -60.0f, 6.0f, 0.0f, 1.0f));
    }

    inline void paint (juce::Graphics& g, juce::Rectangle<float> area, float level)
    {
        const auto proportion = proportionFor (level);
        const auto segmentHeight = 3.0f, gap = 1.0f;
        const auto numSegments = std::max (1, (int) ((area.getHeight() + gap) / (segmentHeight + gap)));
        const auto lit = (int) std::ceil (proportion * (float) numSegments - 0.001f);

        for (int i = 0; i < numSegments; ++i)
        {
            const auto top = area.getBottom() - (float) (i + 1) * (segmentHeight + gap) + gap;
            const auto dbAtSegment = juce::jmap ((float) (i + 1) / (float) numSegments, -60.0f, 6.0f);

            auto colour = SolColours::raisedLight;

            if (i < lit)
                colour = dbAtSegment > 0.0f ? SolColours::accentLight
                       : dbAtSegment > -9.0f ? SolColours::accent
                       : SolColours::violetDark.interpolatedWith (SolColours::magenta, juce::jmap (dbAtSegment, -60.0f, -9.0f, 0.0f, 1.0f));

            g.setColour (colour);
            g.fillRect (area.getX(), top, area.getWidth(), segmentHeight);
        }
    }
}
