#include "DelayProcessor.h"
#include "DelayEditor.h"

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    constexpr double maxSeconds = 4.0; // il ritardo più lungo (una minima puntata a 45 BPM)

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }
    juce::String hertz (float value, int) { return EqFilters::hzText (value); }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    juce::String milliseconds (float value, int)
    {
        return value >= 1000.0f ? juce::String (value / 1000.0f, 2) + " s" : juce::String (juce::roundToInt (value)) + " ms";
    }

    // Quanto ondeggia ogni carattere (Wow al 100 %), quanto in fretta scivolano le testine cambiando tempo
    float wowScale (DelayProcessor::Mode mode)
    {
        switch (mode)
        {
            case DelayProcessor::Mode::clean:  return 0.3f;
            case DelayProcessor::Mode::tape:   return 1.0f;
            case DelayProcessor::Mode::analog: return 0.5f;
            case DelayProcessor::Mode::cloud:  return 0.8f;
        }

        return 1.0f;
    }

    // Il giro: un suono piccolo resta uguale (così il Feedback è quello che dice), le punte si arrotondano. Anche oltre
    // il 100 % le ripetizioni crescono ma non esplodono
    float roundOff (float sample, float push)
    {
        return std::tanh (push * sample) / push;
    }
}

DelayProcessor::DelayProcessor()
    : SolEffect ("Delay", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    mode = get ("mode");
    sync = get ("sync");
    noteLeft = get ("noteLeft");
    noteRight = get ("noteRight");
    timeLeft = get ("timeLeft");
    timeRight = get ("timeRight");
    link = get ("link");
    feedback = get ("feedback");
    lowCut = get ("lowCut");
    highCut = get ("highCut");
    wow = get ("wow");
    wear = get ("wear");
    drive = get ("drive");
    mix = get ("mix");
    width = get ("width");
    stereo = get ("stereo");
    duckOn = get ("duckOn");
    duckAmount = get ("duckAmount");
    freeze = get ("freeze");
    output = get ("output");
}

juce::String DelayProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Clean", "Tape", "Analog", "Cloud" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::String DelayProcessor::noteName (int note)
{
    static const std::array<const char*, 4> lengths { "1/16", "1/8", "1/4", "1/2" };
    static const std::array<const char*, 3> kinds { "", " D", " T" };
    note = juce::jlimit (0, numNotes - 1, note);
    return juce::String (lengths[(size_t) (note / 3)]) + kinds[(size_t) (note % 3)];
}

double DelayProcessor::noteBeats (int note)
{
    note = juce::jlimit (0, numNotes - 1, note);
    static constexpr std::array<double, 4> lengths { 0.25, 0.5, 1.0, 2.0 };
    static constexpr std::array<double, 3> kinds { 1.0, 1.5, 2.0 / 3.0 };
    return lengths[(size_t) (note / 3)] * kinds[(size_t) (note % 3)];
}

