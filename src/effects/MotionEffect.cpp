#include "MotionEffect.h"

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    float hashed (juce::int64 turn) noexcept
    {
        auto n = (juce::uint32) turn;
        n ^= n >> 16;
        n *= 0x7feb352du;
        n ^= n >> 15;
        n *= 0x846ca68bu;
        n ^= n >> 16;
        return (float) (n & 0xffffu) / 32767.5f - 1.0f;
    }

    constexpr std::array<std::pair<const char*, double>, MotionEffect::numNotes> notes { { { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1/1", 4.0 },
                                                                                           { "1/2 D", 3.0 }, { "1/2", 2.0 }, { "1/2 T", 4.0 / 3.0 },
                                                                                           { "1/4 D", 1.5 }, { "1/4", 1.0 }, { "1/4 T", 2.0 / 3.0 },
                                                                                           { "1/8 D", 0.75 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 },
                                                                                           { "1/16 D", 0.375 }, { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 },
                                                                                           { "1/32", 0.125 } } };
}

MotionEffect::MotionEffect (const juce::String& nameToShow, juce::AudioProcessorValueTreeState::ParameterLayout layout, Kind kindOfEffect)
    : SolEffect (nameToShow, std::move (layout)), effectKind (kindOfEffect)
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    shape = get ("shape");
    depth = get ("depth");
    smooth = get ("smooth");
    sync = get ("sync");
    note = get ("note");
    rate = get ("rate");
    phase = get ("phase");
    mix = get ("mix");
    output = get ("output");
    lowKeep = get ("lowKeep");
}

juce::String MotionEffect::shapeName (int which)
{
    static const std::array<const char*, numShapes> names { "Sine", "Triangle", "Square", "Random" };
    return names[(size_t) juce::jlimit (0, numShapes - 1, which)];
}

juce::String MotionEffect::noteName (int which) { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].first; }
double MotionEffect::noteBeats (int which)      { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].second; }

float MotionEffect::shapeValue (int which, double cycles, float symmetry) noexcept
{
    const auto turn = std::floor (cycles);
    auto position = (float) (cycles - turn);

    // Symmetry: la metà del giro si sposta (la salita più corta o più lunga della discesa)
    const auto half = 0.5f + 0.45f * juce::jlimit (-1.0f, 1.0f, symmetry);
    position = position < half ? 0.5f * position / half : 0.5f + 0.5f * (position - half) / (1.0f - half);

    switch (which)
    {
        case 0: return std::sin (juce::MathConstants<float>::twoPi * position);

        case 1:
        {
            auto shifted = position + 0.25f; // parte da zero salendo, come il seno
            shifted -= std::floor (shifted);
            return 1.0f - 4.0f * std::abs (shifted - 0.5f);
        }

        case 2: return position < 0.5f ? 1.0f : -1.0f;
        default: break;
    }

    // Random: un punto a caso a ogni giro, e ci si scivola
    const auto from = hashed ((juce::int64) turn), to = hashed ((juce::int64) turn + 1);
    return from + (to - from) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * position));
}

