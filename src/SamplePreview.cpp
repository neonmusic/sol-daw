#include "SamplePreview.h"

namespace
{
    constexpr double fadeSeconds = 0.005; // lo stop non fa "clic"
}

void SamplePreview::play (std::shared_ptr<const AudioSample> sample, double startProportion)
{
    if (sample == nullptr)
        return;

    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (const auto& s) { return s.use_count() == 1; }), kept.end());
    kept.push_back (sample);
    startPosition.store (juce::jlimit (0.0, 1.0, startProportion));
    position.store (startPosition.load());
    std::atomic_store (&published, std::move (sample));
    ++playCount;
}

void SamplePreview::stop()
{
    stopCount.store (playCount.load());
}

void SamplePreview::prepare (double outputSampleRate)
{
    outputRate = outputSampleRate;
}

void SamplePreview::render (juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    const auto count = playCount.load();

    if (count != seenPlayCount)
    {
        seenPlayCount = count;
        current = std::atomic_load (&published);
        readPosition = current != nullptr ? startPosition.load() * current->audio.getNumSamples() : 0.0;
        fade = 1.0f;
    }

    if (current == nullptr || finishedCount.load() == seenPlayCount)
        return;

    const auto& audio = current->audio;
    const auto length = audio.getNumSamples();
    const auto step = current->sampleRate / outputRate;
    const auto stopping = stopCount.load() == seenPlayCount;
    const auto fadeStep = (float) (1.0 / (fadeSeconds * outputRate));
    const auto outputs = std::min (buffer.getNumChannels(), 2); // un'uscita mono riceve il lato sinistro

    for (int i = 0; i < numSamples; ++i)
    {
        if (stopping)
            fade -= fadeStep;

        if (readPosition >= length || fade <= 0.0f)
        {
            finishedCount.store (seenPlayCount);
            position.store (0.0);
            return;
        }

        for (int channel = 0; channel < outputs; ++channel)
            buffer.addSample (channel, startSample + i, fade * AudioSample::valueAt (audio.getReadPointer (channel), length, readPosition));

        readPosition += step;
    }

    position.store (readPosition / length);
}
