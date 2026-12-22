#include "GateProcessor.h"
#include "GateEditor.h"

namespace
{
    constexpr auto sourceProperty = "keySource"; // il canale che apre il gate, nello stato: "track:5"
    constexpr float floorDb = -100.0f;

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }
    juce::String decibels (float value, int) { return juce::String (value, 1) + " dB"; }

    juce::String milliseconds (float value, int)
    {
        if (value >= 1000.0f)
            return juce::String (value / 1000.0f, 2) + " s";

        return juce::String (value, value < 1.0f ? 2 : (value < 10.0f ? 1 : 0)) + " ms";
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    constexpr std::array<std::pair<const char*, double>, GateProcessor::numNotes> notes { { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 },
                                                                                            { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 }, { "1/32", 0.125 } } };
    constexpr std::array<double, GateProcessor::numLookaheads> lookaheads { 0.0, 0.5, 1.0, 2.0, 5.0, 10.0 };
    constexpr std::array<bool, GateProcessor::numSteps> defaultSteps { true, false, true, true, true, false, true, false,
                                                                       true, true, false, true, true, false, true, true };

    // Il ginocchio morbido dell'Expand (6 dB attorno alla soglia): quanto abbassa un suono a x dB dalla soglia
    float expansionDb (float x, float ratio, bool soft) noexcept
    {
        constexpr auto width = 6.0f;
        const auto slope = ratio - 1.0f;

        if (! soft)
            return x < 0.0f ? slope * x : 0.0f;

        if (x <= -0.5f * width)
            return slope * x;

        if (x >= 0.5f * width)
            return 0.0f;

        const auto over = x - 0.5f * width;
        return -slope * over * over / (2.0f * width);
    }
}

GateProcessor::GateProcessor()
    : SolEffect ("Gate", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    threshold = get ("threshold");
    hysteresis = get ("hysteresis");
    range = get ("range");
    attack = get ("attack");
    hold = get ("hold");
    release = get ("release");
    ratio = get ("ratio");
    mode = get ("mode");
    character = get ("character");
    listen = get ("listen");
    keyLow = get ("keyLow");
    keyHigh = get ("keyHigh");
    lookahead = get ("lookahead");
    rhythm = get ("rhythm");
    note = get ("note");
    mix = get ("mix");
    output = get ("output");

    for (size_t i = 0; i < steps.size(); ++i)
        steps[i] = parameters.getRawParameterValue ("step" + juce::String (i + 1));
}

juce::String GateProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Gate", "Expand", "Duck" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::String GateProcessor::noteName (int which) { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].first; }
double GateProcessor::noteBeats (int which)      { return notes[(size_t) juce::jlimit (0, numNotes - 1, which)].second; }
double GateProcessor::lookaheadMs (int choice)   { return lookaheads[(size_t) juce::jlimit (0, numLookaheads - 1, choice)]; }

