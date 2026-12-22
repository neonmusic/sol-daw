#include "ChannelEqProcessor.h"
#include "ChannelEqEditor.h"

namespace
{
    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }
}

ChannelEqProcessor::ChannelEqProcessor()
    : SolEffect ("Channel EQ", createLayout())
{
    lowCut = parameters.getRawParameterValue ("lowCut");
    low = parameters.getRawParameterValue ("low");
    midFrequency = parameters.getRawParameterValue ("midFreq");
    mid = parameters.getRawParameterValue ("mid");
    high = parameters.getRawParameterValue ("high");
    output = parameters.getRawParameterValue ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout ChannelEqProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const auto dB = AudioParameterFloatAttributes().withStringFromValueFunction (decibels);

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("lowCut", 1), "Low cut", false),
                std::make_unique<AudioParameterFloat> (ParameterID ("low", 1), "Low", NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterFloat> (ParameterID ("midFreq", 1), "Mid freq",
                                                       NormalisableRange<float> (120.0f, 7500.0f,
                                                           [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                                                           [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                                                           [] (float start, float end, float value) { return jlimit (start, end, value); }),
                                                       1000.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float value, int) { return EqFilters::hzText (value); })),
                std::make_unique<AudioParameterFloat> (ParameterID ("mid", 1), "Mid", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterFloat> (ParameterID ("high", 1), "High", NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterFloat> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB));
    return layout;
}

// Ritocco leggero: largo e morbido. Spingendo il Q sale: lo shelf fa la sua spalla, il Bell si stringe
float ChannelEqProcessor::shelfQ (float gainDb) { return juce::jmap (std::min (std::abs (gainDb), 15.0f), 0.0f, 15.0f, 0.6f, 1.25f); }
float ChannelEqProcessor::midQ (float gainDb)   { return juce::jmap (std::min (std::abs (gainDb), 12.0f), 0.0f, 12.0f, 0.5f, 1.9f); }

EqFilters::Design ChannelEqProcessor::designOf (int part) const
{
    const auto rate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;

    switch (part)
    {
        case 0:  return EqFilters::design (EqFilters::Type::lowCut, rate, lowCutHz, 0.0, 0.71, 24);
        case 1:  return EqFilters::design (EqFilters::Type::lowShelf, rate, lowHz, low->load(), shelfQ (low->load()));
        case 2:  return EqFilters::design (EqFilters::Type::bell, rate, midFrequency->load(), mid->load(), midQ (mid->load()));
        default: return EqFilters::design (EqFilters::Type::highShelf, rate, highHz, high->load(), shelfQ (high->load()));
    }
}

float ChannelEqProcessor::totalDecibels (double hz) const
{
    const auto rate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    auto total = 0.0;

    for (int part = lowCut->load() > 0.5f ? 0 : 1; part < 4; ++part)
        total += designOf (part).decibels (hz, rate);

    return (float) total;
}

void ChannelEqProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (auto* smoothed : { &smoothLow, &smoothMid, &smoothHigh, &outputGain })
        smoothed->reset (sampleRate, 0.03);

    lowCutAmount.reset (sampleRate, 0.02);
    smoothMidFrequency.reset (sampleRate, 0.03);
    lowCutDesign = EqFilters::design (EqFilters::Type::lowCut, sampleRate, lowCutHz, 0.0, 0.71, 24);
    reset();
}

void ChannelEqProcessor::reset()
{
    smoothLow.setCurrentAndTargetValue (low->load());
    smoothMid.setCurrentAndTargetValue (mid->load());
    smoothHigh.setCurrentAndTargetValue (high->load());
    smoothMidFrequency.setCurrentAndTargetValue (midFrequency->load());
    lowCutAmount.setCurrentAndTargetValue (lowCut->load() > 0.5f ? 1.0f : 0.0f);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    needsDesign = true;

    for (auto& states : bandStates)
        for (auto& state : states)
            state.reset();

    for (auto& chain : lowCutChains)
        chain.reset();

    for (auto& level : levels)
        level.store (0.0f);
}

void ChannelEqProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    smoothLow.setTargetValue (low->load());
    smoothMid.setTargetValue (mid->load());
    smoothHigh.setTargetValue (high->load());
    smoothMidFrequency.setTargetValue (midFrequency->load());
    lowCutAmount.setTargetValue (lowCut->load() > 0.5f ? 1.0f : 0.0f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    auto peakLeft = 0.0f, peakRight = 0.0f;

    for (int start = 0; start < numSamples; start += 16)
    {
        const auto count = std::min (16, numSamples - start);
        const auto moving = smoothLow.isSmoothing() || smoothMid.isSmoothing() || smoothHigh.isSmoothing() || smoothMidFrequency.isSmoothing();
        const auto lowDb = smoothLow.skip (count), midDb = smoothMid.skip (count), highDb = smoothHigh.skip (count);
        const auto midHz = smoothMidFrequency.skip (count);

        if (moving || needsDesign)
        {
            bandFilters[0] = EqFilters::lowShelf (currentSampleRate, lowHz, lowDb, shelfQ (lowDb));
            bandFilters[1] = EqFilters::peak (currentSampleRate, midHz, midDb, midQ (midDb));
            bandFilters[2] = EqFilters::highShelf (currentSampleRate, highHz, highDb, shelfQ (highDb));
            needsDesign = false;
        }

        const auto cutting = lowCutAmount.isSmoothing() || lowCutAmount.getTargetValue() > 0.5f;

        if (! cutting)
            for (auto& chain : lowCutChains)
                chain.reset();

        for (int i = start; i < start + count; ++i)
        {
            const auto amount = lowCutAmount.getNextValue();
            auto l = left[i], r = right[i];

            if (cutting)
            {
                l += amount * (lowCutChains[0].process (lowCutDesign, l) - l);
                r += amount * (lowCutChains[1].process (lowCutDesign, r) - r);
            }

            for (size_t band = 0; band < 3; ++band)
            {
                l = bandStates[band][0].process (bandFilters[band], l);
                r = bandStates[band][1].process (bandFilters[band], r);
            }

            const auto gain = outputGain.getNextValue();
            left[i] = l * gain;
            right[i] = r * gain;
            peakLeft = std::max (peakLeft, std::abs (left[i]));
            peakRight = std::max (peakRight, std::abs (right[i]));
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));
    spectrum.push (left, right, numSamples);
}

juce::AudioProcessorEditor* ChannelEqProcessor::createEditor()
{
    return new ChannelEqEditor (*this);
}
