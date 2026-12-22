#include "SaturationProcessor.h"
#include "SaturationEditor.h"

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

    // Una curva che parte dritta (pendenza 1) e si piega: più è alto power, più il ginocchio è duro
    float knee (float v, float power) noexcept
    {
        return v / std::pow (1.0f + std::pow (std::abs (v), power), 1.0f / power);
    }

    float kneeSlope (float v, float power) noexcept
    {
        return 1.0f / std::pow (1.0f + std::pow (std::abs (v), power), 1.0f + 1.0f / power);
    }

    // La curva spostata di offset (l'asimmetria), che passa per lo zero con pendenza 1
    float biased (float v, float offset, float power) noexcept
    {
        return (knee (v + offset, power) - knee (offset, power)) / kneeSlope (offset, power);
    }

    // La valvola: sopra si piega morbida fino a 1, sotto prima e più in basso (fino a 0.45): due lati diversi,
    // armoniche pari anche spingendo forte
    constexpr float tubeLow = 2.2f;

    float tubeCurve (float v) noexcept
    {
        return v >= 0.0f ? std::tanh (v) : std::tanh (v * tubeLow) / tubeLow;
    }

    float tubeSlope (float v) noexcept
    {
        const auto t = std::tanh (v >= 0.0f ? v : v * tubeLow);
        return 1.0f - t * t;
    }

    EqFilters::Coefficients scaled (EqFilters::Coefficients c, float decibels)
    {
        const auto k = juce::Decibels::decibelsToGain ((double) decibels);
        c.b0 *= k;
        c.b1 *= k;
        c.b2 *= k;
        return c;
    }

    // Un'inclinazione: gli acuti su di amount dB, tutto giù della metà (il volume resta circa quello)
    EqFilters::Coefficients tilt (double sampleRate, float amount)
    {
        return std::abs (amount) < 0.01f ? EqFilters::Coefficients {} : scaled (EqFilters::highShelf (sampleRate, 1000.0, amount, 0.6), -amount * 0.5f);
    }
}

SaturationProcessor::SaturationProcessor()
    : SolEffect ("Saturation", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    mode = get ("mode");
    drive = get ("drive");
    bias = get ("bias");
    color = get ("color");
    tone = get ("tone");
    mix = get ("mix");
    output = get ("output");
    autoGain = get ("autoGain");
    lowCut = get ("lowCut");
    highCut = get ("highCut");
}

juce::String SaturationProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Tube", "Tape", "Transistor", "Hard" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout SaturationProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray modes;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    const auto signedPercent = Attributes().withStringFromValueFunction ([] (float value, int)
    {
        const auto amount = roundToInt (value * 100.0f);
        return amount == 0 ? String ("0 %") : (amount > 0 ? "+" : "") + String (amount) + " %";
    });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Mode", modes, 0),
                std::make_unique<Float> (ParameterID ("drive", 1), "Drive", NormalisableRange<float> (0.0f, 1.0f), 0.3f, Attributes().withStringFromValueFunction (percent)),
                std::make_unique<Float> (ParameterID ("bias", 1), "Bias", NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPercent),
                std::make_unique<Float> (ParameterID ("color", 1), "Color", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = roundToInt (std::abs (value) * 100.0f);
                                             return amount == 0 ? String ("Neutral") : (value < 0.0f ? "Dark " : "Bright ") + String (amount);
                                         })),
                std::make_unique<Float> (ParameterID ("tone", 1), "Tone", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto db = value * 6.0f;
                                             return std::abs (db) < 0.05f ? String ("Flat") : (db > 0.0f ? "+" : "") + String (db, 1) + " dB";
                                         })),
                std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, Attributes().withStringFromValueFunction (percent)),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })),
                std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", true),
                std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 500.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })),
                std::make_unique<Float> (ParameterID ("highCut", 1), "High cut", logRange (2000.0f, 20000.0f), 20000.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value > 19900.0f ? String ("off") : EqFilters::hzText (value); })));
    return layout;
}

//==============================================================================
// Le curve

float SaturationProcessor::driveGainFor (Mode which, float amount)
{
    return juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 1.0f, amount) * (which == Mode::hard ? 36.0f : 30.0f));
}