juce::AudioProcessorValueTreeState::ParameterLayout GateProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto dB = Attributes().withStringFromValueFunction (decibels);
    const auto ms = Attributes().withStringFromValueFunction (milliseconds);
    StringArray modes, noteNames, lookaheadNames;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    for (int i = 0; i < numNotes; ++i)
        noteNames.add (noteName (i));

    for (int i = 0; i < numLookaheads; ++i)
        lookaheadNames.add (i == 0 ? String ("Off") : String (lookaheadMs (i), lookaheadMs (i) < 1.0 ? 1 : 0) + " ms");

    NormalisableRange<float> holdRange (0.0f, 2000.0f, 0.1f);
    holdRange.setSkewForCentre (120.0f);
    NormalisableRange<float> ratioRange (1.2f, 10.0f, 0.1f);
    ratioRange.setSkewForCentre (3.0f);

    layout.add (std::make_unique<Float> (ParameterID ("threshold", 1), "Threshold", NormalisableRange<float> (-80.0f, 0.0f, 0.1f), -40.0f, dB));
    layout.add (std::make_unique<Float> (ParameterID ("hysteresis", 1), "Hysteresis", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f, dB));
    layout.add (std::make_unique<Float> (ParameterID ("range", 1), "Range", NormalisableRange<float> (-80.0f, 0.0f, 0.1f), -60.0f, dB));
    layout.add (std::make_unique<Float> (ParameterID ("attack", 1), "Attack", logRange (0.01f, 100.0f), 0.5f, ms));
    layout.add (std::make_unique<Float> (ParameterID ("hold", 1), "Hold", holdRange, 50.0f, ms));
    layout.add (std::make_unique<Float> (ParameterID ("release", 1), "Release", logRange (5.0f, 4000.0f), 150.0f, ms));
    layout.add (std::make_unique<Float> (ParameterID ("ratio", 1), "Ratio", ratioRange, 2.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return "1:" + String (value, 1); })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Mode", modes, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("character", 1), "Character", StringArray { "Soft", "Hard" }, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("listen", 1), "Key listen", false));
    layout.add (std::make_unique<Float> (ParameterID ("keyLow", 1), "Key low cut", logRange (20.0f, 4000.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<Float> (ParameterID ("keyHigh", 1), "Key high cut", logRange (500.0f, 20000.0f), 20000.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value > 19500.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("lookahead", 1), "Lookahead", lookaheadNames, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("rhythm", 1), "Rhythm", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("note", 1), "Step length", noteNames, 3));

    for (int i = 0; i < numSteps; ++i)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID ("step" + String (i + 1), 1), "Step " + String (i + 1), defaultSteps[(size_t) i]));

    layout.add (std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, Attributes().withStringFromValueFunction (percent)));
    layout.add (std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    return layout;
}

