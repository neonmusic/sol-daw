#include "ReferencePlayer.h"

namespace
{
    constexpr double switchSeconds = 0.02; // A/B senza scatti
}

void ReferencePlayer::setSample (std::shared_ptr<const AudioSample> newSample)
{
    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (const auto& s) { return s.use_count() == 1; }), kept.end());

    if (newSample != nullptr)
        kept.push_back (newSample);

    sample = newSample;
    std::atomic_store (&published, std::move (newSample));
}

void ReferencePlayer::prepare (double outputSampleRate, int maximumBlockSize)
{
    outputRate = outputSampleRate;
    buffer.setSize (2, std::max (maximumBlockSize, 4096));
    gain.reset (outputSampleRate, 0.05);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainDecibels.load()));
}

void ReferencePlayer::render (juce::AudioBuffer<float>& mix, int numSamples, const Segment* segments, int numSegments,
                              double sampleRate, bool transportPlaying)
{
    const auto current = std::atomic_load (&published);
    const auto target = listening.load() && transportPlaying && current != nullptr ? 1.0f : 0.0f;

    if (target <= 0.0f && mixToReference <= 0.0f)
    {
        position.store (-1.0);
        return; // si sente il tuo pezzo così com'è
    }

    if (buffer.getNumSamples() < numSamples) // non dovrebbe succedere: blocco più grande del previsto
        buffer.setSize (2, numSamples, false, false, true);

    buffer.clear (0, numSamples);
    gain.setTargetValue (juce::Decibels::decibelsToGain (gainDecibels.load()));

    if (current != nullptr)
    {
        const auto& audio = current->audio;
        const auto length = audio.getNumSamples();
        const auto fileRate = current->sampleRate;
        const auto start = startSeconds.load();
        auto lastPosition = -1.0;

        for (int s = 0; s < numSegments; ++s)
        {
            const auto& segment = segments[s];

            for (int i = 0; i < segment.length; ++i)
            {
                const auto beat = segment.startBeat + i * segment.beatsPerSample;

                if (beat < 0.0) // il conteggio prima della battuta 1
                    continue;

                const auto seconds = start + segment.startSeconds + i / sampleRate;
                const auto readPosition = seconds * fileRate;

                if (readPosition >= length)
                    continue;

                for (int channel = 0; channel < 2; ++channel)
                    buffer.setSample (channel, segment.offset + i, AudioSample::valueAt (audio.getReadPointer (channel), length, readPosition));

                lastPosition = seconds;
            }
        }

        position.store (lastPosition);
    }

    // Da A a B (o indietro) in 20 ms; il volume del riferimento cambia piano
    const auto switchStep = (float) (1.0 / (switchSeconds * outputRate));
    auto* left = mix.getWritePointer (0);
    auto* right = mix.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        mixToReference = target > mixToReference ? std::min (target, mixToReference + switchStep)
                                                 : std::max (target, mixToReference - switchStep);
        const auto referenceGain = gain.getNextValue() * mixToReference;
        const auto mixGain = 1.0f - mixToReference;
        left[i] = left[i] * mixGain + buffer.getSample (0, i) * referenceGain;
        right[i] = right[i] * mixGain + buffer.getSample (1, i) * referenceGain;
    }
}