float SaturationProcessor::shape (Mode which, float sample, float driveGain, float biasAmount, float level) noexcept
{
    const auto u = driveGain * sample;

    switch (which)
    {
        case Mode::tube:
        {
            // Già spostata di suo (armoniche pari); suonando forte si sposta ancora un po'
            // Il punto di lavoro si sposta con quanto suona (level, nella stessa scala di u): anche spinta forte la
            // valvola resta asimmetrica nel tempo (le armoniche pari restano). Il volume si misura dal punto fermo
            const auto rest = 0.1f + 0.5f * biasAmount;
            const auto offset = rest + level;
            return (tubeCurve (u + offset) - tubeCurve (offset)) / tubeSlope (rest);
        }

        case Mode::tape:       return biased (u, 0.3f * biasAmount, 1.3f);
        case Mode::transistor: return biased (u, 0.4f * biasAmount, 4.0f);
        case Mode::hard:       return biased (u, 0.5f * biasAmount, 24.0f);
    }

    return u;
}

std::array<float, 10> SaturationProcessor::harmonics (float amplitude) const
{
    constexpr int size = 256;
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    const auto gainIn = driveGainFor (which, drive->load());
    const auto offset = bias->load();
    std::array<float, size> wave {};

    for (int n = 0; n < size; ++n)
        wave[(size_t) n] = shape (which, amplitude * std::sin (juce::MathConstants<float>::twoPi * (float) n / size), gainIn, offset,
                                  amplitude * gainIn * 0.6f);

    std::array<float, 10> result {};
    auto fundamental = 1.0e-9f;

    for (int h = 1; h <= 10; ++h)
    {
        auto re = 0.0, im = 0.0;

        for (int n = 0; n < size; ++n)
        {
            const auto angle = juce::MathConstants<double>::twoPi * h * n / size;
            re += wave[(size_t) n] * std::cos (angle);
            im -= wave[(size_t) n] * std::sin (angle);
        }

        const auto magnitude = (float) std::sqrt (re * re + im * im);

        if (h == 1)
            fundamental = std::max (fundamental, magnitude);

        result[(size_t) h - 1] = juce::Decibels::gainToDecibels (magnitude / fundamental, -100.0f);
    }

    return result;
}

//==============================================================================

const std::vector<SaturationProcessor::StartingPoint>& SaturationProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points {
        { "Warm bass",     { { "mode", 0 }, { "drive", 0.35f }, { "bias", 0.2f }, { "color", -0.3f }, { "tone", 0.0f }, { "mix", 1.0f }, { "lowCut", 100.0f }, { "highCut", 20000.0f } } },
        { "Vocal warmth",  { { "mode", 0 }, { "drive", 0.2f }, { "bias", 0.1f }, { "color", 0.1f }, { "tone", 0.1f }, { "mix", 0.6f }, { "lowCut", 150.0f }, { "highCut", 16000.0f } } },
        { "Tape glue",     { { "mode", 1 }, { "drive", 0.3f }, { "bias", 0.0f }, { "color", 0.0f }, { "tone", 0.0f }, { "mix", 1.0f }, { "lowCut", 20.0f }, { "highCut", 20000.0f } } },
        { "Crunchy synth", { { "mode", 2 }, { "drive", 0.5f }, { "bias", 0.0f }, { "color", 0.3f }, { "tone", -0.1f }, { "mix", 1.0f }, { "lowCut", 120.0f }, { "highCut", 12000.0f } } },
        { "Drum smash",    { { "mode", 3 }, { "drive", 0.45f }, { "bias", 0.0f }, { "color", 0.2f }, { "tone", 0.0f }, { "mix", 0.5f }, { "lowCut", 20.0f }, { "highCut", 14000.0f } } },
        { "Destroy",       { { "mode", 3 }, { "drive", 0.85f }, { "bias", 0.4f }, { "color", 0.5f }, { "tone", -0.2f }, { "mix", 1.0f }, { "lowCut", 20.0f }, { "highCut", 9000.0f } } },
    };

    return points;
}

void SaturationProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

//==============================================================================

void SaturationProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);

    // 4 volte i campioni, filtri a fase lineare, ritardo intero (il suono pulito si allinea)
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    latency = juce::roundToInt (oversampling->getLatencyInSamples());
    setLatencySamples (latency);

    crossover.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
    crossover.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);

    for (auto& channel : channels)
    {
        channel.dry.allocate (latency + 1);
        channel.low.allocate (latency + 1);
    }

    dryChunk.setSize (2, maxBlock);
    lowChunk.setSize (2, maxBlock);

    smoothDrive.reset (sampleRate * 4.0, 0.05);
    smoothBias.reset (sampleRate * 4.0, 0.05);
    smoothMix.reset (sampleRate, 0.05);
    smoothOutput.reset (sampleRate, 0.05);
    smoothLowCut.reset (sampleRate, 0.05);
    reset();
}

void SaturationProcessor::reset()
{
    if (oversampling != nullptr)
        oversampling->reset();

    crossover.reset();

    for (auto& channel : channels)
    {
        for (auto& state : channel.states)
            state.reset();

        channel.dry.clear();
        channel.low.clear();
        channel.fast = channel.slow = channel.breath = channel.dcIn = channel.dcOut = 0.0f;
        channel.meanIn = channel.meanOut = 0.0;
    }

    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    smoothDrive.setCurrentAndTargetValue (driveGainFor (which, drive->load()));
    smoothBias.setCurrentAndTargetValue (bias->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothLowCut.setCurrentAndTargetValue (lowCut->load());
    compensation = autoGain->load() > 0.5f ? 1.0f / driveGainFor (which, drive->load()) : 1.0f;

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);
}

void SaturationProcessor::updateFilters()
{
    const auto rate = currentSampleRate;
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    const auto amount = drive->load();
    const auto colorAmount = color->load();

    filters[preColor] = tilt (rate, colorAmount * 6.0f);
    filters[postColor] = tilt (rate, -colorAmount * 4.0f);
    filters[toneFilter] = tilt (rate, tone->load() * 6.0f);
    filters[preMode] = which == Mode::transistor ? EqFilters::peak (rate, 900.0, 9.0, 0.7) : EqFilters::Coefficients {};
    filters[postMode] = which == Mode::transistor ? EqFilters::peak (rate, 900.0, -9.0, 0.7) : EqFilters::Coefficients {};
    filters[tapeLossFilter] = which == Mode::tape ? EqFilters::lowPass (rate, 20000.0 * std::pow (0.35, (double) amount), 0.6) : EqFilters::Coefficients {};
    filters[tapeBumpFilter] = which == Mode::tape ? EqFilters::peak (rate, 80.0, 2.0 * amount, 1.0) : EqFilters::Coefficients {};
    filters[highCutFilter] = highCut->load() < 19900.0f ? EqFilters::lowPass (rate, highCut->load(), 0.71) : EqFilters::Coefficients {};
}

void SaturationProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0 || oversampling == nullptr)
        return;

    updateFilters();
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    const auto amount = drive->load();
    const auto fastRate = (float) currentSampleRate * 4.0f;
    const auto coefficient = [fastRate] (float seconds) { return 1.0f - std::exp (-1.0f / (seconds * fastRate)); };
    const auto attackFast = coefficient (0.001f), releaseFast = coefficient (0.03f);
    const auto attackSlow = coefficient (0.03f), releaseSlow = coefficient (0.2f);
    const auto breathIn = coefficient (0.005f), breathOut = coefficient (0.12f);
    const auto averaging = 1.0f - std::exp (-1.0f / (0.3f * (float) currentSampleRate));
    const auto automatic = autoGain->load() > 0.5f;

    smoothDrive.setTargetValue (driveGainFor (which, amount));
    smoothBias.setTargetValue (bias->load());
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothLowCut.setTargetValue (lowCut->load());
    crossover.setCutoffFrequency (smoothLowCut.skip (numSamples));

    std::array<float, 2> peakIn {}, peakOut {};

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const auto count = std::min (maxBlock, numSamples - start);
        std::array<float*, 2> data { buffer.getWritePointer (0, start), buffer.getWritePointer (1, start) };

        // 1. Prima, a campioni normali: i bassi puliti da parte (Low cut), il resto passa per Color e (Transistor)
        //    i medi su; il suono pulito si tiene per il Mix
        for (size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];

            for (int i = 0; i < count; ++i)
            {
                const auto x = data[c][i];
                peakIn[c] = std::max (peakIn[c], std::abs (x));
                float low = 0.0f, high = 0.0f;
                crossover.processSample ((int) c, x, low, high);
                dryChunk.setSample ((int) c, i, x);
                lowChunk.setSample ((int) c, i, low);
                channel.meanIn += averaging * ((double) high * high - channel.meanIn);
                auto value = channel.states[preColor].process (filters[preColor], high);
                data[c][i] = channel.states[preMode].process (filters[preMode], value);
            }
        }

        // 2. La curva, a 4 volte i campioni
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) start, (size_t) count);
        auto up = oversampling->processSamplesUp (block);
        const auto upCount = up.getNumSamples();

        for (size_t i = 0; i < upCount; ++i)
        {
            const auto gainIn = smoothDrive.getNextValue();
            const auto offset = smoothBias.getNextValue();

            for (size_t c = 0; c < 2; ++c)
            {
                auto& channel = channels[c];
                auto* samples = up.getChannelPointer (c);
                auto x = samples[i];
                const auto size = std::abs (x);

                if (which == Mode::tube)
                {
                    channel.breath += (size > channel.breath ? breathIn : breathOut) * (size - channel.breath);
                }
                else if (which == Mode::tape)
                {
                    // Gli attacchi (l'inviluppo veloce sopra quello lento) si abbassano un po' prima del nastro
                    channel.fast += (size > channel.fast ? attackFast : releaseFast) * (size - channel.fast);
                    channel.slow += (size > channel.slow ? attackSlow : releaseSlow) * (size - channel.slow);
                    const auto attack = std::max (0.0f, channel.fast / std::max (channel.slow, 1.0e-4f) - 1.0f);
                    x /= 1.0f + amount * 0.8f * std::min (attack, 3.0f);
                }

                samples[i] = shape (which, x, gainIn, offset, channel.breath * gainIn * 0.6f);
            }
        }

        oversampling->processSamplesDown (block);

        // 3. Dopo: via la continua, i medi a posto, il nastro, Color, Tone, High cut; Auto gain; i bassi puliti;
        //    il Mix con il suono pulito allineato
        for (int i = 0; i < count; ++i)
        {
            const auto mixAmount = smoothMix.getNextValue();
            const auto gainOut = smoothOutput.getNextValue();
            std::array<float, 2> wet {};

            for (size_t c = 0; c < 2; ++c)
            {
                auto& channel = channels[c];
                auto value = data[c][i];
                const auto blocked = value - channel.dcIn + 0.9995f * channel.dcOut;
                channel.dcIn = value;
                channel.dcOut = blocked;
                value = blocked;

                for (auto filter : { postMode, tapeLossFilter, tapeBumpFilter, postColor, toneFilter, highCutFilter })
                    value = channel.states[(size_t) filter].process (filters[(size_t) filter], value);

                channel.meanOut += averaging * ((double) value * value - channel.meanOut);
                wet[c] = value;
            }

            // Auto gain: quello che esce forte come quello che entrava
            if (automatic)
            {
                const auto in = channels[0].meanIn + channels[1].meanIn, out = channels[0].meanOut + channels[1].meanOut;

                if (in > 1.0e-9 && out > 1.0e-12)
                    compensation += averaging * (juce::jlimit (0.015f, 4.0f, (float) std::sqrt (in / out)) - compensation);
            }
            else
            {
                compensation += averaging * (1.0f - compensation);
            }

            for (size_t c = 0; c < 2; ++c)
            {
                auto& channel = channels[c];
                // Il suono pulito e i bassi, in ritardo quanto la curva a 4 volte i campioni
                const auto low = channel.low.exchange (lowChunk.getSample ((int) c, i), latency);
                const auto dry = channel.dry.exchange (dryChunk.getSample ((int) c, i), latency);
                const auto out = ((wet[c] * compensation + low) * mixAmount + dry * (1.0f - mixAmount)) * gainOut;
                data[c][i] = out;
                peakOut[c] = std::max (peakOut[c], std::abs (out));
            }
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}

juce::AudioProcessorEditor* SaturationProcessor::createEditor()
{
    return new SaturationEditor (*this);
}
