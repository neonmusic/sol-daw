#include "SweepEffect.h"

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String degrees (float value, int) { return juce::String (juce::roundToInt (value)) + juce::String::fromUTF8 ("\xc2\xb0"); }

    juce::String milliseconds (float value, int)
    {
        if (value >= 1000.0f)
            return juce::String (value / 1000.0f, 2) + " s";

        return value < 10.0f ? juce::String (value, 1) + " ms" : juce::String (juce::roundToInt (value)) + " ms";
    }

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

    constexpr std::array<std::pair<const char*, double>, SweepEffect::numNotes> notes { { { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 },
                                                                                          { "1/2", 2.0 }, { "1/4 D", 1.5 }, { "1/4", 1.0 },
                                                                                          { "1/8 D", 0.75 }, { "1/8", 0.5 }, { "1/16", 0.25 } } };
    constexpr float envelopeReach = 1.3f; // Envelope al 100 %: quanto sposta (nelle stesse unità dell'LFO)
}

SweepEffect::SweepEffect (const juce::String& nameToShow, juce::AudioProcessorValueTreeState::ParameterLayout layout)
    : SolEffect (nameToShow, std::move (layout))
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    lfoOn = get ("lfoOn");
    shape = get ("shape");
    sync = get ("sync");
    note = get ("note");
    rate = get ("rate");
    depth = get ("depth");
    stereo = get ("stereo");
    phase = get ("phase");
    endless = get ("endless");
    envOn = get ("envOn");
    envAmount = get ("envAmount");
    envSense = get ("envSense");
    envAttack = get ("envAttack");
    envRelease = get ("envRelease");
    mix = get ("mix");
    output = get ("output");
    lowCut = get ("lowCut");
    warmth = get ("warmth");
    autoGain = get ("autoGain");
}

juce::String SweepEffect::shapeName (int which)
{
    static const std::array<const char*, numShapes> names { "Sine", "Triangle", "Random" };
    return names[(size_t) juce::jlimit (0, numShapes - 1, which)];
}

juce::String SweepEffect::noteName (int which) { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].first; }
double SweepEffect::noteBeats (int which)      { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].second; }

float SweepEffect::shapeValue (int which, double cycles) noexcept
{
    const auto turn = std::floor (cycles);
    const auto position = (float) (cycles - turn);

    switch (which)
    {
        case 0: return std::sin (juce::MathConstants<float>::twoPi * position);

        case 1:
        {
            auto shifted = position + 0.25f; // parte da zero salendo, come il seno
            shifted -= std::floor (shifted);
            return 1.0f - 4.0f * std::abs (shifted - 0.5f);
        }

        default: break;
    }

    // Random: un punto a caso a ogni giro, e ci si scivola (niente scalini)
    const auto from = hashed ((juce::int64) turn), to = hashed ((juce::int64) turn + 1);
    return from + (to - from) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * position));
}

