#include "ChorusProcessor.h"
#include "ChorusEditor.h"

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String signedPercent (float value, int)
    {
        const auto amount = juce::roundToInt (value * 100.0f);
        return amount == 0 ? juce::String ("0 %") : (amount > 0 ? "+" : "") + juce::String (amount) + " %";
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    // Come si comporta ogni carattere: quanto si muove al massimo (ms), quanto le voci sono diverse tra loro nel
    // ritardo e nella velocità, quanto veloce si muovono tra sinistra e destra (rispetto a Rate)
    struct Character
    {
        float depthMs, delaySpread, rateSpread, motionSpeed;
    };

    constexpr std::array<Character, ChorusProcessor::numModes> characters { { { 3.0f, 0.15f, 0.12f, 0.31f },    // Classic
                                                                              { 2.0f, 0.25f, 0.08f, 0.27f },    // Ensemble
                                                                              { 6.0f, 0.35f, 0.25f, 0.5f },     // Deep
                                                                              { 2.5f, 0.0f, 0.0f, 0.0f } } };   // Vibrato

    constexpr float toneDb = 8.0f;
    constexpr double maxDelayMs = 60.0;

    // Dove sta ogni voce con tante voci accese: una a sinistra, una a destra, poi verso il centro
    float basePan (int voice, int count)
    {
        if (count <= 1)
            return 0.0f;

        const auto slot = voice % 2 == 0 ? voice / 2 : count - 1 - (voice - 1) / 2;
        return -1.0f + 2.0f * (float) juce::jlimit (0, count - 1, slot) / (float) (count - 1);
    }
}

ChorusProcessor::ChorusProcessor()
    : SolEffect ("Chorus", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    mode = get ("mode");
    rate = get ("rate");
    sync = get ("sync");
    note = get ("note");
    depth = get ("depth");
    delay = get ("delay");
    voices = get ("voices");
    width = get ("width");
    motion = get ("motion");
    feedback = get ("feedback");
    tone = get ("tone");
    mix = get ("mix");
    output = get ("output");
    lowCut = get ("lowCut");
    warmth = get ("warmth");

    for (int v = 0; v < maxVoices; ++v)
        voiceStates[(size_t) v].random.setSeed (1234 + v * 97);
}

juce::String ChorusProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Classic", "Ensemble", "Deep", "Vibrato" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

namespace
{
    constexpr std::array<std::pair<const char*, double>, ChorusProcessor::numNotes> notes { { { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 },
                                                                                              { "1/2", 2.0 }, { "1/4 D", 1.5 }, { "1/4", 1.0 },
                                                                                              { "1/8 D", 0.75 }, { "1/8", 0.5 }, { "1/16", 0.25 } } };
}

juce::String ChorusProcessor::noteName (int which) { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].first; }
double ChorusProcessor::noteBeats (int which)      { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].second; }
double ChorusProcessor::syncedHz (int which, double bpm) { return bpm / (60.0 * noteBeats (which)); }

juce::AudioProcessorValueTreeState::ParameterLayout ChorusProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray modes, noteNames;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    for (int i = 0; i < numNotes; ++i)
        noteNames.add (noteName (i));

    const auto percentText = Attributes().withStringFromValueFunction (percent);
    const auto dbText = Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Character", modes, 0));
    layout.add (std::make_unique<Float> (ParameterID ("rate", 1), "Rate", logRange (0.02f, 10.0f), 0.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 2) + " Hz"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("sync", 1), "Sync", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("note", 1), "Rate (note)", noteNames, 2));
    layout.add (std::make_unique<Float> (ParameterID ("depth", 1), "Depth", NormalisableRange<float> (0.0f, 1.0f), 0.4f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("delay", 1), "Delay", logRange (1.0f, 30.0f), 10.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 10.0f ? 1 : 0) + " ms"; })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID ("voices", 1), "Voices", 1, maxVoices, 3));
    layout.add (std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 1.0f), 0.8f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("motion", 1), "Stereo motion", NormalisableRange<float> (0.0f, 1.0f), 0.3f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("feedback", 1), "Feedback", NormalisableRange<float> (-0.9f, 0.9f), 0.0f,
                                         Attributes().withStringFromValueFunction (signedPercent)));
    layout.add (std::make_unique<Float> (ParameterID ("tone", 1), "Tone", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto db = value * toneDb;
                                             return std::abs (db) < 0.05f ? String ("Flat") : (db > 0.0f ? "+" : "") + String (db, 1) + " dB";
                                         })));
    layout.add (std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 0.5f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dbText));
    layout.add (std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 500.0f), 100.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<Float> (ParameterID ("warmth", 1), "Warmth", NormalisableRange<float> (0.0f, 1.0f), 0.5f, percentText));
    return layout;
}

//==============================================================================

