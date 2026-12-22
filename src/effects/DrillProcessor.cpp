#include "DrillProcessor.h"
#include "DrillEditor.h"

namespace
{
    using Action = DrillProcessor::Action;

    constexpr double historySeconds = 16.0; // basta per due battute anche a 40 BPM
    constexpr double sliceFadeSeconds = 0.002, edgeFadeSeconds = 0.003;

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::uint64 mixBits (juce::uint64 x) noexcept // il rimescolamento di splitmix64
    {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }

    // Un numero da 0 a 1 che dipende solo da seed, battuta, passo e salt: lo stesso schema nel suono e nel disegno
    float hashUnit (juce::uint32 seed, juce::int64 bar, int step, int salt) noexcept
    {
        auto x = mixBits (seed);
        x = mixBits (x ^ (juce::uint64) bar);
        x = mixBits (x ^ (juce::uint64) step);
        x = mixBits (x ^ (juce::uint64) salt);
        return (float) (x >> 40) / 16777216.0f;
    }
}

DrillProcessor::DrillProcessor()
    : SolEffect ("Drill", createLayout())
{
    chance = parameters.getRawParameterValue ("chance");
    grid = parameters.getRawParameterValue ("grid");
    length = parameters.getRawParameterValue ("length");
    variety = parameters.getRawParameterValue ("variety");
    mix = parameters.getRawParameterValue ("mix");
    repeat = parameters.getRawParameterValue ("repeat");
    ramp = parameters.getRawParameterValue ("ramp");
    pitch = parameters.getRawParameterValue ("pitch");
    decay = parameters.getRawParameterValue ("decay");
    reverse = parameters.getRawParameterValue ("reverse");
    tape = parameters.getRawParameterValue ("tape");
    scatter = parameters.getRawParameterValue ("scatter");
    evolve = parameters.getRawParameterValue ("evolve");
    seed = parameters.getRawParameterValue ("seed");
    drillNow = parameters.getRawParameterValue ("drillNow");
}

//==============================================================================
// I nomi e le misure

juce::String DrillProcessor::actionName (Action action)
{
    switch (action)
    {
        case Action::repeat:  return "Repeat";
        case Action::reverse: return "Reverse";
        case Action::tape:    return "Tape stop";
        case Action::scatter: return "Scatter";
    }

    return {};
}

juce::String DrillProcessor::gridName (int which)     { return juce::StringArray { "1/4", "1/8", "1/16", "1/32" }[juce::jlimit (0, numGrids - 1, which)]; }
juce::String DrillProcessor::lengthName (int which)   { return juce::StringArray { "1/16", "1/8", "1/4", "1/2", "1 bar" }[juce::jlimit (0, numLengths - 1, which)]; }
juce::String DrillProcessor::repeatName (int which)   { return juce::StringArray { "1/8", "1/16", "1/32", "1/64", "1/128" }[juce::jlimit (0, numRepeats - 1, which)]; }
double DrillProcessor::gridBeats (int which)          { return 1.0 / (double) (1 << juce::jlimit (0, numGrids - 1, which)); }
double DrillProcessor::repeatBeats (int which)        { return 0.5 / (double) (1 << juce::jlimit (0, numRepeats - 1, which)); }

double DrillProcessor::lengthBeats (int which)
{
    const std::array<double, numLengths> beats { 0.25, 0.5, 1.0, 2.0, 4.0 };
    return beats[(size_t) juce::jlimit (0, numLengths - 1, which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout DrillProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray grids, lengths, repeats;

    for (int i = 0; i < numGrids; ++i)
        grids.add (gridName (i));

    for (int i = 0; i < numLengths; ++i)
        lengths.add (lengthName (i));

    for (int i = 0; i < numRepeats; ++i)
        repeats.add (repeatName (i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };

    layout.add (unit ("chance", "Chance", 0.35f),
                std::make_unique<AudioParameterChoice> (ParameterID ("grid", 1), "Grid", grids, 2),
                std::make_unique<AudioParameterChoice> (ParameterID ("length", 1), "Length", lengths, 2),
                unit ("variety", "Variety", 0.5f),
                unit ("mix", "Mix", 1.0f),
                std::make_unique<AudioParameterChoice> (ParameterID ("repeat", 1), "Repeat", repeats, 2),
                std::make_unique<Float> (ParameterID ("ramp", 1), "Ramp", NormalisableRange<float> (-1.0f, 1.0f), 0.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             if (std::abs (value) < 0.05f)
                                                 return String ("steady");

                                             return String (value > 0.0f ? "faster " : "slower ") + String (roundToInt (std::abs (value) * 100.0f)) + " %";
                                         })),
                std::make_unique<Float> (ParameterID ("pitch", 1), "Pitch", NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return (value > 0.5f ? "+" : "") + String (roundToInt (value)) + " st";
                                         })),
                unit ("decay", "Decay", 0.2f),
                unit ("reverse", "Reverse", 0.15f),
                unit ("tape", "Tape stop", 0.1f),
                unit ("scatter", "Scatter", 0.15f),
                std::make_unique<AudioParameterBool> (ParameterID ("evolve", 1), "Evolves", false),
                std::make_unique<Float> (ParameterID ("seed", 1), "Pattern", NormalisableRange<float> (1.0f, 9999.0f, 1.0f), 1.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return "#" + String (roundToInt (value)); })),
                std::make_unique<AudioParameterBool> (ParameterID ("drillNow", 1), "Drill now", false));
    return layout;
}