void SweepEffect::addSharedParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout, int defaultNote, float defaultDepth)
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
    const auto dbText = Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; });

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("lfoOn", 1), "LFO", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("shape", 1), "LFO shape", shapes, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("sync", 1), "Sync", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("note", 1), "Rate (note)", noteNames, defaultNote));
    layout.add (std::make_unique<Float> (ParameterID ("rate", 1), "Rate", logRange (0.02f, 10.0f), 0.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 2) + " Hz"; })));
    layout.add (std::make_unique<Float> (ParameterID ("depth", 1), "Depth", NormalisableRange<float> (0.0f, 1.0f), defaultDepth, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("stereo", 1), "Stereo", NormalisableRange<float> (0.0f, 180.0f, 1.0f), 90.0f,
                                         Attributes().withStringFromValueFunction (degrees)));
    layout.add (std::make_unique<Float> (ParameterID ("phase", 1), "Phase", NormalisableRange<float> (0.0f, 360.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction (degrees)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("endless", 1), "Endless", StringArray { "Off", "Rise", "Fall" }, 0));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("envOn", 1), "Envelope", false));
    layout.add (std::make_unique<Float> (ParameterID ("envAmount", 1), "Envelope amount", NormalisableRange<float> (-1.0f, 1.0f), 0.4f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = roundToInt (value * 100.0f);
                                             return amount == 0 ? String ("0 %") : (amount > 0 ? "+" : "") + String (amount) + " %";
                                         })));
    layout.add (std::make_unique<Float> (ParameterID ("envSense", 1), "Envelope sensitivity", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dbText));
    layout.add (std::make_unique<Float> (ParameterID ("envAttack", 1), "Envelope attack", logRange (1.0f, 200.0f), 20.0f,
                                         Attributes().withStringFromValueFunction (milliseconds)));
    layout.add (std::make_unique<Float> (ParameterID ("envRelease", 1), "Envelope release", logRange (20.0f, 2000.0f), 250.0f,
                                         Attributes().withStringFromValueFunction (milliseconds)));

    layout.add (std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 0.5f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dbText));
    layout.add (std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 500.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<Float> (ParameterID ("warmth", 1), "Warmth", NormalisableRange<float> (0.0f, 1.0f), 0.3f, percentText));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", true));
}

void SweepEffect::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

float SweepEffect::getCoreValue (int core, int channel) const
{
    return coreValues[(size_t) juce::jlimit (0, numCores - 1, core)][(size_t) juce::jlimit (0, 1, channel)].load();
}

float SweepEffect::getCoreWeight (int core) const
{
    return coreWeights[(size_t) juce::jlimit (0, numCores - 1, core)].load();
}

//==============================================================================

void SweepEffect::prepareToPlay (double newSampleRate, int maximumExpectedSamplesPerBlock)
{
    sampleRate = newSampleRate;

    for (auto* smoothed : { &smoothDepth, &smoothMix, &smoothOutput, &smoothStereo })
        smoothed->reset (newSampleRate, 0.05);

    prepareCores (newSampleRate, maximumExpectedSamplesPerBlock);
    reset();
    setLatencySamples (latencyNow());
}

void SweepEffect::reset()
{
    for (auto& channel : channels)
    {
        channel.lowStates = {};
        channel.highStates = {};
        channel.warmState.reset();
        channel.control.fill (0.0f);
        channel.dcIn = channel.dcOut = 0.0f;
    }

    resetCores();
    smoothDepth.setCurrentAndTargetValue (depth->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothStereo.setCurrentAndTargetValue (stereo->load());
    follower = 0.0f;
    endlessWeight = endless->load() > 0.5f ? 1.0f : 0.0f;
    compensation = 1.0f;
    currentMix = mix->load();
    freeBeats = lfoCycles = endlessCycles = 0.0;
    meanIn = meanOut = meanLeftRight = meanLeft = meanRight = 0.0;
    wasPlaying = false;
    correlation.store (1.0f);

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);

    for (int core = 0; core < numCores; ++core)
    {
        coreWeights[(size_t) core].store (core == 0 ? 1.0f - endlessWeight : 0.0f);

        for (auto& value : coreValues[(size_t) core])
            value.store ((float) valueFor (0.0f));
    }
}