const std::vector<ChorusProcessor::StartingPoint>& ChorusProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points {
        { "Subtle thick", { { "mode", 0 }, { "sync", 0 }, { "rate", 0.4f }, { "depth", 0.25f }, { "delay", 8 }, { "voices", 3 }, { "width", 0.6f },
                            { "motion", 0.2f }, { "feedback", 0 }, { "tone", 0 }, { "mix", 0.35f }, { "lowCut", 120 }, { "warmth", 0.4f } } },
        { "Wide pad",     { { "mode", 1 }, { "sync", 0 }, { "rate", 0.6f }, { "depth", 0.35f }, { "delay", 12 }, { "voices", 6 }, { "width", 1 },
                            { "motion", 0.5f }, { "feedback", 0 }, { "tone", -0.2f }, { "mix", 0.5f }, { "lowCut", 150 }, { "warmth", 0.5f } } },
        { "Deep space",   { { "mode", 2 }, { "sync", 0 }, { "rate", 0.25f }, { "depth", 0.6f }, { "delay", 18 }, { "voices", 4 }, { "width", 1 },
                            { "motion", 0.8f }, { "feedback", 0.3f }, { "tone", -0.3f }, { "mix", 0.5f }, { "lowCut", 120 }, { "warmth", 0.6f } } },
        { "80s guitar",   { { "mode", 0 }, { "sync", 0 }, { "rate", 0.8f }, { "depth", 0.45f }, { "delay", 7 }, { "voices", 2 }, { "width", 0.9f },
                            { "motion", 0.1f }, { "feedback", 0.15f }, { "tone", 0.2f }, { "mix", 0.5f }, { "lowCut", 150 }, { "warmth", 0.5f } } },
        { "Vocal double", { { "mode", 0 }, { "sync", 0 }, { "rate", 0.3f }, { "depth", 0.15f }, { "delay", 20 }, { "voices", 2 }, { "width", 0.7f },
                            { "motion", 0.3f }, { "feedback", 0 }, { "tone", 0 }, { "mix", 0.3f }, { "lowCut", 200 }, { "warmth", 0.2f } } },
        { "Vibrato",      { { "mode", 3 }, { "sync", 0 }, { "rate", 5 }, { "depth", 0.4f }, { "delay", 3 }, { "voices", 1 }, { "width", 0 },
                            { "motion", 0 }, { "feedback", 0 }, { "tone", 0 }, { "mix", 1 }, { "lowCut", 20 }, { "warmth", 0.3f } } },
    };

    return points;
}

void ChorusProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

ChorusProcessor::VoiceView ChorusProcessor::getVoice (int voice) const
{
    const auto v = (size_t) juce::jlimit (0, maxVoices - 1, voice);
    return { viewPan[v].load(), viewDelay[v].load(), viewPresence[v].load() };
}

//==============================================================================

void ChorusProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (auto& channel : channels)
        channel.line.allocate ((int) (maxDelayMs * 0.001 * sampleRate) + 8);

    for (auto* smoothed : { &smoothDelay, &smoothDepth, &smoothWidth, &smoothMotion, &smoothFeedback, &smoothMix, &smoothOutput })
        smoothed->reset (sampleRate, 0.05);

    reset();
}

void ChorusProcessor::reset()
{
    for (auto& channel : channels)
    {
        channel.line.clear();
        channel.lowStates = {};
        channel.highStates = {};
        channel.warmState.reset();
        channel.toneState.reset();
        channel.feedback = 0.0f;
    }

    const auto count = (int) voices->load();
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& voice = voiceStates[(size_t) v];
        const auto offset = which == Mode::vibrato ? 0.0 : std::fmod (v * 0.618034, 1.0); // fasi diverse, sempre le stesse
        voice.phase = offset;
        voice.fastPhase = offset;
        voice.motionPhase = offset;
        voice.random.setSeed (1234 + v * 97);
        voice.noiseFrom = 0.0f;
        voice.noiseTo = voice.random.nextFloat() * 2.0f - 1.0f;
        voice.noisePosition = 0.0f;
        voice.delay = (float) (delay->load() * 0.001 * currentSampleRate);
        voice.pan = basePan (v, count) * width->load();
        voice.presence = v < count ? 1.0f : 0.0f;
    }

    smoothDelay.setCurrentAndTargetValue (delay->load());
    smoothDepth.setCurrentAndTargetValue (depth->load());
    smoothWidth.setCurrentAndTargetValue (width->load());
    smoothMotion.setCurrentAndTargetValue (motion->load());
    smoothFeedback.setCurrentAndTargetValue (feedback->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    meanLeftRight = meanLeft = meanRight = 0.0;
    correlation.store (1.0f);

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);
}