//==============================================================================
// Lo schema

DrillProcessor::Settings DrillProcessor::currentSettings (double barBeats) const
{
    Settings settings;
    settings.chance = chance->load();
    settings.variety = variety->load();
    settings.ramp = ramp->load();
    settings.pitch = pitch->load();
    settings.reverse = reverse->load();
    settings.tape = tape->load();
    settings.scatter = scatter->load();
    settings.grid = juce::roundToInt (grid->load());
    settings.length = juce::roundToInt (length->load());
    settings.repeat = juce::roundToInt (repeat->load());
    settings.evolve = evolve->load() >= 0.5f;
    settings.drillNow = drillNow->load() >= 0.5f;
    settings.seed = (juce::uint32) juce::roundToInt (seed->load());
    settings.barBeats = barBeats;
    return settings;
}

DrillProcessor::Plan DrillProcessor::plan (const Settings& settings, juce::int64 bar)
{
    Plan result;
    result.stepBeats = gridBeats (settings.grid);
    result.steps = juce::jlimit (1, maxSteps, juce::roundToInt (settings.barBeats / result.stepBeats));

    const auto key = settings.evolve ? bar : (juce::int64) 0;
    const auto random = [&settings, key] (int step, int salt) { return hashUnit (settings.seed, key, step, salt); };
    const auto baseSteps = std::max (1, juce::roundToInt (lengthBeats (settings.length) / result.stepBeats));
    const auto tricks = settings.reverse + settings.tape + settings.scatter;
    const auto scale = tricks > 1.0f ? 1.0f / tricks : 1.0f;

    // Chance è la parte della battuta trapanata: con trapani lunghi si decide più di rado
    const auto c = juce::jlimit (0.0f, 1.0f, settings.chance);
    const auto perStep = c / ((float) baseSteps - (float) (baseSteps - 1) * c);

    for (int step = 0; step < result.steps && result.numEvents < maxSteps;)
    {
        if (! settings.drillNow && random (step, 0) >= perStep)
        {
            ++step;
            continue;
        }

        Event event;
        event.startStep = step;
        auto steps = baseSteps;

        if (random (step, 1) < settings.variety * 0.6f)
            steps = random (step, 2) < 0.5f ? std::max (1, steps / 2) : steps * 2;

        event.steps = std::min (steps, result.steps - step);

        const auto pick = random (step, 3);

        if (pick < settings.reverse * scale)
            event.action = Action::reverse;
        else if (pick < (settings.reverse + settings.tape) * scale)
            event.action = Action::tape;
        else if (pick < tricks * scale)
            event.action = Action::scatter;
        else
            event.action = Action::repeat;

        event.repeat = settings.repeat;

        if (random (step, 4) < settings.variety * 0.5f)
            event.repeat = juce::jlimit (0, numRepeats - 1, event.repeat + (random (step, 5) < 0.5f ? -1 : 1));

        event.ramp = juce::jlimit (-1.0f, 1.0f, settings.ramp + settings.variety * 0.5f * (2.0f * random (step, 6) - 1.0f));
        event.pitch = (float) juce::roundToInt (settings.pitch * (1.0f + settings.variety * 0.5f * (2.0f * random (step, 7) - 1.0f)));
        event.salt = (juce::uint32) (random (step, 8) * 1.0e6f);

        result.events[(size_t) result.numEvents++] = event;
        step += event.steps;
    }

    return result;
}

