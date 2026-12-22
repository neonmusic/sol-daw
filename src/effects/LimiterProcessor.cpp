#include "LimiterProcessor.h"
#include "LimiterEditor.h"

namespace
{
    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    std::unique_ptr<juce::dsp::Oversampling<float>> makeOversampler()
    {
        // 4 volte i campioni, filtri a fase lineare (le punte restano dove sono), ritardo intero
        return std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    }
}

LimiterProcessor::LimiterProcessor()
    : SolEffect ("Limiter", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    gain = get ("gain");
    ceiling = get ("ceiling");
    attack = get ("attack");
    release = get ("release");
    autoRelease = get ("autoRelease");
    link = get ("link");
    saturate = get ("saturate");
    truePeak = get ("truePeak");
}

juce::AudioProcessorValueTreeState::ParameterLayout LimiterProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    NormalisableRange<float> releaseRange (5.0f, 1000.0f, 0.1f);
    releaseRange.setSkewForCentre (100.0f);

    layout.add (std::make_unique<Float> (ParameterID ("gain", 1), "Gain", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction (decibels)),
                std::make_unique<Float> (ParameterID ("ceiling", 1), "Ceiling", NormalisableRange<float> (-12.0f, 0.0f, 0.1f), -1.0f,
                                         Attributes().withStringFromValueFunction (decibels)),
                std::make_unique<AudioParameterChoice> (ParameterID ("attack", 1), "Attack", StringArray { "Fast", "Normal", "Slow" }, 1),
                std::make_unique<Float> (ParameterID ("release", 1), "Release", releaseRange, 120.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return value >= 1000.0f ? String ("1.00 s") : String (roundToInt (value)) + " ms";
                                         })),
                std::make_unique<AudioParameterBool> (ParameterID ("autoRelease", 1), "Auto release", true),
                std::make_unique<Float> (ParameterID ("link", 1), "Link", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                         Attributes().withStringFromValueFunction (percent)),
                std::make_unique<Float> (ParameterID ("saturate", 1), "Saturate", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction (percent)),
                std::make_unique<AudioParameterBool> (ParameterID ("truePeak", 1), "True peak", true));
    return layout;
}

//==============================================================================

const std::vector<LimiterProcessor::StartingPoint>& LimiterProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points {
        { "Master streaming", { { "gain", 4.0f }, { "ceiling", -1.0f }, { "attack", 1 }, { "autoRelease", 1 }, { "link", 1.0f }, { "saturate", 0.0f }, { "truePeak", 1 } } },
        { "Master club",      { { "gain", 8.0f }, { "ceiling", -0.3f }, { "attack", 0 }, { "autoRelease", 1 }, { "link", 1.0f }, { "saturate", 0.35f }, { "truePeak", 1 } } },
        { "Safety",           { { "gain", 0.0f }, { "ceiling", -0.3f }, { "attack", 2 }, { "autoRelease", 1 }, { "link", 1.0f }, { "saturate", 0.0f }, { "truePeak", 1 } } },
        { "Drum punch",       { { "gain", 6.0f }, { "ceiling", -2.0f }, { "attack", 0 }, { "autoRelease", 0 }, { "release", 40.0f }, { "link", 0.6f },
                                { "saturate", 0.4f }, { "truePeak", 0 } } },
    };

    return points;
}

void LimiterProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

float LimiterProcessor::getHistory (History which, int index) const
{
    const auto at = (historyWrite.load (std::memory_order_acquire) + juce::jlimit (0, historySize - 1, index)) % historySize;
    return history[(size_t) which][(size_t) at].load (std::memory_order_relaxed);
}

//==============================================================================
// I pezzi

void LimiterProcessor::SlidingMinimum::allocate (int capacity)
{
    const auto size = juce::nextPowerOfTwo (std::max (4, capacity + 2));
    values.assign ((size_t) size, 1.0f);
    stamps.assign ((size_t) size, 0);
    mask = size - 1;
    reset();
}

void LimiterProcessor::SlidingMinimum::reset()
{
    head = tail = now = 0;
}

float LimiterProcessor::SlidingMinimum::push (float value) noexcept
{
    ++now;

    while (tail != head && values[(size_t) ((tail - 1) & mask)] >= value)
        --tail;

    values[(size_t) (tail & mask)] = value;
    stamps[(size_t) (tail & mask)] = now;
    ++tail;

    while (stamps[(size_t) (head & mask)] <= now - window)
        ++head;

    return values[(size_t) (head & mask)];
}

void LimiterProcessor::Ring::allocate (int samples)
{
    data.assign ((size_t) juce::nextPowerOfTwo (std::max (4, samples + 1)), 0.0f);
    mask = (int) data.size() - 1;
    write = 0;
}

//==============================================================================

void LimiterProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);

    saturation = makeOversampler();
    detection = makeOversampler();
    saturation->initProcessing ((size_t) maxBlock);
    detection->initProcessing ((size_t) maxBlock);
    detectionCopy.setSize (2, maxBlock);
    saturationLatency = juce::roundToInt (saturation->getLatencyInSamples());

    // Quanto arriva in ritardo la punta misurata a 4 volte i campioni: si misura con un colpo solo
    detectionCopy.clear();
    detectionCopy.setSample (0, 0, 1.0f);
    {
        juce::dsp::AudioBlock<float> block (detectionCopy);
        const auto up = detection->processSamplesUp (block);
        auto loudest = 0.0f;
        size_t where = 0;

        for (size_t i = 0; i < up.getNumSamples(); ++i)
            if (std::abs (up.getSample (0, (int) i)) > loudest)
            {
                loudest = std::abs (up.getSample (0, (int) i));
                where = i;
            }

        detectionLatency = juce::roundToInt ((float) where / 4.0f);
    }

    detection->reset();
    maxLookahead = (int) std::ceil (lookaheadMs.back() * 0.001 * sampleRate);

    for (auto& channel : channels)
    {
        channel.minimum.allocate (maxLookahead + 2);
        channel.average.allocate (maxLookahead + 1);
        channel.gainDelay.allocate (maxLookahead + 1);
        channel.audioDelay.allocate (maxLookahead + detectionLatency + 1);
        channel.peakDelay.allocate (detectionLatency + 1);
    }

    // Il ritardo è sempre lo stesso, qualunque Attack: chi suona prima o dopo resta a tempo
    setLatencySamples (saturationLatency + detectionLatency + maxLookahead);

    smoothGain.reset (sampleRate, 0.05);
    smoothSaturate.reset (sampleRate, 0.05);
    loudness.prepare (sampleRate);
    reset();
}

void LimiterProcessor::reset()
{
    if (saturation != nullptr)
    {
        saturation->reset();
        detection->reset();
    }

    for (auto& channel : channels)
    {
        channel.minimum.reset();
        channel.average.clear();
        channel.gainDelay.clear();
        channel.audioDelay.clear();
        channel.peakDelay.clear();
        channel.sum = 0.0;
        channel.releaseDb = 0.0f;
        std::fill (channel.average.data.begin(), channel.average.data.end(), 1.0f);
        std::fill (channel.gainDelay.data.begin(), channel.gainDelay.data.end(), 1.0f);
    }

    currentLookahead = -1;
    averageReduction = 0.0f;
    smoothGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gain->load()));
    smoothSaturate.setCurrentAndTargetValue (saturate->load());
    historyCount = 0;
    historyPeak = {};

    for (auto& line : history)
        for (auto& value : line)
            value.store (-100.0f);

    for (auto& value : history[(size_t) History::reduction])
        value.store (0.0f);

    for (auto* values : { &levels, &reductionNow })
        for (auto& value : *values)
            value.store (0.0f);
}

void LimiterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0 || saturation == nullptr)
        return;

    const auto rate = (float) currentSampleRate;
    const auto top = juce::Decibels::decibelsToGain (ceiling->load());
    const auto linkAmount = link->load();
    const auto useTruePeak = truePeak->load() > 0.5f;
    const auto automatic = autoRelease->load() > 0.5f;
    const auto manualCoefficient = 1.0f - std::exp (-1.0f / (release->load() * 0.001f * rate));
    const auto averageCoefficient = 1.0f - std::exp (-1.0f / (1.5f * rate)); // un colpo breve quasi non la tocca
    const auto historyStep = std::max (1, (int) (rate / 60.0f));
    smoothGain.setTargetValue (juce::Decibels::decibelsToGain (gain->load()));
    smoothSaturate.setTargetValue (saturate->load());

    // Attack nuovo: la finestra cambia, la media riparte dal guadagno di adesso (niente salti)
    const auto lookahead = std::max (1, (int) std::round (lookaheadMs[(size_t) juce::jlimit (0, 2, (int) attack->load())] * 0.001f * rate));

    if (lookahead != currentLookahead)
    {
        for (auto& channel : channels)
        {
            const auto now = juce::Decibels::decibelsToGain (channel.releaseDb);
            channel.minimum.window = lookahead + 1;
            channel.minimum.reset();
            std::fill (channel.average.data.begin(), channel.average.data.end(), now);
            channel.sum = (double) now * lookahead;
        }

        currentLookahead = lookahead;
    }

    auto peakLeft = 0.0f, peakRight = 0.0f;
    std::array<float, 2> deepest {};

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const auto count = std::min (maxBlock, numSamples - start);
        auto* left = buffer.getWritePointer (0, start);
        auto* right = buffer.getWritePointer (1, start);

        // 1. Gain
        for (int i = 0; i < count; ++i)
        {
            const auto g = smoothGain.getNextValue();
            left[i] *= g;
            right[i] *= g;
            historyPeak[(size_t) History::input] = std::max ({ historyPeak[(size_t) History::input], std::abs (left[i]), std::abs (right[i]) });
        }

        // 2. Saturate: a 4 volte i campioni, una curva morbida che arrotonda le punte verso il tetto
        {
            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) start, (size_t) count);
            auto up = saturation->processSamplesUp (block);
            const auto amount = smoothSaturate.skip (count);

            if (amount > 0.001f)
                for (size_t channel = 0; channel < 2; ++channel)
                {
                    auto* samples = up.getChannelPointer (channel);

                    for (size_t i = 0; i < up.getNumSamples(); ++i)
                        samples[i] += amount * (top * std::tanh (samples[i] / top) - samples[i]);
                }

            saturation->processSamplesDown (block);
        }

        // 3. Le punte, anche fra un campione e l'altro
        for (int channel = 0; channel < 2; ++channel)
            detectionCopy.copyFrom (channel, 0, buffer, channel, start, count);

        juce::dsp::AudioBlock<float> copy (detectionCopy);
        const auto fine = detection->processSamplesUp (copy.getSubBlock (0, (size_t) count));

        // 4. Il guadagno, campione per campione
        for (int i = 0; i < count; ++i)
        {
            std::array<float, 2> input { left[i], right[i] }, peak {};

            for (size_t c = 0; c < 2; ++c)
            {
                peak[c] = channels[c].peakDelay.exchange (std::abs (input[c]), detectionLatency);

                if (useTruePeak)
                {
                    const auto* samples = fine.getChannelPointer (c) + i * 4;
                    peak[c] = std::max ({ peak[c], std::abs (samples[0]), std::abs (samples[1]), std::abs (samples[2]), std::abs (samples[3]) });
                }
            }

            const std::array<float, 2> heard { std::max (peak[0], linkAmount * peak[1]), std::max (peak[1], linkAmount * peak[0]) };

            for (size_t c = 0; c < 2; ++c)
            {
                auto& channel = channels[c];

                // Quanto serve scendere; il minimo di quello che arriva (guardando avanti); una rampa morbida
                const auto needed = heard[c] > top ? top / heard[c] : 1.0f;
                const auto lowest = channel.minimum.push (needed);
                channel.sum += lowest - channel.average.exchange (lowest, lookahead);
                const auto smooth = (float) juce::jlimit (0.0, 1.0, channel.sum / lookahead);
                const auto smoothDb = juce::Decibels::gainToDecibels (smooth, -60.0f);

                // Scende subito (la rampa c'è già), risale con la Release
                if (smoothDb < channel.releaseDb)
                {
                    channel.releaseDb = smoothDb;
                }
                else
                {
                    // Auto: dopo un colpo breve in fretta (25 ms), quando schiaccia a lungo piano (fino a 600 ms)
                    const auto coefficient = automatic ? 1.0f - std::exp (-1.0f / ((0.025f + 0.575f * juce::jlimit (0.0f, 1.0f, averageReduction / 6.0f)) * rate))
                                                       : manualCoefficient;
                    channel.releaseDb += coefficient * (smoothDb - channel.releaseDb);
                }

                const auto applied = channel.gainDelay.exchange (juce::Decibels::decibelsToGain (channel.releaseDb), maxLookahead - lookahead);
                const auto delayed = channel.audioDelay.exchange (input[c], maxLookahead + detectionLatency);
                const auto out = juce::jlimit (-top, top, delayed * applied); // sicurezza: mai oltre il tetto
                (c == 0 ? left : right)[i] = out;
                deepest[c] = std::max (deepest[c], -juce::Decibels::gainToDecibels (applied, -60.0f));
            }

            // Quanto schiaccia in media (per Auto release)
            averageReduction += averageCoefficient * (-std::min (channels[0].releaseDb, channels[1].releaseDb) - averageReduction);
            peakLeft = std::max (peakLeft, std::abs (left[i]));
            peakRight = std::max (peakRight, std::abs (right[i]));
            historyPeak[(size_t) History::output] = std::max ({ historyPeak[(size_t) History::output], std::abs (left[i]), std::abs (right[i]) });
            historyPeak[(size_t) History::reduction] = std::max (historyPeak[(size_t) History::reduction], -std::min (channels[0].releaseDb, channels[1].releaseDb));

            // La storia per il pannello: 60 punti al secondo
            if (++historyCount >= historyStep)
            {
                const auto at = historyWrite.load (std::memory_order_relaxed);
                history[(size_t) History::input][(size_t) at].store (juce::Decibels::gainToDecibels (historyPeak[(size_t) History::input], -100.0f), std::memory_order_relaxed);
                history[(size_t) History::output][(size_t) at].store (juce::Decibels::gainToDecibels (historyPeak[(size_t) History::output], -100.0f), std::memory_order_relaxed);
                history[(size_t) History::reduction][(size_t) at].store (historyPeak[(size_t) History::reduction], std::memory_order_relaxed);
                historyWrite.store ((at + 1) % historySize, std::memory_order_release);
                historyPeak = {};
                historyCount = 0;
            }
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));

    for (size_t c = 0; c < 2; ++c)
        reductionNow[c].store (std::max (deepest[c], reductionNow[c].load() * fall));

    loudness.process (buffer, numSamples);
}

juce::AudioProcessorEditor* LimiterProcessor::createEditor()
{
    return new LimiterEditor (*this);
}