const std::vector<GateProcessor::StartingPoint>& GateProcessor::startingPoints()
{
    // Ogni punto di partenza rimette tutto (quello che non dice resta come qui)
    const auto point = [] (const char* name, std::vector<std::pair<juce::String, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values { { "mode", 0 }, { "character", 0 }, { "threshold", -40 }, { "hysteresis", 6 }, { "range", -60 },
                                                             { "attack", 0.5f }, { "hold", 50 }, { "release", 150 }, { "ratio", 2 }, { "keyLow", 20 },
                                                             { "keyHigh", 20000 }, { "lookahead", 0 }, { "rhythm", 0 }, { "listen", 0 }, { "mix", 1 } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Kick Clean",        { { "character", 1 }, { "threshold", -30 }, { "range", -60 }, { "attack", 0.1f }, { "hold", 40 }, { "release", 120 }, { "keyHigh", 2000 }, { "lookahead", 2 } }),
        point ("Snare Tight",       { { "character", 1 }, { "threshold", -28 }, { "range", -40 }, { "attack", 0.2f }, { "hold", 30 }, { "release", 180 }, { "keyLow", 150 }, { "keyHigh", 8000 }, { "lookahead", 2 } }),
        point ("Toms Ring Control", { { "threshold", -32 }, { "hysteresis", 8 }, { "range", -30 }, { "attack", 0.5f }, { "hold", 80 }, { "release", 400 }, { "keyLow", 60 }, { "keyHigh", 5000 }, { "lookahead", 2 } }),
        point ("Hi-hat Bleed Off",  { { "character", 1 }, { "threshold", -26 }, { "range", -50 }, { "attack", 0.1f }, { "hold", 25 }, { "release", 120 }, { "keyLow", 180 }, { "keyHigh", 2500 }, { "lookahead", 2 } }),
        point ("Vocal Breaths",     { { "mode", 1 }, { "threshold", -45 }, { "ratio", 2 }, { "range", -15 }, { "attack", 1 }, { "hold", 60 }, { "release", 250 } }),
        point ("Guitar Noise",      { { "mode", 1 }, { "threshold", -50 }, { "ratio", 3 }, { "range", -30 }, { "attack", 2 }, { "hold", 80 }, { "release", 300 } }),
        point ("Bass Tight",        { { "threshold", -40 }, { "range", -25 }, { "attack", 1 }, { "hold", 20 }, { "release", 80 }, { "keyHigh", 1000 } }),
        point ("80s Gated Reverb",  { { "character", 1 }, { "threshold", -30 }, { "hysteresis", 4 }, { "range", -80 }, { "attack", 0.1f }, { "hold", 250 }, { "release", 40 } }),
        point ("Duck Under Kick",   { { "mode", 2 }, { "threshold", -30 }, { "range", -12 }, { "attack", 2 }, { "hold", 30 }, { "release", 150 } }),
        point ("Trance Gate 1/16",  { { "character", 1 }, { "threshold", -80 }, { "hysteresis", 0 }, { "range", -80 }, { "attack", 0.5f }, { "hold", 0 }, { "release", 40 }, { "rhythm", 1 } }),
    };

    return points;
}

void GateProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

const std::vector<std::pair<juce::String, std::array<bool, GateProcessor::numSteps>>>& GateProcessor::rhythmPatterns()
{
    static const std::vector<std::pair<juce::String, std::array<bool, numSteps>>> patterns {
        { "Trance 1",  defaultSteps },
        { "Trance 2",  { true, true, false, true, true, false, true, true, true, true, false, true, true, false, true, false } },
        { "Eighths",   { true, false, true, false, true, false, true, false, true, false, true, false, true, false, true, false } },
        { "Offbeats",  { false, false, true, false, false, false, true, false, false, false, true, false, false, false, true, false } },
        { "Half bar",  { true, true, true, true, true, true, true, true, false, false, false, false, false, false, false, false } },
        { "Stutter",   { true, true, true, true, true, true, true, true, true, false, true, false, true, true, false, false } },
        { "All on",    { true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true } },
    };

    return patterns;
}

void GateProcessor::setSteps (const std::array<bool, numSteps>& lit)
{
    for (int i = 0; i < numSteps; ++i)
        if (auto* parameter = parameters.getParameter ("step" + juce::String (i + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (lit[(size_t) i] ? 1.0f : 0.0f);
            parameter->endChangeGesture();
        }
}

float GateProcessor::curveDb (Mode which, bool soft, float inputDb, float thresholdDb, float hysteresisDb, float rangeDb, float ratioValue, bool opening) noexcept
{
    switch (which)
    {
        case Mode::expand: return inputDb + std::max (rangeDb, expansionDb (inputDb - thresholdDb, ratioValue, soft));
        case Mode::duck:   return inputDb >= (opening ? thresholdDb : thresholdDb - hysteresisDb) ? inputDb + rangeDb : inputDb;
        case Mode::gate:   break;
    }

    return inputDb >= (opening ? thresholdDb : thresholdDb - hysteresisDb) ? inputDb : inputDb + rangeDb;
}

//==============================================================================

Sidechain::Request GateProcessor::request() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), Sidechain::Tap::postEffects };
}

void GateProcessor::setKeySource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> GateProcessor::getKeySource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void GateProcessor::readSource()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
}

void GateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readSource();
}

GateProcessor::Point GateProcessor::getHistory (int index) const noexcept
{
    const auto at = (size_t) ((historyWrite.load (std::memory_order_acquire) + index) & (historySize - 1));
    const auto& values = history[at];
    return { values[0].load (std::memory_order_relaxed), values[1].load (std::memory_order_relaxed), values[2].load (std::memory_order_relaxed),
             (State) juce::jlimit (0, 3, (int) values[3].load (std::memory_order_relaxed)) };
}

juce::AudioProcessorEditor* GateProcessor::createEditor()
{
    return new GateEditor (*this);
}

//==============================================================================