double DrillProcessor::nextSliceBeats (double sliceBeats, double eventBeats, double elapsedBeats, float rampAmount)
{
    const auto progress = eventBeats > 0.0 ? juce::jlimit (0.0, 1.0, elapsedBeats / eventBeats) : 0.0;
    return std::max (1.0 / 256.0, sliceBeats * std::pow (2.0, -2.0 * (double) rampAmount * progress));
}

//==============================================================================
// I punti di partenza

const std::vector<DrillProcessor::StartingPoint>& DrillProcessor::startingPoints()
{
    // Ogni punto parte dai valori iniziali, poi cambia quello che serve
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "chance", 0.35f }, { "grid", 2.0f }, { "length", 2.0f }, { "variety", 0.5f }, { "mix", 1.0f },
            { "repeat", 2.0f }, { "ramp", 0.5f }, { "pitch", 0.0f }, { "decay", 0.2f },
            { "reverse", 0.15f }, { "tape", 0.1f }, { "scatter", 0.15f }, { "evolve", 0.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Drill'n'bass roll", { { "ramp", 0.75f }, { "pitch", 2.0f }, { "variety", 0.6f }, { "reverse", 0.05f }, { "tape", 0.05f },
                                      { "scatter", 0.05f } }),
        point ("Gentle stutter", { { "chance", 0.15f }, { "grid", 1.0f }, { "length", 1.0f }, { "repeat", 1.0f }, { "ramp", 0.0f },
                                   { "decay", 0.3f }, { "reverse", 0.0f }, { "tape", 0.0f }, { "scatter", 0.0f }, { "variety", 0.2f } }),
        point ("Tape brake", { { "chance", 0.2f }, { "grid", 0.0f }, { "length", 3.0f }, { "reverse", 0.0f }, { "tape", 0.9f },
                               { "scatter", 0.0f }, { "variety", 0.3f } }),
        point ("Glitch shuffle", { { "chance", 0.5f }, { "length", 1.0f }, { "reverse", 0.2f }, { "tape", 0.0f }, { "scatter", 0.7f },
                                   { "variety", 0.7f } }),
        point ("Pitch ladder", { { "chance", 0.3f }, { "repeat", 1.0f }, { "ramp", 0.3f }, { "pitch", 3.0f }, { "decay", 0.1f },
                                 { "reverse", 0.0f }, { "tape", 0.0f }, { "scatter", 0.0f }, { "variety", 0.3f } }),
        point ("Falling ratchets", { { "chance", 0.3f }, { "ramp", 0.9f }, { "pitch", -2.0f }, { "decay", 0.15f }, { "reverse", 0.05f },
                                     { "tape", 0.05f }, { "scatter", 0.05f } }),
        point ("Backwards world", { { "chance", 0.3f }, { "grid", 1.0f }, { "reverse", 0.8f }, { "tape", 0.0f }, { "scatter", 0.1f } }),
        point ("Total chaos", { { "chance", 0.7f }, { "grid", 3.0f }, { "variety", 1.0f }, { "pitch", 4.0f }, { "reverse", 0.3f },
                                { "tape", 0.3f }, { "scatter", 0.3f }, { "evolve", 1.0f } }),
        point ("Hold to drill", { { "chance", 0.0f }, { "length", 1.0f }, { "ramp", 0.8f }, { "reverse", 0.0f }, { "tape", 0.0f },
                                  { "scatter", 0.0f } }),
    };

    return points;
}

void DrillProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }

    parameters.state.setProperty ("startingPoint", point.name, nullptr);
}

void DrillProcessor::generate()
{
    if (auto* parameter = parameters.getParameter ("seed"))
    {
        const auto old = juce::roundToInt (seed->load());
        auto next = old;

        while (next == old)
            next = juce::Random::getSystemRandom().nextInt ({ 1, 10000 });

        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) next));
        parameter->endChangeGesture();
    }
}

//==============================================================================
// Il suono

void DrillProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    const auto size = juce::nextPowerOfTwo ((int) (currentSampleRate * historySeconds));

    for (auto& channel : history)
        channel.assign ((size_t) size, 0.0f);

    historyMask = size - 1;
    smoothMix.reset (currentSampleRate, 0.02);
    smoothMix.setCurrentAndTargetValue (mix->load());
    reset();
}