juce::AudioProcessorValueTreeState::ParameterLayout DelayProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray modes, notes;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    for (int i = 0; i < numNotes; ++i)
        notes.add (noteName (i));

    NormalisableRange<float> timeRange (1.0f, 2000.0f, 0.1f);
    timeRange.setSkewForCentre (300.0f);
    const auto ms = Attributes().withStringFromValueFunction (milliseconds);
    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto hz = Attributes().withStringFromValueFunction (hertz);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Mode", modes, (int) Mode::tape),
                std::make_unique<AudioParameterBool> (ParameterID ("sync", 1), "Sync", true, AudioParameterBoolAttributes().withAutomatable (false)),
                std::make_unique<AudioParameterChoice> (ParameterID ("noteLeft", 1), "Time", notes, 4),
                std::make_unique<AudioParameterChoice> (ParameterID ("noteRight", 1), "Time R", notes, 4),
                std::make_unique<Float> (ParameterID ("timeLeft", 1), "Time ms", timeRange, 375.0f, ms),
                std::make_unique<Float> (ParameterID ("timeRight", 1), "Time R ms", timeRange, 375.0f, ms),
                std::make_unique<AudioParameterBool> (ParameterID ("link", 1), "Link", true, AudioParameterBoolAttributes().withAutomatable (false)),
                std::make_unique<Float> (ParameterID ("feedback", 1), "Feedback", NormalisableRange<float> (0.0f, 1.1f, 0.005f), 0.45f, pc),
                std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 2000.0f), 150.0f, hz),
                std::make_unique<Float> (ParameterID ("highCut", 1), "High cut", logRange (1000.0f, 20000.0f), 6000.0f, hz),
                std::make_unique<Float> (ParameterID ("wow", 1), "Wow", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pc),
                std::make_unique<Float> (ParameterID ("wear", 1), "Wear", NormalisableRange<float> (0.0f, 1.0f), 0.4f, pc),
                std::make_unique<Float> (ParameterID ("drive", 1), "Drive", NormalisableRange<float> (0.0f, 1.0f), 0.2f, pc),
                std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 0.25f, pc),
                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 1.5f), 1.0f, pc),
                std::make_unique<AudioParameterChoice> (ParameterID ("stereo", 1), "Stereo", StringArray { "Mono", "Stereo", "Ping-pong" }, 1),
                std::make_unique<AudioParameterBool> (ParameterID ("duckOn", 1), "Duck", false),
                std::make_unique<Float> (ParameterID ("duckAmount", 1), "Duck amount", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 8.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1) + " dB"; })),
                std::make_unique<AudioParameterBool> (ParameterID ("freeze", 1), "Freeze", false),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return (value > 0.05f ? "+" : "") + String (value, 1) + " dB";
                                         })));
    return layout;
}

//==============================================================================

const std::vector<DelayProcessor::StartingPoint>& DelayProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points {
        { "Slapback",         { { "mode", 1 }, { "sync", 0 }, { "timeLeft", 110 }, { "link", 1 }, { "feedback", 0.08f }, { "lowCut", 120 }, { "highCut", 5000 },
                                { "wow", 0.25f }, { "wear", 0.3f }, { "drive", 0.25f }, { "mix", 0.3f }, { "stereo", 0 }, { "duckOn", 0 } } },
        { "Vocal 1/8 dotted", { { "mode", 1 }, { "sync", 1 }, { "noteLeft", 4 }, { "link", 1 }, { "feedback", 0.35f }, { "lowCut", 250 }, { "highCut", 5000 },
                                { "wow", 0.2f }, { "wear", 0.4f }, { "drive", 0.1f }, { "mix", 0.2f }, { "stereo", 1 }, { "duckOn", 1 }, { "duckAmount", 8 } } },
        { "Ping-pong 1/8",    { { "mode", 0 }, { "sync", 1 }, { "noteLeft", 3 }, { "link", 1 }, { "feedback", 0.45f }, { "lowCut", 200 }, { "highCut", 8000 },
                                { "wow", 0.1f }, { "wear", 0.2f }, { "drive", 0.0f }, { "mix", 0.25f }, { "stereo", 2 }, { "duckOn", 0 } } },
        { "Dub",              { { "mode", 1 }, { "sync", 1 }, { "noteLeft", 6 }, { "link", 1 }, { "feedback", 0.85f }, { "lowCut", 350 }, { "highCut", 3000 },
                                { "wow", 0.45f }, { "wear", 0.6f }, { "drive", 0.5f }, { "mix", 0.35f }, { "stereo", 1 }, { "duckOn", 0 } } },
        { "Tape echo",        { { "mode", 1 }, { "sync", 1 }, { "noteLeft", 6 }, { "link", 1 }, { "feedback", 0.5f }, { "lowCut", 150 }, { "highCut", 4500 },
                                { "wow", 0.5f }, { "wear", 0.55f }, { "drive", 0.3f }, { "mix", 0.3f }, { "stereo", 1 }, { "duckOn", 0 } } },
        { "Analog 1/4",       { { "mode", 2 }, { "sync", 1 }, { "noteLeft", 6 }, { "link", 1 }, { "feedback", 0.45f }, { "lowCut", 100 }, { "highCut", 3500 },
                                { "wow", 0.3f }, { "wear", 0.4f }, { "drive", 0.25f }, { "mix", 0.3f }, { "stereo", 1 }, { "duckOn", 0 } } },
        { "Cloud pad",        { { "mode", 3 }, { "sync", 1 }, { "noteLeft", 7 }, { "link", 1 }, { "feedback", 0.65f }, { "lowCut", 200 }, { "highCut", 7000 },
                                { "wow", 0.35f }, { "wear", 0.3f }, { "drive", 0.0f }, { "mix", 0.4f }, { "width", 1.3f }, { "stereo", 2 }, { "duckOn", 0 } } },
    };

    return points;
}

void DelayProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
    {
        // Su un ritorno il Mix resta quello che è (di solito 100 %)
        if (id == "mix" && mix->load() > 0.99f)
            continue;

        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
    }

    if (auto* parameter = parameters.getParameter ("freeze"))
        parameter->setValueNotifyingHost (0.0f);
}

float DelayProcessor::timeMs (bool right) const
{
    const auto useRight = right && link->load() < 0.5f;

    if (sync->load() > 0.5f)
    {
        const auto note = (int) (useRight ? noteRight : noteLeft)->load();
        return (float) std::min (maxSeconds * 1000.0 - 10.0, noteBeats (note) * 60000.0 / std::max (20.0, songBpm.load()));
    }

    return (useRight ? timeRight : timeLeft)->load();
}

//==============================================================================

void DelayProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (auto& line : lines)
        line.allocate ((int) std::ceil ((maxSeconds + 0.1) * sampleRate));

    for (int side = 0; side < 2; ++side)
    {
        static constexpr std::array<float, 4> cloudMs { 7.1f, 11.3f, 17.9f, 23.3f };
        auto& chain = clouds[(size_t) side];

        for (size_t i = 0; i < chain.size(); ++i)
        {
            chain[i].delay.allocate ((int) std::ceil (0.03 * sampleRate));
            chain[i].length = std::max (2, (int) std::round (cloudMs[i] * (side == 0 ? 1.0f : 1.09f) * 0.001f * (float) sampleRate));
            chain[i].gain = 0.62f;
        }
    }

    for (auto* smoothed : { &smoothFeedback, &smoothMix, &smoothWidth, &smoothOutput })
        smoothed->reset (sampleRate, 0.05);

    smoothFreeze.reset (sampleRate, 0.05);
    currentMode = -1;
    reset();
}