void GateProcessor::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    delay.setSize (2, (int) std::ceil (newSampleRate * lookaheads.back() / 1000.0) + 4);
    windowLength = std::max (1, juce::roundToInt (0.015 * newSampleRate));
    windowValues.assign ((size_t) windowLength + 2, 0.0f);
    windowTimes.assign ((size_t) windowLength + 2, 0);
    smoothMix.reset (newSampleRate, 0.05);
    smoothOutput.reset (newSampleRate, 0.05);
    setLatencySamples (juce::roundToInt (lookaheadMs ((int) lookahead->load()) * newSampleRate / 1000.0));
    reset();
}

void GateProcessor::reset()
{
    for (auto* states : { &lowStates, &highStates })
        for (auto& channel : *states)
            for (auto& stage : channel)
                stage.reset();

    peak = 0.0f;
    windowFront = windowCount = 0;
    sampleCount = 0;
    holdLeft = 0;
    progress = 1.0f;
    travelOpening = false;
    delay.clear();
    delayWrite = 0;
    freeBeats = 0.0;
    historyCountdown = 0;
    historyKey = historyOut = floorDb;

    // Si parte chiusi (il Duck aperto: non abbassa niente)
    state = State::closed;
    gainDb = fromDb = (Mode) (int) mode->load() == Mode::duck ? 0.0f : range->load();
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    reductionDb.store (0.0f);
    keyDb.store (floorDb);
    shownState.store (0);

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);

    for (auto& point : history)
    {
        point[0].store (floorDb);
        point[1].store (floorDb);
        point[2].store (0.0f);
        point[3].store (0.0f);
    }
}

// Il livello che il gate sente: il massimo della finestra (una coda di candidati che scendono: il primo è il massimo)
float GateProcessor::detect (float level) noexcept
{
    const auto capacity = (int) windowValues.size();

    if (capacity == 0)
        return level;

    while (windowCount > 0 && windowValues[(size_t) ((windowFront + windowCount - 1) % capacity)] <= level)
        --windowCount;

    const auto back = (size_t) ((windowFront + windowCount) % capacity);
    windowValues[back] = level;
    windowTimes[back] = sampleCount;
    ++windowCount;

    while (windowTimes[(size_t) windowFront] <= sampleCount - windowLength)
    {
        windowFront = (windowFront + 1) % capacity;
        --windowCount;
    }

    ++sampleCount;
    const auto highest = windowValues[(size_t) windowFront];
    peak = highest >= peak ? highest : highest + (peak - highest) * peakFall;
    return peak;
}

