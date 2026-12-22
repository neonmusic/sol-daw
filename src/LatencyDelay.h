#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Un ritardo stereo di un numero intero di campioni, per la compensazione del ritardo degli effetti: il motore fa
// aspettare i canali più veloci, così tutto arriva insieme dove si somma. Scrive sempre (con ritardo 0 il suono
// passa identico, ma la memoria resta aggiornata: quando il ritardo cambia non esce suono vecchio). Solo thread audio.
class LatencyDelay
{
public:
    static constexpr int capacity = 1 << 14; // 16384 campioni: 0.34 secondi a 48 kHz, 0.17 a 96 kHz

    void process (juce::AudioBuffer<float>& region, int numSamples, int delaySamples) noexcept
    {
        const auto delay = juce::jlimit (0, capacity - 1, delaySamples);

        for (int channel = 0; channel < std::min (2, region.getNumChannels()); ++channel)
        {
            auto* samples = region.getWritePointer (channel);
            auto* line = ring.getWritePointer (channel);
            auto at = write;

            for (int i = 0; i < numSamples; ++i)
            {
                line[at] = samples[i];

                if (delay > 0)
                    samples[i] = line[(at - delay) & (capacity - 1)];

                at = (at + 1) & (capacity - 1);
            }
        }

        write = (write + numSamples) & (capacity - 1);
    }

    void clear() noexcept
    {
        ring.clear();
        write = 0;
    }

private:
    juce::AudioBuffer<float> ring { 2, capacity };
    int write = 0;
};