void SweepEffect::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    if (latencyNow() != getLatencySamples())
        setLatencySamples (latencyNow());

    // Il tempo del brano: suonando, LFO ed Endless seguono la battuta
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
        lfoCycles = endlessCycles = 0.0;

    wasPlaying = playing;
    beginBlock();

    const auto cut = (double) lowCut->load();
    const auto splitting = cut > 21.0;

    if (splitting)
    {
        lowPassCoefficients = EqFilters::lowPass (sampleRate, cut, 0.7071);
        highPassCoefficients = EqFilters::highPass (sampleRate, cut, 0.7071);
    }

    const auto warm = warmth->load();
    warmCoefficients = warm > 0.01f ? EqFilters::lowPass (sampleRate, std::min (0.45 * sampleRate, 20000.0 * std::pow (0.3, (double) warm)), 0.6)
                                    : EqFilters::Coefficients {};
    const auto saturation = 1.0f + 3.0f * warm;

    const auto samplesPerSecond = (float) sampleRate;
    const auto beatsPerSample = bpm / 60.0 / sampleRate;
    const auto synced = sync->load() > 0.5f;
    const auto beatsPerCycle = noteBeats ((int) note->load());
    const auto hz = (double) rate->load();
    const auto form = juce::jlimit (0, numShapes - 1, (int) shape->load());
    const auto useLfo = lfoOn->load() > 0.5f;
    const auto offset = (double) phase->load() / 360.0;
    const auto which = (Endless) juce::jlimit (0, 2, (int) endless->load());
    const auto direction = which == Endless::fall ? -1.0 : 1.0;
    const auto endlessTarget = which == Endless::off ? 0.0f : 1.0f;

    const auto useEnvelope = envOn->load() > 0.5f;
    const auto attack = 1.0f - std::exp (-1.0f / (envAttack->load() * 0.001f * samplesPerSecond));
    const auto release = 1.0f - std::exp (-1.0f / (envRelease->load() * 0.001f * samplesPerSecond));
    const auto sense = envSense->load();
    const auto envReach = envAmount->load() * envelopeReach;

    const auto fade = 1.0f - std::exp (-1.0f / (0.05f * samplesPerSecond));      // Endless entra ed esce in 50 ms
    const auto follow = 1.0f - std::exp (-1.0f / (0.002f * samplesPerSecond));   // il controllo: niente scalini
    const auto averaging = 1.0f - std::exp (-1.0f / (1.5f * samplesPerSecond));
    const auto correlating = 1.0f - std::exp (-1.0f / (0.3f * samplesPerSecond));
    const auto automatic = autoGain->load() > 0.5f;

    smoothDepth.setTargetValue (depth->load());
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothStereo.setTargetValue (stereo->load());

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    std::array<float, 2> peakIn {}, peakOut {};
    double lastCycles = 0.0, lastScan = 0.0;
    std::array<float, numCores> lastWeights {};

    for (int i = 0; i < numSamples; ++i)
    {
        const auto beats = playing ? ppq + i * beatsPerSample : freeBeats;
        freeBeats = beats + beatsPerSample;

        // LFO e scansione di Endless: a tempo (dalla battuta) o in Hz
        double cycles = 0.0, scan = 0.0;

        if (synced)
        {
            cycles = scan = beats / beatsPerCycle;
        }
        else
        {
            cycles = lfoCycles;
            scan = endlessCycles;
            lfoCycles += hz / sampleRate;
            endlessCycles += hz / sampleRate;
        }

        cycles += offset;
        scan += offset;
        lastCycles = cycles;
        lastScan = scan;

        const auto amount = smoothDepth.getNextValue();
        const auto spread = (double) smoothStereo.getNextValue() / 360.0;
        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();
        currentMix = mixAmount;

        // Envelope: il volume medio (non ogni picco), da -48 dB (niente) a 0 dB (tutto)
        const auto power = std::max (left[i] * left[i], right[i] * right[i]);
        follower += (power > follower ? attack : release) * (power - follower);
        const auto envelope = juce::jlimit (0.0f, 1.0f, (10.0f * std::log10 (std::max (follower, 1.0e-12f)) + 48.0f + sense) / 48.0f);
        const auto envControl = useEnvelope ? envReach * envelope : 0.0f;

        endlessWeight += fade * (endlessTarget - endlessWeight);
        nextSample();

        const auto dryGain = std::min (1.0f, 2.0f * (1.0f - mixAmount));
        const auto wetGain = std::min (1.0f, 2.0f * mixAmount);
        std::array<float, 2> out {};

        for (size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];
            const auto x = c == 0 ? left[i] : right[i];
            peakIn[c] = std::max (peakIn[c], std::abs (x));
            meanIn += averaging * 0.5 * ((double) x * x - meanIn);
            const auto dry = alignDry ((int) c, x);

            // Low cut: sotto la frequenza il suono non entra nell'effetto (resta asciutto, allineato al pulito)
            auto high = x, low = 0.0f;

            if (splitting)
            {
                high = channel.highStates[1].process (highPassCoefficients, channel.highStates[0].process (highPassCoefficients, x));
                low = channel.lowStates[1].process (lowPassCoefficients, channel.lowStates[0].process (lowPassCoefficients, dry));
            }

            if (warm > 0.01f)
                high = std::tanh (saturation * high) / saturation;

            const auto side = c == 1 ? spread : 0.0;
            auto wet = 0.0f;

            // La copia dell'LFO
            if (endlessWeight < 0.9999f)
            {
                const auto target = (useLfo ? amount * shapeValue (form, cycles + side) : 0.0f) + envControl;
                channel.control[0] += follow * (target - channel.control[0]);
                const auto value = valueFor (channel.control[0]);
                wet += (1.0f - endlessWeight) * processCore (0, (int) c, high, value);
                coreValues[0][c].store ((float) value, std::memory_order_relaxed);
                lastWeights[0] = 1.0f - endlessWeight;
            }

            // Le tre copie di Endless: salgono (o scendono) sfasate di un terzo, entrano e sfumano (sin²: la somma
            // dei pesi è sempre 1.5)
            if (endlessWeight > 1.0e-4f)
            {
                for (int k = 1; k < numCores; ++k)
                {
                    auto r = direction * (scan + side) + (double) (k - 1) / 3.0;
                    r -= std::floor (r);
                    const auto rising = (float) r;
                    channel.control[(size_t) k] = (2.0f * rising - 1.0f) * amount + envControl;
                    const auto value = valueFor (channel.control[(size_t) k]);
                    const auto bell = std::sin (juce::MathConstants<float>::pi * rising);
                    const auto weight = endlessWeight * bell * bell / 1.5f;
                    wet += weight * processCore (k, (int) c, high, value);
                    coreValues[(size_t) k][c].store ((float) value, std::memory_order_relaxed);

                    if (c == 0)
                        lastWeights[(size_t) k] = weight;
                }
            }
            else
            {
                for (int k = 1; k < numCores; ++k)
                    lastWeights[(size_t) k] = 0.0f;
            }

            if (endlessWeight >= 0.9999f)
                lastWeights[0] = 0.0f;

            // Il colore (Warmth) e via la continua
            wet = channel.warmState.process (warmCoefficients, wet);
            const auto blocked = wet - channel.dcIn + 0.9995f * channel.dcOut;
            channel.dcIn = wet;
            channel.dcOut = blocked;

            out[c] = (dry * dryGain + (low + blocked) * wetGain) / (dryGain + wetGain);
            meanOut += averaging * 0.5 * ((double) out[c] * out[c] - meanOut);
        }

        // Auto gain: lento, al massimo +/- 6 dB
        if (automatic)
        {
            if (meanIn > 1.0e-9 && meanOut > 1.0e-12)
                compensation += averaging * (juce::jlimit (0.5f, 2.0f, (float) std::sqrt (meanIn / meanOut)) - compensation);
        }
        else
        {
            compensation += averaging * (1.0f - compensation);
        }

        for (auto& value : out)
            value *= compensation * gainOut;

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
    }

    // I giri restano piccoli (niente perdita di precisione dopo ore)
    lfoCycles -= std::floor (lfoCycles);
    endlessCycles -= std::floor (endlessCycles);

    lfoPhase.store ((float) (lastCycles - std::floor (lastCycles)));
    auto scanned = direction * lastScan;
    endlessPhase.store ((float) (scanned - std::floor (scanned)));

    for (size_t k = 0; k < (size_t) numCores; ++k)
        coreWeights[k].store (lastWeights[k]);

    const auto energy = meanLeft * meanRight;
    correlation.store (energy > 1.0e-12 ? (float) juce::jlimit (-1.0, 1.0, meanLeftRight / std::sqrt (energy)) : 1.0f);
    const auto fall = (float) std::exp (-numSamples / (0.3 * sampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}