void ChorusProcessor::updateFilters()
{
    const auto sr = currentSampleRate;
    const auto cut = (double) lowCut->load();

    if (cut > 21.0)
    {
        lowPassCoefficients = EqFilters::lowPass (sr, cut, 0.7071);
        highPassCoefficients = EqFilters::highPass (sr, cut, 0.7071);
    }

    // Warmth: gli acuti si ammorbidiscono (da 18 kHz a circa 5 kHz), come i vecchi chorus a "secchielli"
    const auto warm = (double) warmth->load();
    warmCoefficients = warm > 0.01 ? EqFilters::lowPass (sr, std::min (0.45 * sr, 18000.0 * std::pow (0.3, warm)), 0.6) : EqFilters::Coefficients {};
    const auto toneAmount = tone->load() * toneDb;
    toneCoefficients = std::abs (toneAmount) > 0.05f ? EqFilters::highShelf (sr, 2500.0, toneAmount, 0.6) : EqFilters::Coefficients {};
}

void ChorusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    const auto sr = currentSampleRate;
    auto bpm = 120.0;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto songBpm = position->getBpm())
                bpm = juce::jlimit (20.0, 999.0, *songBpm);

    updateFilters();
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    const auto& character = characters[(size_t) which];
    const auto vibrato = which == Mode::vibrato;
    const auto hz = sync->load() > 0.5f ? syncedHz ((int) note->load(), bpm) : (double) rate->load();
    rateNow.store (hz);
    const auto count = juce::jlimit (1, maxVoices, (int) voices->load());
    const auto splitting = lowCut->load() > 21.0f;
    const auto warmAmount = warmth->load();
    const auto saturation = 1.0f + 3.0f * warmAmount;
    const auto follow = 1.0f - std::exp (-1.0f / (0.005f * (float) sr)); // il ritardo segue in 5 ms (niente scatti)
    const auto glide = 1.0f - std::exp (-1.0f / (0.03f * (float) sr));   // pan e voci che si accendono: 30 ms
    const auto averaging = 1.0f - std::exp (-1.0f / (0.3f * (float) sr));

    smoothDelay.setTargetValue (delay->load());
    smoothDepth.setTargetValue (depth->load());
    smoothWidth.setTargetValue (width->load());
    smoothMotion.setTargetValue (motion->load());
    smoothFeedback.setTargetValue (feedback->load());
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    std::array<double, maxVoices> rateOf {}, motionRateOf {};
    std::array<float, maxVoices> delayOf {}, panOf {};

    for (int v = 0; v < maxVoices; ++v)
    {
        const auto pattern = std::sin ((float) v * 2.4f);
        rateOf[(size_t) v] = hz * (1.0 + character.rateSpread * pattern) / sr;
        motionRateOf[(size_t) v] = hz * character.motionSpeed * (1.0 + 0.17 * v) / sr;
        delayOf[(size_t) v] = 1.0f + character.delaySpread * std::cos ((float) v * 2.4f + 0.5f);
        panOf[(size_t) v] = basePan (v, count);
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    std::array<float, 2> peakIn {}, peakOut {};

    for (int i = 0; i < numSamples; ++i)
    {
        const auto baseMs = smoothDelay.getNextValue();
        const auto depthMs = smoothDepth.getNextValue() * character.depthMs;
        const auto spread = vibrato ? 0.0f : smoothWidth.getNextValue();
        const auto moving = vibrato ? 0.0f : smoothMotion.getNextValue();
        const auto back = smoothFeedback.getNextValue();
        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();

        // Le voci: dove sono adesso (ritardo e pan)
        auto active = 0.0f;

        for (int v = 0; v < maxVoices; ++v)
        {
            auto& voice = voiceStates[(size_t) v];
            voice.phase += rateOf[(size_t) v];
            voice.motionPhase += motionRateOf[(size_t) v];
            // Vibrato: tutte le voci insieme, con il tempo della prima
            const auto clock = vibrato ? voiceStates[0].phase : voice.phase;
            auto lfo = std::sin (juce::MathConstants<float>::twoPi * (float) (clock - std::floor (clock)));

            if (which == Mode::ensemble)
            {
                // Più un movimento veloce e leggero: il luccichio
                voice.fastPhase += rateOf[(size_t) v] * 6.3;
                lfo = 0.75f * lfo + 0.25f * std::sin (juce::MathConstants<float>::twoPi * (float) (voice.fastPhase - std::floor (voice.fastPhase)));
            }
            else if (which == Mode::deep)
            {
                // Più un movimento irregolare, che scivola da un punto a caso al successivo
                voice.noisePosition += (float) rateOf[(size_t) v] * 0.7f;

                if (voice.noisePosition >= 1.0f)
                {
                    voice.noisePosition -= 1.0f;
                    voice.noiseFrom = voice.noiseTo;
                    voice.noiseTo = voice.random.nextFloat() * 2.0f - 1.0f;
                }

                const auto blend = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * voice.noisePosition);
                lfo = 0.6f * lfo + 0.4f * (voice.noiseFrom + (voice.noiseTo - voice.noiseFrom) * blend);
            }

            const auto targetMs = std::max (0.3f, baseMs * delayOf[(size_t) v] + depthMs * 0.5f * (1.0f + lfo));
            voice.delay += follow * (targetMs * 0.001f * (float) sr - voice.delay);

            const auto wander = moving * 0.6f * std::sin (juce::MathConstants<float>::twoPi * (float) (voice.motionPhase - std::floor (voice.motionPhase)));
            const auto targetPan = juce::jlimit (-1.0f, 1.0f, (panOf[(size_t) v] + wander) * spread);
            voice.pan += glide * (targetPan - voice.pan);
            voice.presence += glide * ((v < count ? 1.0f : 0.0f) - voice.presence);
            active += voice.presence;
        }

        // Tante voci insieme suonano più forte: si riportano al volume di una
        const auto norm = vibrato ? 2.0f / std::max (1.0f, active) : 2.0f / std::sqrt (std::max (1.0f, active));
        const auto dryGain = std::min (1.0f, 2.0f * (1.0f - mixAmount));
        const auto wetGain = std::min (1.0f, 2.0f * mixAmount) * (vibrato ? 1.0f : 0.7f);
        std::array<float, 2> out {};

        for (size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];
            const auto x = c == 0 ? left[i] : right[i];
            peakIn[c] = std::max (peakIn[c], std::abs (x));

            // Low cut: sotto la frequenza il suono non entra nel coro (resta asciutto)
            auto high = x, low = 0.0f;

            if (splitting)
            {
                low = channel.lowStates[1].process (lowPassCoefficients, channel.lowStates[0].process (lowPassCoefficients, x));
                high = channel.highStates[1].process (highPassCoefficients, channel.highStates[0].process (highPassCoefficients, x));
            }

            // Nella linea: il suono, il feedback (da una voce sola: sempre stabile) e il colore analogico
            auto write = high + back * std::tanh (channel.feedback);
            write = channel.warmState.process (warmCoefficients, write);

            if (warmAmount > 0.01f)
                write = std::tanh (saturation * write) / saturation;

            channel.line.push (write);

            // Le voci, ognuna nel suo punto: sinistra (1 - pan) / 2, destra (1 + pan) / 2. La somma dei due lati
            // non cambia mai: in mono il coro resta uguale qualunque siano Width e Motion
            auto wet = 0.0f;

            for (int v = 0; v < maxVoices; ++v)
            {
                const auto& voice = voiceStates[(size_t) v];

                if (voice.presence < 1.0e-4f)
                    continue;

                const auto side = c == 0 ? 0.5f * (1.0f - voice.pan) : 0.5f * (1.0f + voice.pan);
                wet += voice.presence * side * channel.line.cubic (voice.delay);
            }

            channel.feedback = channel.line.cubic (voiceStates[0].delay);
            wet = channel.toneState.process (toneCoefficients, wet * norm);
            out[c] = (x * dryGain + low * (1.0f - dryGain) + wet * wetGain) * gainOut;
        }

        meanLeftRight += averaging * ((double) out[0] * out[1] - meanLeftRight);
        meanLeft += averaging * ((double) out[0] * out[0] - meanLeft);
        meanRight += averaging * ((double) out[1] * out[1] - meanRight);

        if (monoCheck.load (std::memory_order_relaxed))
            out[0] = out[1] = 0.5f * (out[0] + out[1]);

        for (size_t c = 0; c < 2; ++c)
        {
            (c == 0 ? left : right)[i] = out[c];
            peakOut[c] = std::max (peakOut[c], std::abs (out[c]));
        }
    }

    // Le fasi restano piccole (niente perdita di precisione dopo ore)
    for (auto& voice : voiceStates)
    {
        voice.phase -= std::floor (voice.phase);
        voice.fastPhase -= std::floor (voice.fastPhase);
        voice.motionPhase -= std::floor (voice.motionPhase);
    }

    const auto energy = meanLeft * meanRight;
    correlation.store (energy > 1.0e-12 ? (float) juce::jlimit (-1.0, 1.0, meanLeftRight / std::sqrt (energy)) : 1.0f);
    const auto fall = (float) std::exp (-numSamples / (0.3 * sr));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }

    for (size_t v = 0; v < (size_t) maxVoices; ++v)
    {
        viewPan[v].store (voiceStates[v].pan);
        viewDelay[v].store (voiceStates[v].delay * 1000.0f / (float) sr);
        viewPresence[v].store (voiceStates[v].presence);
    }
}

juce::AudioProcessorEditor* ChorusProcessor::createEditor()
{
    return new ChorusEditor (*this);
}
