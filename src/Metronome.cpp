#include "Metronome.h"

void Metronome::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    samplesLeft = 0;
}

void Metronome::trigger (bool isDownbeat, bool evenIfDisabled)
{
    if (! enabled.load() && ! evenIfDisabled)
        return;

    const auto frequency = isDownbeat ? 1760.0 : 880.0;
    const auto clickSeconds = 0.03;

    phase = 0.0;
    phaseDelta = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    level = isDownbeat ? 0.5f : 0.35f;
    samplesLeft = (int) (clickSeconds * sampleRate);
    decay = (float) std::pow (0.001, 1.0 / samplesLeft); // -60 dB alla fine del click
}

void Metronome::render (juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    for (int i = startSample; i < startSample + numSamples && samplesLeft > 0; ++i)
    {
        const auto sample = level * (float) std::sin (phase);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            buffer.addSample (channel, i, sample);

        phase += phaseDelta;
        level *= decay;
        --samplesLeft;
    }
}