// Un campione del gate: dove va il guadagno (dB) sentendo il key a levelDb; allowed: il passo di Rhythm è acceso
float GateProcessor::nextGainDb (float levelDb, bool allowed) noexcept
{
    const auto which = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
    const auto soft = character->load() < 0.5f;
    const auto openAt = threshold->load();
    const auto closeAt = openAt - hysteresis->load();
    const auto floor = range->load();
    const auto toSamples = [this] (std::atomic<float>* milliseconds) { return std::max (1.0f, milliseconds->load() * 0.001f * (float) sampleRate); };
    const auto holdSamples = (int) (hold->load() * 0.001f * (float) sampleRate);

    if (which == Mode::expand)
    {
        // Sotto la soglia abbassa col Ratio (fino a Range); Hold tiene fermo prima di scendere
        const auto target = allowed ? std::max (floor, expansionDb (levelDb - openAt, ratio->load(), soft)) : floor;

        if (allowed && levelDb >= openAt)
            holdLeft = holdSamples;

        if (target > gainDb)
        {
            gainDb += (target - gainDb) * (1.0f - std::exp (-3.0f / toSamples (attack)));
            state = gainDb > -0.5f ? State::open : State::closing;
        }
        else if (holdLeft > 0 && allowed)
        {
            --holdLeft;
            state = State::holding;
        }
        else
        {
            gainDb += (target - gainDb) * (1.0f - std::exp (-3.0f / toSamples (release)));
            state = gainDb > target + 0.5f ? State::closing : (gainDb > -0.5f ? State::open : State::closed);
        }

        return gainDb;
    }

    // Gate e Duck: si apre sopra la soglia, si chiude solo sotto la soglia meno Hysteresis, dopo Hold
    const auto startTravel = [this] (bool opening)
    {
        fromDb = gainDb;
        progress = 0.0f;
        travelOpening = opening;
    };

    if (allowed && levelDb >= openAt)
    {
        if (state == State::closed || state == State::closing)
            startTravel (true);

        state = State::open;
        holdLeft = holdSamples;
    }
    else if (state == State::open || state == State::holding)
    {
        if (! allowed)
        {
            state = State::closing;
            startTravel (false);
        }
        else if (levelDb >= closeAt)
        {
            state = State::open;
            holdLeft = holdSamples;
        }
        else if (holdLeft > 0)
        {
            --holdLeft;
            state = State::holding;
        }
        else
        {
            state = State::closing;
            startTravel (false);
        }
    }

    const auto isOpen = state == State::open || state == State::holding;
    const auto openDb = which == Mode::duck ? floor : 0.0f;
    const auto closedDb = which == Mode::duck ? 0.0f : floor;
    const auto target = isOpen ? openDb : closedDb;

    if (progress < 1.0f)
    {
        // Il viaggio dura Attack (aprendo) o Release (chiudendo). Il guadagno che sale va dritto in ampiezza
        // (l'attacco del colpo resta pieno), quello che scende va dritto in dB (si spegne come una coda vera).
        // Soft: la curva parte e arriva piano
        progress = std::min (1.0f, progress + 1.0f / toSamples (travelOpening ? attack : release));
        const auto shaped = soft ? progress * progress * (3.0f - 2.0f * progress) : progress;

        if (target > fromDb)
        {
            const auto from = juce::Decibels::decibelsToGain (fromDb, floorDb), to = juce::Decibels::decibelsToGain (target, floorDb);
            gainDb = juce::Decibels::gainToDecibels (from + (to - from) * shaped, floorDb);
        }
        else
        {
            gainDb = fromDb + (target - fromDb) * shaped;
        }
    }
    else
    {
        // Fermo: segue Range se lo giri (in 10 ms, niente scatti)
        gainDb += (target - gainDb) * (1.0f - std::exp (-1.0f / (0.01f * (float) sampleRate)));

        if (state == State::closing)
            state = State::closed;
    }

    return gainDb;
}

void GateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    const auto lookaheadSamples = std::min (delay.getNumSamples() - 1, juce::roundToInt (lookaheadMs ((int) lookahead->load()) * sampleRate / 1000.0));

    if (lookaheadSamples != getLatencySamples())
        setLatencySamples (lookaheadSamples);

    // Il tempo del brano (per Rhythm)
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

    const auto beatsPerSample = bpm / 60.0 / sampleRate;
    const auto stepBeats = noteBeats ((int) note->load());
    const auto useRhythm = rhythm->load() > 0.5f;
    std::array<bool, numSteps> lit {};

    for (size_t i = 0; i < lit.size(); ++i)
        lit[i] = steps[i]->load() > 0.5f;

    // Il key: questo canale o un altro (nei canali 2 e 3), filtrato
    const auto fromOther = sourceKind.load() != (int) Sidechain::Kind::none && buffer.getNumChannels() >= 4;
    receivingKey.store (fromOther);
    const auto lowCut = (double) keyLow->load(), highCut = (double) keyHigh->load();
    const auto cuttingLow = lowCut > 21.0, cuttingHigh = highCut < 19500.0;

    if (cuttingLow)
        lowCoefficients = EqFilters::highPass (sampleRate, lowCut, 0.7071);

    if (cuttingHigh)
        highCoefficients = EqFilters::lowPass (sampleRate, std::min (highCut, 0.45 * sampleRate), 0.7071);

    peakFall = std::exp (-1.0f / (0.003f * (float) sampleRate));
    const auto listening = listen->load() > 0.5f;
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    const auto samplesPerPoint = std::max (1, juce::roundToInt (sampleRate / historyRate));

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    const float* keyLeft = fromOther ? buffer.getReadPointer (2) : left;
    const float* keyRight = fromOther ? buffer.getReadPointer (3) : right;
    const auto delaySize = delay.getNumSamples();
    std::array<float, 2> peakIn {}, peakOut {};
    auto step = currentStep.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const std::array<float, 2> input { left[i], right[i] };
        std::array<float, 2> key { keyLeft[i], keyRight[i] };

        for (size_t c = 0; c < 2; ++c)
        {
            peakIn[c] = std::max (peakIn[c], std::abs (input[c]));

            if (cuttingLow)
                key[c] = lowStates[c][1].process (lowCoefficients, lowStates[c][0].process (lowCoefficients, key[c]));

            if (cuttingHigh)
                key[c] = highStates[c][1].process (highCoefficients, highStates[c][0].process (highCoefficients, key[c]));
        }

        const auto levelDb = juce::Decibels::gainToDecibels (detect (std::max (std::abs (key[0]), std::abs (key[1]))), floorDb);

        // Rhythm: il passo di adesso
        auto allowed = true;

        if (useRhythm)
        {
            const auto beats = playing ? ppq + i * beatsPerSample : freeBeats;
            step = (int) std::fmod (std::floor (beats / stepBeats), (double) numSteps);
            step = (step + numSteps) % numSteps;
            allowed = lit[(size_t) step];
        }

        freeBeats += beatsPerSample;
        const auto gain = juce::Decibels::decibelsToGain (nextGainDb (levelDb, allowed), floorDb);

        // Lookahead: il suono esce in ritardo, il key no (il gate è già aperto quando arriva il colpo)
        std::array<float, 2> dry = input;

        if (lookaheadSamples > 0)
        {
            const auto readAt = (delayWrite - lookaheadSamples + delaySize) % delaySize;

            for (int c = 0; c < 2; ++c)
            {
                delay.setSample (c, delayWrite, input[(size_t) c]);
                dry[(size_t) c] = delay.getSample (c, readAt);
            }

            delayWrite = (delayWrite + 1) % delaySize;
        }

        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();
        std::array<float, 2> out {};

        for (size_t c = 0; c < 2; ++c)
        {
            out[c] = listening ? key[c] : (dry[c] + (dry[c] * gain - dry[c]) * mixAmount) * gainOut;
            peakOut[c] = std::max (peakOut[c], std::abs (out[c]));
        }

        left[i] = out[0];
        right[i] = out[1];

        historyKey = std::max (historyKey, levelDb);
        historyOut = std::max (historyOut, juce::Decibels::gainToDecibels (std::max (std::abs (out[0]), std::abs (out[1])), floorDb));

        if (--historyCountdown <= 0)
        {
            historyCountdown = samplesPerPoint;
            const auto at = (size_t) historyWrite.load (std::memory_order_relaxed);
            history[at][0].store (historyKey, std::memory_order_relaxed);
            history[at][1].store (historyOut, std::memory_order_relaxed);
            history[at][2].store (gainDb, std::memory_order_relaxed);
            history[at][3].store ((float) (int) state, std::memory_order_relaxed);
            historyWrite.store ((int) ((at + 1) & (historySize - 1)), std::memory_order_release);
            historyKey = historyOut = floorDb;
        }
    }

    currentStep.store (step, std::memory_order_relaxed);
    reductionDb.store (std::min (0.0f, gainDb));
    keyDb.store (juce::Decibels::gainToDecibels (peak, floorDb));
    shownState.store ((int) state);
    const auto fall = (float) std::exp (-numSamples / (0.3 * sampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}
