#include "MixerChannel.h"

namespace
{
    constexpr double smoothingSeconds = 0.02; // i cambi di volume durano 20 ms: niente scatti
    constexpr double meterFallSeconds = 0.3;  // il meter scende di circa 2/3 in 0,3 secondi
}

MixerChannel::MixerChannel()
{
    for (auto& send : sendDb)
        send.store (minimumDb);
}

void MixerChannel::setSendDb (int index, float db)
{
    if (juce::isPositiveAndBelow (index, maxSends))
        sendDb[(size_t) index].store (juce::jlimit (minimumDb, maximumDb, db));
}

float MixerChannel::getSendDb (int index) const
{
    return juce::isPositiveAndBelow (index, maxSends) ? sendDb[(size_t) index].load() : minimumDb;
}

void MixerChannel::setSendPreFader (int index, bool pre)
{
    if (juce::isPositiveAndBelow (index, maxSends))
        sendPre[(size_t) index].store (pre);
}

bool MixerChannel::isSendPreFader (int index) const
{
    return juce::isPositiveAndBelow (index, maxSends) && sendPre[(size_t) index].load();
}

float MixerChannel::gainForDb (float db)
{
    return db <= minimumDb ? 0.0f : juce::Decibels::decibelsToGain (db);
}

void MixerChannel::prepare (double sampleRate)
{
    currentSampleRate = sampleRate;

    for (auto& gain : gains)
    {
        gain.reset (sampleRate, smoothingSeconds);
        gain.setCurrentAndTargetValue (1.0f);
    }

    for (auto& gain : sendGains)
    {
        gain.reset (sampleRate, smoothingSeconds);
        gain.setCurrentAndTargetValue (0.0f);
    }
}

void MixerChannel::addSends (const juce::AudioBuffer<float>& source, int numSamples, bool silenced, bool preFaderPass,
                             juce::AudioBuffer<float>* const* returnBuffers, int numReturns)
{
    for (int index = 0; index < std::min (numReturns, maxSends); ++index)
    {
        if (sendPre[(size_t) index].load() != preFaderPass)
            continue;

        auto& gain = sendGains[(size_t) index];
        gain.setTargetValue (silenced ? 0.0f : gainForDb (sendDb[(size_t) index].load()));

        // Il volume della mandata scorre da inizio a fine blocco, senza scatti
        const auto startGain = gain.getCurrentValue();
        gain.skip (numSamples);
        const auto endGain = gain.getCurrentValue();

        if (juce::exactlyEqual (startGain, 0.0f) && juce::exactlyEqual (endGain, 0.0f))
            continue;

        auto& destination = *returnBuffers[index];

        for (int channel = 0; channel < 2; ++channel)
            destination.addFromWithRamp (channel, 0, source.getReadPointer (std::min (channel, source.getNumChannels() - 1)),
                                         numSamples, startGain, endGain);
    }
}

void MixerChannel::jumpToTargets (bool silenced)
{
    const auto volume = silenced ? 0.0f : gainForDb (volumeDb.load());
    const auto panValue = pan.load();
    gains[0].setCurrentAndTargetValue (volume * (panValue > 0.0f ? 1.0f - panValue : 1.0f));
    gains[1].setCurrentAndTargetValue (volume * (panValue < 0.0f ? 1.0f + panValue : 1.0f));

    for (size_t index = 0; index < sendGains.size(); ++index)
        sendGains[index].setCurrentAndTargetValue (silenced ? 0.0f : gainForDb (sendDb[index].load()));
}

void MixerChannel::process (juce::AudioBuffer<float>& buffer, int numSamples, bool silenced)
{
    if (numSamples <= 0 || buffer.getNumChannels() == 0)
        return;

    const auto volume = silenced ? 0.0f : gainForDb (volumeDb.load());
    const auto panValue = pan.load();

    // Pan "a bilanciamento": al centro entrambi i lati restano come sono
    gains[0].setTargetValue (volume * (panValue > 0.0f ? 1.0f - panValue : 1.0f));
    gains[1].setTargetValue (volume * (panValue < 0.0f ? 1.0f + panValue : 1.0f));

    const auto fall = (float) std::exp (-(double) numSamples / (currentSampleRate * meterFallSeconds));

    for (int channel = 0; channel < 2; ++channel)
    {
        auto& gain = gains[(size_t) channel];
        auto* samples = buffer.getWritePointer (channel);

        if (gain.isSmoothing())
        {
            for (int i = 0; i < numSamples; ++i)
                samples[i] *= gain.getNextValue();
        }
        else if (! juce::exactlyEqual (gain.getTargetValue(), 1.0f))
        {
            juce::FloatVectorOperations::multiply (samples, gain.getTargetValue(), numSamples);
        }

        const auto peak = juce::FloatVectorOperations::findMaximum (samples, numSamples);
        const auto lowest = juce::FloatVectorOperations::findMinimum (samples, numSamples);
        auto& level = levels[(size_t) channel];
        level.store (std::max (std::max (peak, -lowest), level.load() * fall));

        if (std::max (peak, -lowest) > heldPeak.load())
            heldPeak.store (std::max (peak, -lowest));

        if (buffer.getNumChannels() < 2)
            break; // un buffer mono: un solo lato
    }
}