void DelayProcessor::reset()
{
    for (auto& line : lines)
        line.clear();

    for (auto& chain : clouds)
        for (auto& allpass : chain)
            allpass.delay.clear();

    for (auto& states : loopStates)
        for (auto& state : states)
            state.reset();

    const auto rate = (float) currentSampleRate;
    smoothTimeLeft.reset (currentSampleRate, 0.35);
    smoothTimeRight.reset (currentSampleRate, 0.35);
    smoothTimeLeft.setCurrentAndTargetValue (timeMs (false) * 0.001f * rate);
    smoothTimeRight.setCurrentAndTargetValue (timeMs (true) * 0.001f * rate);
    smoothFeedback.setCurrentAndTargetValue (feedback->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothWidth.setCurrentAndTargetValue (width->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothFreeze.setCurrentAndTargetValue (freeze->load() > 0.5f ? 1.0f : 0.0f);

    wearState = {};
    currentLowCut = currentHighCut = currentWear = -1.0f;
    currentMode = -1;
    wowPhase = flutterPhase = chorusPhase = drift = driftTarget = 0.0f;
    duckEnvelope = 0.0f;
    duckGain = 1.0f;

    for (auto& level : levels)
        level.store (0.0f);

    echoLevel.store (0.0f);
}

void DelayProcessor::updateFilters()
{
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    auto high = highCut->load();

    // Analog: scuro già di suo
    if (which == Mode::analog)
        high = std::min (high, 3500.0f);

    if (std::abs (lowCut->load() - currentLowCut) > 0.01f || std::abs (high - currentHighCut) > 0.01f)
    {
        loopFilters[0] = EqFilters::highPass (currentSampleRate, lowCut->load(), 0.6);
        loopFilters[1] = EqFilters::lowPass (currentSampleRate, high, 0.6);
        currentLowCut = lowCut->load();
        currentHighCut = high;
    }

    // Il consumo: a ogni giro un po' meno acuti (da 18 kHz a circa 2 kHz)
    if (std::abs (wear->load() - currentWear) > 0.001f)
    {
        currentWear = wear->load();
        const auto cutoff = 18000.0f * std::pow (0.12f, currentWear);
        wearCoefficient = 1.0f - std::exp (-2.0f * pi * std::min (cutoff, (float) currentSampleRate * 0.45f) / (float) currentSampleRate);
    }

    // Cambiando carattere cambia la velocità con cui scivolano le testine
    if ((int) which != currentMode)
    {
        const auto glide = which == Mode::clean ? 0.05 : 0.35;
        const auto left = smoothTimeLeft.getCurrentValue(), right = smoothTimeRight.getCurrentValue();
        smoothTimeLeft.reset (currentSampleRate, glide);
        smoothTimeRight.reset (currentSampleRate, glide);
        smoothTimeLeft.setCurrentAndTargetValue (left);
        smoothTimeRight.setCurrentAndTargetValue (right);
        currentMode = (int) which;
    }
}

void DelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm())
                songBpm.store (*bpm);

    updateFilters();
    const auto rate = (float) currentSampleRate;
    const auto which = (Mode) currentMode;
    const auto layout = (Stereo) juce::jlimit (0, 2, (int) stereo->load());

    smoothTimeLeft.setTargetValue (timeMs (false) * 0.001f * rate);
    smoothTimeRight.setTargetValue (timeMs (layout == Stereo::mono ? false : true) * 0.001f * rate);
    smoothFeedback.setTargetValue (feedback->load());
    smoothMix.setTargetValue (mix->load());
    smoothWidth.setTargetValue (width->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothFreeze.setTargetValue (freeze->load() > 0.5f ? 1.0f : 0.0f);

    // Il nastro: un'onda lenta (Wow), in Tape un tremolio veloce, in Analog un chorus; più una deriva a caso
    const auto wowAmount = wow->load() * wowScale (which);
    const auto wowDepth = wowAmount * 0.0035f * rate;
    const auto flutterDepth = which == Mode::tape ? wow->load() * 0.00025f * rate : 0.0f;
    const auto chorusDepth = which == Mode::analog ? 0.0006f * rate : 0.0f;
    const auto wowStep = 0.55f / rate, flutterStep = 6.5f / rate, chorusStep = 0.7f / rate;
    const auto push = 1.0f + drive->load() * 6.0f + wear->load() * 1.5f;
    const auto cloudy = which == Mode::cloud;

    const auto ducking = duckOn->load() > 0.5f;
    const auto duckDb = duckAmount->load();
    const auto duckAttack = 1.0f - std::exp (-1.0f / (0.005f * rate));
    const auto duckLetGo = std::exp (-1.0f / (0.25f * rate));
    const auto duckSmoothing = 1.0f - std::exp (-1.0f / (0.01f * rate));

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    auto peakLeft = 0.0f, peakRight = 0.0f, wetPower = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        // Ogni tanto la deriva sceglie un'altra direzione
        if ((i & 255) == 0)
            driftTarget = (random.nextFloat() * 2.0f - 1.0f) * wowAmount * 0.0008f * rate;

        drift += 0.0005f * (driftTarget - drift);
        wowPhase += wowStep;
        flutterPhase += flutterStep;
        chorusPhase += chorusStep;
        wowPhase -= std::floor (wowPhase);
        flutterPhase -= std::floor (flutterPhase);
        chorusPhase -= std::floor (chorusPhase);

        const auto wobble = wowDepth * (1.0f + std::sin (2.0f * pi * wowPhase)) + flutterDepth * (1.0f + std::sin (2.0f * pi * flutterPhase)) + drift;
        const auto chorus = chorusDepth * std::sin (2.0f * pi * chorusPhase);
        const auto delayLeft = std::max (3.0f, smoothTimeLeft.getNextValue() + wobble + chorus + 2.0f);
        const auto delayRight = std::max (3.0f, smoothTimeRight.getNextValue() + wobble - chorus + 2.0f);

        const auto dryLeft = left[i], dryRight = right[i];
        const auto frozen = smoothFreeze.getNextValue();
        const auto feed = 1.0f - frozen;
        const auto amount = smoothFeedback.getNextValue();
        const auto loopGain = amount + frozen * (1.0f - amount);

        std::array<float, 2> read { lines[0].cubic (delayLeft), lines[1].cubic (delayRight) };

        // Il giro: Low cut, High cut, il consumo, (Cloud) la nuvola, il Drive. Con il Freeze niente perdite
        std::array<float, 2> back {};

        for (size_t side = 0; side < 2; ++side)
        {
            auto value = loopStates[0][side].process (loopFilters[0], read[side]);
            value = loopStates[1][side].process (loopFilters[1], value);
            wearState[side] += wearCoefficient * (value - wearState[side]);
            value = wearState[side];

            if (cloudy)
                for (auto& allpass : clouds[side])
                    value = allpass.process (value);

            value = roundOff (value, push);
            back[side] = (value + frozen * (read[side] - value)) * loopGain;
        }

        const auto mono = 0.5f * (dryLeft + dryRight) * feed;

        switch (layout)
        {
            case Stereo::mono:
                lines[0].push (mono + back[0]);
                lines[1].push (0.0f);
                read[1] = read[0];
                break;

            case Stereo::stereo:
                lines[0].push (dryLeft * feed + back[0]);
                lines[1].push (dryRight * feed + back[1]);
                break;

            case Stereo::pingPong:
                // La sinistra riceve il suono e quello che torna da destra; la destra quello che esce da sinistra
                lines[0].push (mono + back[1]);
                lines[1].push (back[0]);
                break;
        }

        // Width, Duck
        const auto mid = 0.5f * (read[0] + read[1]);
        const auto side = 0.5f * (read[0] - read[1]) * smoothWidth.getNextValue();
        const auto heard = std::max (std::abs (dryLeft), std::abs (dryRight));
        duckEnvelope = heard > duckEnvelope ? duckEnvelope + duckAttack * (heard - duckEnvelope) : duckEnvelope * duckLetGo;
        const auto pressure = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (duckEnvelope, -100.0f) + 45.0f) / 30.0f);
        duckGain += duckSmoothing * ((ducking ? juce::Decibels::decibelsToGain (-duckDb * pressure) : 1.0f) - duckGain);
        const auto wetLeft = (mid + side) * duckGain, wetRight = (mid - side) * duckGain;
        wetPower += wetLeft * wetLeft + wetRight * wetRight;

        // Mix: fino a metà il suono originale resta pieno
        const auto blend = smoothMix.getNextValue();
        const auto dryGain = std::min (1.0f, 2.0f * (1.0f - blend)), wetGain = std::min (1.0f, 2.0f * blend);
        const auto gain = smoothOutput.getNextValue();
        left[i] = (dryLeft * dryGain + wetLeft * wetGain) * gain;
        right[i] = (dryRight * dryGain + wetRight * wetGain) * gain;
        peakLeft = std::max (peakLeft, std::abs (left[i]));
        peakRight = std::max (peakRight, std::abs (right[i]));
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));
    echoLevel.store (std::max (std::sqrt (wetPower / (2.0f * (float) numSamples)) * 4.0f, echoLevel.load() * fall));
}

juce::AudioProcessorEditor* DelayProcessor::createEditor()
{
    return new DelayEditor (*this);
}
