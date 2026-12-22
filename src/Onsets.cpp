#include "Onsets.h"

namespace Onsets
{

namespace
{
    constexpr double hopSeconds = 0.005;   // un passo di analisi
    constexpr double leadSeconds = 0.001;  // il colpo comincia un po' prima del passo in cui lo vediamo
    constexpr float floorDb = -70.0f;      // sotto questo livello è silenzio
    constexpr int numBands = 3;

    // Filtro passa-basso a un polo: per dividere le bande basta questo
    struct OnePole
    {
        float coefficient = 0.0f, state = 0.0f;

        OnePole (double cutoff, double sampleRate)
            : coefficient ((float) std::exp (-juce::MathConstants<double>::twoPi * cutoff / sampleRate)) {}

        float process (float input) { return state = input + coefficient * (state - input); }
    };
}

std::vector<Onset> find (const juce::AudioBuffer<float>& audio, double sampleRate, float sensitivity, double minimumGapSeconds)
{
    const auto length = audio.getNumSamples();
    const auto hop = std::max (1, (int) (hopSeconds * sampleRate));
    const auto numFrames = length / hop;

    if (numFrames < 3 || audio.getNumChannels() == 0)
        return {};

    // Energia di ogni banda in ogni passo, in dB
    std::vector<std::array<float, numBands>> levels ((size_t) numFrames);
    OnePole low (200.0, sampleRate), lowMid (3000.0, sampleRate);
    const auto channelGain = 1.0f / (float) audio.getNumChannels();

    for (int frame = 0; frame < numFrames; ++frame)
    {
        std::array<double, numBands> energy {};

        for (int i = frame * hop; i < (frame + 1) * hop; ++i)
        {
            auto mono = 0.0f;

            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                mono += audio.getSample (channel, i) * channelGain;

            const auto bass = low.process (mono);
            const auto belowHigh = lowMid.process (mono);
            const std::array<float, numBands> bands { bass, belowHigh - bass, mono - belowHigh };

            for (size_t b = 0; b < bands.size(); ++b)
                energy[b] += (double) bands[b] * bands[b];
        }

        for (size_t b = 0; b < (size_t) numBands; ++b)
            levels[(size_t) frame][b] = std::max (floorDb, (float) (10.0 * std::log10 (energy[b] / hop + 1.0e-12)));
    }

    // Quanto sale l'energia rispetto ai due passi prima (in dB, solo le salite), sommato sulle bande
    std::vector<float> rise ((size_t) numFrames, 0.0f);

    for (int frame = 2; frame < numFrames; ++frame)
    {
        auto total = 0.0f;

        for (size_t b = 0; b < (size_t) numBands; ++b)
        {
            const auto before = std::max (levels[(size_t) frame - 1][b], levels[(size_t) frame - 2][b]);
            total += std::max (0.0f, levels[(size_t) frame][b] - before);
        }

        rise[(size_t) frame] = total;
    }

    // Il primo passo: un suono che parte subito è un colpo, se non comincia dal silenzio
    for (size_t b = 0; b < (size_t) numBands; ++b)
        rise[0] += std::max (0.0f, levels[0][b] - floorDb) * 0.5f;

    // Soglia: sensibilità 0 = solo salite di oltre 30 dB, 1 = bastano 6 dB
    const auto threshold = juce::jmap (juce::jlimit (0.0f, 1.0f, sensitivity), 30.0f, 6.0f);
    const auto gapFrames = std::max (1, (int) (minimumGapSeconds / hopSeconds));
    std::vector<Onset> found;

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const auto value = rise[(size_t) frame];

        if (value < threshold)
            continue;

        // Il punto più alto della salita, non i passi accanto
        auto isPeak = true;

        for (int other = std::max (0, frame - 2); other <= std::min (numFrames - 1, frame + 2) && isPeak; ++other)
            if (other != frame && (rise[(size_t) other] > value || (other < frame && juce::exactlyEqual (rise[(size_t) other], value))))
                isPeak = false;

        if (! isPeak)
            continue;

        const auto sample = std::max (0, frame * hop - (int) (leadSeconds * sampleRate));

        // Troppo vicino al colpo di prima: resta il più netto dei due
        if (! found.empty() && frame - found.back().sample / hop < gapFrames)
        {
            if (value > found.back().strength)
                found.back() = { sample, value };

            continue;
        }

        found.push_back ({ sample, value });
    }

    return found;
}

}