void DrillProcessor::reset()
{
    for (auto& channel : history)
        std::fill (channel.begin(), channel.end(), 0.0f);

    written = 0;
    running = {};
    lastStep = std::numeric_limits<juce::int64>::min();
    freeBeats = 0.0;
    wasPlaying = false;
    activeAction.store (-1);
}

float DrillProcessor::readHistory (int channel, double position) const noexcept
{
    const auto oldest = (double) std::max<juce::int64> (0, written - historyMask);
    const auto newest = (double) (written - 1);

    if (position < oldest || position > newest || written == 0)
        return 0.0f;

    const auto whole = (juce::int64) position;
    const auto t = (float) (position - (double) whole);
    const auto& data = history[(size_t) channel];
    const auto y0 = data[(size_t) (whole & historyMask)];
    const auto y1 = whole + 1 <= written - 1 ? data[(size_t) ((whole + 1) & historyMask)] : y0;
    return y0 + (y1 - y0) * t;
}

void DrillProcessor::startEvent (const Event& event, double, double samplesPerBeat, juce::int64 startSample)
{
    running = {};
    running.active = true;
    running.event = event;
    running.startSample = startSample;
    running.samplesPerBeat = samplesPerBeat;
    running.stepSamples = gridBeats (juce::roundToInt (grid->load())) * samplesPerBeat;
    running.length = (double) event.steps * running.stepSamples;
    running.sliceLength = repeatBeats (event.repeat) * samplesPerBeat;
}

void DrillProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0 || history[0].empty())
        return;

    // Il tempo del brano: suonando si segue la battuta, da fermi un orologio suo
    auto bpm = 120.0, ppq = 0.0, barBeats = 4.0;
    auto playing = false;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                bpm = juce::jlimit (20.0, 999.0, *songBpm);

            if (const auto songPpq = position->getPpqPosition())
                ppq = *songPpq;

            if (const auto signature = position->getTimeSignature(); signature.hasValue() && signature->denominator > 0)
                barBeats = juce::jlimit (1.0, 16.0, 4.0 * (double) signature->numerator / (double) signature->denominator);

            playing = position->getIsPlaying();
        }

    if (playing != wasPlaying)
    {
        running.active = false;
        lastStep = std::numeric_limits<juce::int64>::min();
        wasPlaying = playing;
    }

    const auto settings = currentSettings (barBeats);
    const auto stepBeats = gridBeats (settings.grid);
    const auto beatsPerSample = bpm / 60.0 / currentSampleRate;
    const auto samplesPerBeat = currentSampleRate * 60.0 / bpm;
    const auto startBeat = playing ? ppq : freeBeats;
    const auto sliceFade = sliceFadeSeconds * currentSampleRate, edgeFade = edgeFadeSeconds * currentSampleRate;
    const auto repeatGain = 1.0f - 0.6f * decay->load();
    smoothMix.setTargetValue (mix->load());

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    auto peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto beat = startBeat + (double) i * beatsPerSample;
        const std::array<float, 2> input { left[i], right[i] };

        for (size_t c = 0; c < 2; ++c)
            history[c][(size_t) (written & historyMask)] = input[c];

        const auto now = written++;

        if (running.active && (double) (now - running.startSample) >= running.length)
            running.active = false;

        // A ogni passo nuovo: lo schema dice se lì comincia un trapano
        if (! running.active)
        {
            const auto step = (juce::int64) std::floor (beat / stepBeats + 1.0e-9);

            if (step != lastStep)
            {
                lastStep = step;
                const auto intoStep = (beat - (double) step * stepBeats) * samplesPerBeat;

                if (intoStep < 0.010 * currentSampleRate)
                {
                    const auto bar = (juce::int64) std::floor (((double) step * stepBeats) / barBeats + 1.0e-9);
                    const auto stepInBar = juce::roundToInt (((double) step * stepBeats - (double) bar * barBeats) / stepBeats);
                    const auto barPlan = plan (settings, bar);

                    for (int e = 0; e < barPlan.numEvents; ++e)
                        if (barPlan.events[(size_t) e].startStep == stepInBar)
                        {
                            startEvent (barPlan.events[(size_t) e], (double) step * stepBeats, samplesPerBeat, now - (juce::int64) intoStep);
                            break;
                        }
                }
            }
        }

        const auto mixNow = smoothMix.getNextValue();

        if (! running.active)
        {
            peak = std::max (peak, std::max (std::abs (input[0]), std::abs (input[1])));
            continue;
        }

        auto& r = running;
        const auto t = (double) (now - r.startSample);
        const auto edge = (float) juce::jlimit (0.0, 1.0, std::min (t / edgeFade, (r.length - t) / edgeFade));
        std::array<float, 2> wet {};

        switch (r.event.action)
        {
            case Action::repeat:
            {
                // Un pezzo finito: il prossimo, più fitto o più largo (mai più lungo di quello che è già passato)
                while (t - r.sliceStart >= r.sliceLength)
                {
                    r.sliceStart += r.sliceLength;
                    ++r.slice;
                    const auto beats = nextSliceBeats (repeatBeats (r.event.repeat), r.length / r.samplesPerBeat, r.sliceStart / r.samplesPerBeat, r.event.ramp);
                    r.sliceLength = juce::jlimit (32.0, std::max (32.0, r.sliceStart), beats * r.samplesPerBeat);
                }

                const auto u = t - r.sliceStart;
                const auto window = (float) juce::jlimit (0.0, 1.0, std::min ((u + 1.0) / sliceFade, (r.sliceLength - u) / sliceFade));

                // Il primo pezzo è il suono com'è (si registra mentre passa): si spegne solo alla fine
                if (r.slice == 0)
                {
                    const auto out = (float) juce::jlimit (0.0, 1.0, (r.sliceLength - u) / sliceFade);
                    wet = { input[0] * out, input[1] * out };
                    break;
                }

                // Più su = letto più in fretta: il pezzo ricomincia prima della fine, con una dissolvenza anche lì
                const auto semitones = juce::jlimit (-24.0f, 24.0f, r.event.pitch * (float) r.slice);
                const auto rate = std::pow (2.0, (double) semitones / 12.0);
                const auto inSlice = std::fmod (u * rate, r.sliceLength);
                const auto sourceFade = sliceFade * rate;
                const auto wrap = (float) juce::jlimit (0.0, 1.0, std::min ((inSlice + rate) / sourceFade, (r.sliceLength - inSlice) / sourceFade));
                const auto position = (double) r.startSample + inSlice;
                const auto gain = window * wrap * std::pow (repeatGain, (float) r.slice);

                for (int c = 0; c < 2; ++c)
                    wet[(size_t) c] = readHistory (c, position) * gain;

                break;
            }

            case Action::reverse:
            {
                const auto position = (double) r.startSample - 1.0 - t;

                for (int c = 0; c < 2; ++c)
                    wet[(size_t) c] = readHistory (c, position);

                break;
            }

            case Action::tape:
            {
                const auto progress = t / r.length;
                r.tapePosition += std::pow (1.0 - progress, 1.6);
                const auto fade = (float) juce::square (juce::jlimit (0.0, 1.0, (1.0 - progress) / 0.25));

                for (int c = 0; c < 2; ++c)
                    wet[(size_t) c] = readHistory (c, (double) r.startSample + r.tapePosition) * fade;

                break;
            }

            case Action::scatter:
            {
                const auto chunk = (int) (t / r.stepSamples);
                const auto u = t - (double) chunk * r.stepSamples;
                auto back = (double) (1 + (int) (hashUnit (r.event.salt, chunk, chunk, 11) * 8.0f)) * r.stepSamples;

                if (back > (double) historyMask * 0.5)
                    back = r.stepSamples;

                const auto window = (float) juce::jlimit (0.0, 1.0, std::min ((u + 1.0) / sliceFade, (r.stepSamples - u) / sliceFade));

                for (int c = 0; c < 2; ++c)
                    wet[(size_t) c] = readHistory (c, (double) now - back) * window;

                break;
            }
        }

        const auto amount = edge * mixNow;
        left[i] = input[0] + amount * (wet[0] - input[0]);
        right[i] = input[1] + amount * (wet[1] - input[1]);
        peak = std::max (peak, std::max (std::abs (left[i]), std::abs (right[i])));
    }

    if (! playing)
        freeBeats += (double) numSamples * beatsPerSample;

    shownBeat.store (startBeat + (double) numSamples * beatsPerSample);
    shownBarBeats.store (barBeats);
    activeAction.store (running.active ? (int) running.event.action : -1);
    outputLevel.store (std::max (peak, outputLevel.load() * 0.9f));
}

juce::AudioProcessorEditor* DrillProcessor::createEditor()
{
    return new DrillEditor (*this);
}