void MotionEffect::addSharedParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout, int defaultNote, float defaultDepth, float defaultLowKeep)
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;

    StringArray shapes, noteNames;

    for (int i = 0; i < numShapes; ++i)
        shapes.add (shapeName (i));

    for (int i = 0; i < numNotes; ++i)
        noteNames.add (noteName (i));

    const auto percentText = Attributes().withStringFromValueFunction (percent);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("shape", 1), "Shape", shapes, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("sync", 1), "Sync", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("note", 1), "Rate (note)", noteNames, defaultNote));
    layout.add (std::make_unique<Float> (ParameterID ("rate", 1), "Rate", logRange (0.05f, 20.0f), 1.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 10.0f ? 2 : 1) + " Hz"; })));
    layout.add (std::make_unique<Float> (ParameterID ("depth", 1), "Depth", NormalisableRange<float> (0.0f, 1.0f), defaultDepth, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("smooth", 1), "Smooth", NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("phase", 1), "Phase", NormalisableRange<float> (0.0f, 360.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + String::fromUTF8 ("\xc2\xb0"); })));
    layout.add (std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    layout.add (std::make_unique<Float> (ParameterID ("lowKeep", 1), "Low keep", logRange (20.0f, 500.0f), defaultLowKeep,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
}

void MotionEffect::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

float MotionEffect::getHistory (int index, int channel) const noexcept
{
    const auto at = (historyWrite.load (std::memory_order_acquire) + index) & (historySize - 1);
    return history[(size_t) at][(size_t) juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================

void MotionEffect::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    smoothMix.reset (newSampleRate, 0.05);
    smoothOutput.reset (newSampleRate, 0.05);
    reset();
}

void MotionEffect::reset()
{
    for (auto& channel : channels)
    {
        channel.lowStates = {};
        channel.highStates = {};
    }

    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    freeBeats = freeCycles = meanLeftRight = meanLeft = meanRight = 0.0;
    wasPlaying = false;
    historyCountdown = 0;
    correlation.store (1.0f);
    resetState();

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);

    const auto resting = effectKind == Kind::tremolo ? 1.0f : 0.0f;

    for (auto& point : history)
        for (auto& value : point)
            value.store (resting);
}

void MotionEffect::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    // Il tempo del brano: suonando si segue la battuta
    auto bpm = 120.0, ppq = 0.0;
    auto playing = false;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                bpm = juce::jlimit (20.0, 999.0, *songBpm);

            if (const auto songPpq = position->getPpqPosition())
                ppq = *songPpq;

            playing = position->getIsPlaying();
        }

    if (playing && ! wasPlaying)
        freeCycles = 0.0;

    wasPlaying = playing;

    const auto synced = sync->load() > 0.5f;
    const auto beatsPerCycle = noteBeats ((int) note->load());
    const auto hz = (double) rate->load();
    const auto secondsPerCycle = synced ? beatsPerCycle * 60.0 / bpm : 1.0 / hz;
    const auto beatsPerSample = bpm / 60.0 / sampleRate;
    const auto offset = (double) phase->load() / 360.0;
    readParameters (secondsPerCycle);
    cycleSeconds.store (secondsPerCycle);

    const auto cut = (double) lowKeep->load();
    const auto splitting = cut > 21.0;

    if (splitting)
    {
        lowPassCoefficients = EqFilters::lowPass (sampleRate, cut, 0.7071);
        highPassCoefficients = EqFilters::highPass (sampleRate, cut, 0.7071);
    }

    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    const auto correlating = 1.0f - std::exp (-1.0f / (0.3f * (float) sampleRate));
    const auto samplesPerPoint = std::max (1, juce::roundToInt (sampleRate / historyRate));

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    std::array<float, 2> peakIn {}, peakOut {}, shown {};

    for (int i = 0; i < numSamples; ++i)
    {
        const auto beats = playing ? ppq + i * beatsPerSample : freeBeats;
        freeBeats = beats + beatsPerSample;
        double cycles = 0.0;

        if (synced)
        {
            cycles = beats / beatsPerCycle;
        }
        else
        {
            cycles = freeCycles;
            freeCycles += hz / sampleRate;
        }

        const std::array<float, 2> dry { left[i], right[i] };
        std::array<float, 2> low {}, high = dry;

        for (size_t c = 0; c < 2; ++c)
        {
            peakIn[c] = std::max (peakIn[c], std::abs (dry[c]));

            // Sotto Low keep il suono resta com'è (il basso fermo e al centro)
            if (splitting)
            {
                auto& channel = channels[c];
                low[c] = channel.lowStates[1].process (lowPassCoefficients, channel.lowStates[0].process (lowPassCoefficients, dry[c]));
                high[c] = channel.highStates[1].process (highPassCoefficients, channel.highStates[0].process (highPassCoefficients, dry[c]));
            }
        }

        processFrame (high[0], high[1], cycles + offset, shown);

        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();
        std::array<float, 2> out {};

        for (size_t c = 0; c < 2; ++c)
            out[c] = (dry[c] + ((low[c] + high[c]) - dry[c]) * mixAmount) * gainOut;

        meanLeftRight += correlating * ((double) out[0] * out[1] - meanLeftRight);
        meanLeft += correlating * ((double) out[0] * out[0] - meanLeft);
        meanRight += correlating * ((double) out[1] * out[1] - meanRight);

        if (monoCheck.load (std::memory_order_relaxed))
            out[0] = out[1] = 0.5f * (out[0] + out[1]);

        for (size_t c = 0; c < 2; ++c)
        {
            (c == 0 ? left : right)[i] = out[c];
            peakOut[c] = std::max (peakOut[c], std::abs (out[c]));
        }

        if (--historyCountdown <= 0)
        {
            historyCountdown = samplesPerPoint;
            const auto at = historyWrite.load (std::memory_order_relaxed);
            history[(size_t) at][0].store (shown[0], std::memory_order_relaxed);
            history[(size_t) at][1].store (shown[1], std::memory_order_relaxed);
            historyWrite.store ((at + 1) & (historySize - 1), std::memory_order_release);
        }
    }

    freeCycles -= std::floor (freeCycles);
    const auto energy = meanLeft * meanRight;
    correlation.store (energy > 1.0e-12 ? (float) juce::jlimit (-1.0, 1.0, meanLeftRight / std::sqrt (energy)) : 1.0f);
    const auto fall = (float) std::exp (-numSamples / (0.3 * sampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}
