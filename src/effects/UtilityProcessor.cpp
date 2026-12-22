#include "UtilityProcessor.h"
#include "UtilityEditor.h"

UtilityProcessor::UtilityProcessor()
    : SolEffect ("Utility", createLayout())
{
    gainParameter = parameters.getRawParameterValue ("gain");
    panParameter = parameters.getRawParameterValue ("pan");
    widthParameter = parameters.getRawParameterValue ("width");
    monoParameter = parameters.getRawParameterValue ("mono");
    phaseLeftParameter = parameters.getRawParameterValue ("phaseL");
    phaseRightParameter = parameters.getRawParameterValue ("phaseR");
    bassParameter = parameters.getRawParameterValue ("bassMono");
}

juce::AudioProcessorValueTreeState::ParameterLayout UtilityProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    NormalisableRange<float> gainRange (-36.0f, 24.0f, 0.1f);
    gainRange.setSkewForCentre (0.0f);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("gain", 1), "Gain", gainRange, 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("pan", 1), "Pan", NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
                                                       {
                                                           const auto amount = roundToInt (std::abs (value) * 50.0f);
                                                           return amount == 0 ? String ("C") : String (amount) + (value < 0.0f ? "L" : "R");
                                                       })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 2.0f, 0.01f), 1.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float value, int) { return String (roundToInt (value * 100.0f)) + "%"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("mono", 1), "Mono", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("phaseL", 1), "Phase L", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("phaseR", 1), "Phase R", false));

    NormalisableRange<float> bassRange (0.0f, 400.0f, 1.0f);
    bassRange.setSkewForCentre (120.0f);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("bassMono", 1), "Bass Mono", bassRange, 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float value, int) { return value < 20.0f ? String ("off") : String (roundToInt (value)) + " Hz"; })));
    return layout;
}

void UtilityProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;

    for (auto* smoothed : { &leftGain, &rightGain, &width })
        smoothed->reset (sampleRate, 0.03);

    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maximumExpectedSamplesPerBlock), 1 };
    sideHighPass.prepare (spec);
    midAllPass.prepare (spec);
    sideHighPass.setType (juce::dsp::LinkwitzRileyFilterType::highpass);
    midAllPass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    currentBass = -1.0f;
    reset();
}

void UtilityProcessor::reset()
{
    sideHighPass.reset();
    midAllPass.reset();

    for (auto& level : levels)
        level.store (0.0f);
}

void UtilityProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    // Volume e pan come un canale del mixer: il pan abbassa solo il lato opposto
    const auto gain = juce::Decibels::decibelsToGain (gainParameter->load());
    const auto pan = panParameter->load();
    leftGain.setTargetValue (gain * (pan > 0.0f ? 1.0f - pan : 1.0f) * (phaseLeftParameter->load() > 0.5f ? -1.0f : 1.0f));
    rightGain.setTargetValue (gain * (pan < 0.0f ? 1.0f + pan : 1.0f) * (phaseRightParameter->load() > 0.5f ? -1.0f : 1.0f));
    width.setTargetValue (monoParameter->load() > 0.5f ? 0.0f : widthParameter->load());

    // Bassi al centro: il lato (la differenza fra sinistra e destra) perde i bassi; il centro passa per lo stesso
    // filtro "tutto passa", così le due metà restano in fase
    const auto bass = bassParameter->load();
    const auto bassOn = bass >= 20.0f;

    if (bassOn && std::abs (bass - currentBass) > 0.5f)
    {
        sideHighPass.setCutoffFrequency (bass);
        midAllPass.setCutoffFrequency (bass);
        currentBass = bass;
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    auto peakLeft = 0.0f, peakRight = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        auto mid = 0.5f * (left[i] + right[i]);
        auto side = 0.5f * (left[i] - right[i]) * width.getNextValue();

        if (bassOn)
        {
            mid = midAllPass.processSample (0, mid);
            side = sideHighPass.processSample (0, side);
        }

        left[i] = (mid + side) * leftGain.getNextValue();
        right[i] = (mid - side) * rightGain.getNextValue();
        peakLeft = std::max (peakLeft, std::abs (left[i]));
        peakRight = std::max (peakRight, std::abs (right[i]));

        // L'immagine dello stereo: un campione ogni 4
        if (++scopeSkip >= 4)
        {
            scopeSkip = 0;
            const auto at = scopeWrite.load (std::memory_order_relaxed);
            scope[(size_t) at * 2].store (left[i], std::memory_order_relaxed);
            scope[(size_t) at * 2 + 1].store (right[i], std::memory_order_relaxed);
            scopeWrite.store ((at + 1) % scopeSize, std::memory_order_release);
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));
}

std::pair<float, float> UtilityProcessor::getScopePoint (int index) const
{
    const auto at = (scopeWrite.load (std::memory_order_acquire) + index) % scopeSize;
    return { scope[(size_t) at * 2].load (std::memory_order_relaxed), scope[(size_t) at * 2 + 1].load (std::memory_order_relaxed) };
}

juce::AudioProcessorEditor* UtilityProcessor::createEditor()
{
    return new UtilityEditor (*this);
}
