#include "WaveformDrawing.h"
#include "SolColours.h"

namespace WaveformDrawing
{
    void paintWave (juce::Graphics& g, const AudioSample& sample, juce::Rectangle<float> area,
                    double viewStart, double viewLength, float start, float end)
    {
        const auto& peaks = sample.peaks;
        const auto& audio = sample.audio;
        const auto length = audio.getNumSamples();
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.5f - 2.0f;
        const auto width = std::max (1, juce::roundToInt (area.getWidth()));
        const auto left = area.getX();
        const auto samplesPerPixel = viewLength * length / width;
        const juce::Colour playing (0xff9aa0aa), outside (0xff3a3e46);

        auto colourAt = [&] (int x)
        {
            const auto proportion = viewStart + (x + 0.5) / width * viewLength;
            return proportion >= start && proportion <= end ? playing : outside;
        };

        if (samplesPerPixel < 2.0)
        {
            juce::Path line;

            for (int x = 0; x <= width; ++x)
            {
                const auto position = (viewStart + x / (double) width * viewLength) * length;
                const auto value = 0.5f * (AudioSample::valueAt (audio.getReadPointer (0), length, position)
                                           + AudioSample::valueAt (audio.getReadPointer (1), length, position));
                const auto y = middle - value * half;

                if (x == 0)
                    line.startNewSubPath (left, y);
                else
                    line.lineTo (left + (float) x, y);
            }

            g.setColour (playing);
            g.strokePath (line, juce::PathStrokeType (1.2f));
            return;
        }

        const auto usePeaks = samplesPerPixel >= (double) length / (double) peaks.size();

        for (int x = 0; x < width; ++x)
        {
            const auto from = viewStart + x / (double) width * viewLength;
            const auto to = viewStart + (x + 1) / (double) width * viewLength;
            auto low = 0.0f, high = 0.0f;

            if (usePeaks)
            {
                const auto first = (size_t) juce::jlimit (0, (int) peaks.size() - 1, (int) (from * (double) peaks.size()));
                const auto last = (size_t) juce::jlimit ((int) first + 1, (int) peaks.size(), (int) (to * (double) peaks.size()));

                for (auto i = first; i < last; ++i)
                {
                    low = std::min (low, peaks[i].first);
                    high = std::max (high, peaks[i].second);
                }
            }
            else
            {
                const auto first = juce::jlimit (0, length - 1, (int) (from * length));
                const auto count = juce::jlimit (1, length - first, (int) std::ceil (to * length) - first);

                for (int channel = 0; channel < 2; ++channel)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (channel, first), count);
                    low = std::min (low, range.getStart());
                    high = std::max (high, range.getEnd());
                }
            }

            g.setColour (colourAt (x));
            g.fillRect (left + (float) x, middle - high * half, 1.0f, std::max (1.0f, (high - low) * half));
        }
    }

    void paintStrip (juce::Graphics& g, juce::Rectangle<int> strip, double viewStart, double viewLength)
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (strip);

        const auto bar = strip.toFloat().withTrimmedTop (3.0f);
        g.setColour (SolColours::raised);
        g.fillRect (bar);

        if (viewLength >= 0.9999)
            return;

        const auto shown = juce::Rectangle<float> (bar.getX() + (float) (viewStart * bar.getWidth()), bar.getY(),
                                                   std::max (4.0f, (float) (viewLength * bar.getWidth())), bar.getHeight());
        g.setColour (SolColours::accent.withAlpha (0.7f));
        g.fillRect (shown);
    }
}
