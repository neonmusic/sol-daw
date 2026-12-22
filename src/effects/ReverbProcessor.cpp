#include "ReverbProcessor.h"
#include "ReverbEditor.h"

// Le misure di ogni modo
struct ReverbProcessor::ModeShape
{
    float shortestMs, longestMs;          // le linee con Size = 1, dalla più corta alla più lunga (lunghezze prime)
    float sizeLow, sizeHigh;              // Size 0 % e 100 %: quanto si accorciano o allungano le linee
    std::array<float, 4> diffusersMs;     // la diffusione davanti
    float diffusionGain;                  // con Diffusion al 100 %
    float loopDiffusion;                  // l'allpass dentro ogni linea
    int earlyCount;
    float earlySpanMs;                    // le prime riflessioni arrivano entro questo tempo
    float modulationMs;                   // quanto si muovono le linee con MOD al 100 %
    float shimmer;                        // quanta ottava sopra gira nella coda
    bool bloom;
    float level;                          // per sentire tutti i modi forti uguale
};

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }
    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }
    juce::String hertz (float value, int) { return EqFilters::hzText (value); }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    juce::NormalisableRange<float> skewed (float low, float high, float centre, float step = 0.0f)
    {
        juce::NormalisableRange<float> range (low, high, step);
        range.setSkewForCentre (centre);
        return range;
    }

    // I valori delle note del Pre-delay a tempo, in battiti (un battito = un quarto)
    constexpr std::array<float, 7> noteBeats { 1.0f / 16.0f, 1.0f / 8.0f, 1.0f / 6.0f, 1.0f / 4.0f, 1.0f / 3.0f, 1.0f / 2.0f, 1.0f };

    constexpr float pi = juce::MathConstants<float>::pi;
}

const ReverbProcessor::ModeShape& ReverbProcessor::shapeOf (Mode which)
{
    static const std::array<ModeShape, numModes> shapes {{
        // Room: corta, le prime riflessioni si sentono
        { 10.0f, 47.0f, 0.45f, 1.4f, { 3.1f, 2.3f, 7.9f, 5.7f }, 0.70f, 0.30f, 12, 38.0f, 1.0f, 0.0f, false, 0.79f },
        // Chamber: media, densa, calda
        { 15.0f, 66.0f, 0.5f, 1.5f, { 4.1f, 3.3f, 10.3f, 7.7f }, 0.75f, 0.40f, 10, 55.0f, 1.1f, 0.0f, false, 0.95f },
        // Hall: larga e lunga
        { 25.0f, 95.0f, 0.5f, 1.6f, { 4.77f, 3.59f, 12.73f, 9.31f }, 0.75f, 0.35f, 12, 85.0f, 1.2f, 0.0f, false, 1.13f },
        // Plate: niente stanza, subito densa e brillante
        { 11.0f, 61.0f, 0.55f, 1.45f, { 1.7f, 2.9f, 4.3f, 6.1f }, 0.85f, 0.55f, 16, 9.0f, 0.9f, 0.0f, false, 0.84f },
        // Space: enorme, mossa
        { 55.0f, 190.0f, 0.6f, 1.8f, { 6.3f, 4.9f, 15.7f, 11.9f }, 0.75f, 0.45f, 8, 160.0f, 1.0f, 0.0f, false, 1.39f },
        // Shimmer: come la Hall, con l'ottava sopra nella coda
        { 27.0f, 101.0f, 0.5f, 1.6f, { 4.77f, 3.59f, 12.73f, 9.31f }, 0.75f, 0.35f, 10, 80.0f, 1.2f, 0.38f, false, 1.44f },
        // Bloom: davanti le onde lunghe, il suono cresce piano
        { 33.0f, 115.0f, 0.5f, 1.6f, { 4.77f, 3.59f, 12.73f, 9.31f }, 0.7f, 0.45f, 6, 120.0f, 1.0f, 0.0f, true, 1.26f },
    }};

    return shapes[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::String ReverbProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Room", "Chamber", "Hall", "Plate", "Space", "Shimmer", "Bloom" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::String ReverbProcessor::noteName (int note)
{
    static const std::array<const char*, 7> names { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4" };
    return names[(size_t) juce::jlimit (0, 6, note)];
}

//==============================================================================

ReverbProcessor::ReverbProcessor()
    : SolEffect ("Reverb", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    mode = get ("mode");
    color = get ("color");
    freeze = get ("freeze");
    modAmount = get ("modAmount");
    modRate = get ("modRate");
    lowCut = get ("lowCut");
    highCut = get ("highCut");
    preDelay = get ("preDelay");
    preSync = get ("preSync");
    preNote = get ("preNote");
    diffusion = get ("diffusion");
    size = get ("size");
    width = get ("width");
    mix = get ("mix");
    early = get ("early");
    decay = get ("decay");
    lowMult = get ("lowMult");
    lowFreq = get ("lowFreq");
    highMult = get ("highMult");
    highFreq = get ("highFreq");
    output = get ("output");
    driveOn = get ("driveOn");
    driveAmount = get ("drive");
    driveType = get ("driveType");
    drivePost = get ("drivePost");
    duckOn = get ("duckOn");
    duckAmount = get ("duckAmount");
    duckRelease = get ("duckRelease");
    gateOn = get ("gateOn");
    gateThreshold = get ("gateThreshold");
    gateHold = get ("gateHold");
}

juce::AudioProcessorValueTreeState::ParameterLayout ReverbProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray modes;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    StringArray notes;

    for (int i = 0; i < 7; ++i)
        notes.add (noteName (i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto hz = Attributes().withStringFromValueFunction (hertz);
    const auto times = Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 2); });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Mode", modes, (int) Mode::hall),
                std::make_unique<AudioParameterChoice> (ParameterID ("color", 1), "Color", StringArray { "Now", "80s", "70s" }, 0),
                std::make_unique<AudioParameterBool> (ParameterID ("freeze", 1), "Freeze", false),
                std::make_unique<Float> (ParameterID ("modAmount", 1), "Mod amount", NormalisableRange<float> (0.0f, 1.0f), 0.35f, pc),
                std::make_unique<Float> (ParameterID ("modRate", 1), "Mod rate", skewed (0.05f, 5.0f, 0.6f), 0.6f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 1.0f ? 2 : 1) + " Hz"; })),
                std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 1000.0f), 100.0f, hz),
                std::make_unique<Float> (ParameterID ("highCut", 1), "High cut", logRange (1000.0f, 20000.0f), 10000.0f, hz),
                std::make_unique<Float> (ParameterID ("preDelay", 1), "Pre-delay", skewed (0.0f, 500.0f, 60.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + " ms"; })),
                std::make_unique<AudioParameterBool> (ParameterID ("preSync", 1), "Pre-delay sync", false,
                                                      AudioParameterBoolAttributes().withAutomatable (false)),
                std::make_unique<AudioParameterChoice> (ParameterID ("preNote", 1), "Pre-delay note", notes, 3),
                std::make_unique<Float> (ParameterID ("diffusion", 1), "Diffusion", NormalisableRange<float> (0.0f, 1.0f), 0.8f, pc),
                std::make_unique<Float> (ParameterID ("size", 1), "Size", NormalisableRange<float> (0.0f, 1.0f), 0.6f, pc),
                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 1.5f), 1.0f, pc),
                std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pc),
                std::make_unique<Float> (ParameterID ("early", 1), "Early", NormalisableRange<float> (0.0f, 1.0f), 0.35f, pc),
                std::make_unique<Float> (ParameterID ("decay", 1), "Decay", skewed (0.2f, 30.0f, 3.0f, 0.01f), 2.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 10.0f ? 1 : 0) + " s"; })),
                std::make_unique<Float> (ParameterID ("lowMult", 1), "Low x", skewed (0.5f, 2.0f, 1.0f, 0.01f), 1.1f, times),
                std::make_unique<Float> (ParameterID ("lowFreq", 1), "Low x freq", logRange (50.0f, 1000.0f), 250.0f, hz),
                std::make_unique<Float> (ParameterID ("highMult", 1), "High x", NormalisableRange<float> (0.1f, 1.0f, 0.01f), 0.5f, times),
                std::make_unique<Float> (ParameterID ("highFreq", 1), "High x freq", logRange (1000.0f, 16000.0f), 4000.0f, hz),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction (decibels)),
                std::make_unique<AudioParameterBool> (ParameterID ("driveOn", 1), "Drive", false),
                std::make_unique<Float> (ParameterID ("drive", 1), "Drive amount", NormalisableRange<float> (0.0f, 1.0f), 0.25f, pc),
                std::make_unique<AudioParameterChoice> (ParameterID ("driveType", 1), "Drive type", StringArray { "Tape", "Tube", "Fuzz" }, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("drivePost", 1), "Drive where", StringArray { "Pre", "Post" }, 1),
                std::make_unique<AudioParameterBool> (ParameterID ("duckOn", 1), "Duck", false),
                std::make_unique<Float> (ParameterID ("duckAmount", 1), "Duck amount", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1) + " dB"; })),
                std::make_unique<Float> (ParameterID ("duckRelease", 1), "Duck release", skewed (20.0f, 2000.0f, 300.0f), 300.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return value >= 1000.0f ? String (value / 1000.0f, 2) + " s" : String (roundToInt (value)) + " ms";
                                         })),
                std::make_unique<AudioParameterBool> (ParameterID ("gateOn", 1), "Gate", false),
                std::make_unique<Float> (ParameterID ("gateThreshold", 1), "Gate threshold", NormalisableRange<float> (-60.0f, 0.0f, 0.5f), -30.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + " dB"; })),
                std::make_unique<Float> (ParameterID ("gateHold", 1), "Gate hold", skewed (0.0f, 1000.0f, 250.0f), 250.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + " ms"; })));
    return layout;
}

//==============================================================================
// I punti di partenza

const std::vector<ReverbProcessor::StartingPoint>& ReverbProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points {
        { "Vocal plate",   { { "mode", 3 }, { "color", 0 }, { "size", 0.55f }, { "decay", 1.8f }, { "preDelay", 40 }, { "diffusion", 0.85f }, { "early", 0.2f },
                             { "lowCut", 180 }, { "highCut", 9000 }, { "lowMult", 0.8f }, { "highMult", 0.55f }, { "modAmount", 0.3f }, { "mix", 0.22f } } },
        { "Drum room",     { { "mode", 0 }, { "color", 0 }, { "size", 0.4f }, { "decay", 0.7f }, { "preDelay", 5 }, { "diffusion", 0.7f }, { "early", 0.6f },
                             { "lowCut", 120 }, { "highCut", 12000 }, { "lowMult", 1.0f }, { "highMult", 0.6f }, { "modAmount", 0.15f }, { "mix", 0.2f } } },
        { "Warm chamber",  { { "mode", 1 }, { "color", 2 }, { "size", 0.5f }, { "decay", 1.6f }, { "preDelay", 20 }, { "diffusion", 0.8f }, { "early", 0.35f },
                             { "lowCut", 100 }, { "highCut", 8000 }, { "lowMult", 1.2f }, { "highMult", 0.45f }, { "modAmount", 0.4f }, { "mix", 0.25f } } },
        { "Big hall",      { { "mode", 2 }, { "color", 0 }, { "size", 0.8f }, { "decay", 3.8f }, { "preDelay", 30 }, { "diffusion", 0.85f }, { "early", 0.35f },
                             { "lowCut", 100 }, { "highCut", 10000 }, { "lowMult", 1.2f }, { "highMult", 0.5f }, { "modAmount", 0.4f }, { "mix", 0.3f } } },
        { "80s snare",     { { "mode", 2 }, { "color", 1 }, { "size", 0.6f }, { "decay", 2.2f }, { "preDelay", 10 }, { "diffusion", 0.9f }, { "early", 0.5f },
                             { "lowCut", 250 }, { "highCut", 9000 }, { "lowMult", 0.8f }, { "highMult", 0.6f }, { "modAmount", 0.3f }, { "mix", 0.3f } } },
        { "Endless space", { { "mode", 4 }, { "color", 0 }, { "size", 0.9f }, { "decay", 14.0f }, { "preDelay", 60 }, { "diffusion", 0.9f }, { "early", 0.15f },
                             { "lowCut", 150 }, { "highCut", 8000 }, { "lowMult", 1.0f }, { "highMult", 0.4f }, { "modAmount", 0.6f }, { "mix", 0.4f } } },
        { "Shimmer pad",   { { "mode", 5 }, { "color", 0 }, { "size", 0.75f }, { "decay", 8.0f }, { "preDelay", 40 }, { "diffusion", 0.9f }, { "early", 0.1f },
                             { "lowCut", 200 }, { "highCut", 12000 }, { "lowMult", 0.8f }, { "highMult", 0.6f }, { "modAmount", 0.5f }, { "mix", 0.4f } } },
        { "Bloom swell",   { { "mode", 6 }, { "color", 0 }, { "size", 0.7f }, { "decay", 5.0f }, { "preDelay", 0 }, { "diffusion", 0.9f }, { "early", 0.0f },
                             { "lowCut", 120 }, { "highCut", 9000 }, { "lowMult", 1.0f }, { "highMult", 0.5f }, { "modAmount", 0.5f }, { "mix", 0.35f } } },
        { "Dark 70s",      { { "mode", 2 }, { "color", 2 }, { "size", 0.65f }, { "decay", 3.0f }, { "preDelay", 25 }, { "diffusion", 0.8f }, { "early", 0.3f },
                             { "lowCut", 100 }, { "highCut", 6000 }, { "lowMult", 1.3f }, { "highMult", 0.35f }, { "modAmount", 0.55f }, { "mix", 0.3f } } },
    };

    return points;
}

void ReverbProcessor::applyStartingPoint (const StartingPoint& point)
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

float ReverbProcessor::saturate (Drive type, float sample, float amount)
{
    // Dentro fino a +19 dB; fuori si toglie quasi tutto: i suoni piccoli salgono appena (al massimo 5 dB), le punte
    // si schiacciano
    const auto push = 1.0f + amount * 9.0f;
    const auto back = std::pow (push, 0.75f);
    const auto x = push * sample;

    switch (type)
    {
        case Drive::tape:
            return std::tanh (x) / back;

        case Drive::tube:
        {
            // Spostata: armoniche pari, come una valvola (divisa per la sua pendenza)
            constexpr float bias = 0.35f;
            static const float slope = 1.0f - std::tanh (bias) * std::tanh (bias);
            return (std::tanh (x + bias) - std::tanh (bias)) / (slope * back);
        }

        case Drive::fuzz:
        {
            // Un ginocchio duro: fino a 1 quasi dritto, poi un muro (ruvido)
            const auto hard = 1.5f * x;
            return hard / std::pow (1.0f + std::pow (std::abs (hard), 4.0f), 0.25f) / (1.5f * back);
        }
    }

    return sample;
}

float ReverbProcessor::getHistory (History which, int index) const
{
    const auto at = (historyWrite.load (std::memory_order_acquire) + juce::jlimit (0, historySize - 1, index)) % historySize;
    return history[(size_t) which][(size_t) at].load (std::memory_order_relaxed);
}

float ReverbProcessor::preDelayMs() const
{
    if (preSync->load() < 0.5f)
        return preDelay->load();

    const auto beats = noteBeats[(size_t) juce::jlimit (0, 6, (int) preNote->load())];
    return (float) (beats * 60000.0 / std::max (20.0, songBpm.load()));
}

//==============================================================================

void ReverbProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    const auto samples = [sampleRate] (double seconds) { return (int) std::ceil (seconds * sampleRate); };

    // Tutta la memoria qui: nel thread audio solo numeri
    for (auto& line : preDelayLines)
        line.allocate (samples (2.2));

    for (auto& line : earlyLines)
        line.allocate (samples (0.35));

    for (auto& side : inputDiffusers)
        for (auto& allpass : side)
            allpass.delay.allocate (samples (0.03));

    for (auto& side : bloomDiffusers)
        for (auto& allpass : side)
            allpass.delay.allocate (samples (0.26));

    for (auto& line : lines)
    {
        line.delay.allocate (samples (0.42));
        line.diffuser.delay.allocate (samples (0.05));
    }

    shimmerLine.allocate (samples (0.2));
    taps.reserve (32);

    smoothPreDelay.reset (sampleRate, 0.15);
    smoothDrive.reset (sampleRate, 0.03);
    smoothSize.reset (sampleRate, 0.4); // la stanza che cambia misura scivola, come un nastro
    smoothFreeze.reset (sampleRate, 0.08);

    for (auto* smoothed : { &smoothMix, &smoothWidth, &smoothEarly, &smoothOutput })
        smoothed->reset (sampleRate, 0.05);

    currentMode = -1;
    reset();
}

void ReverbProcessor::reset()
{
    configureMode ((Mode) juce::jlimit (0, numModes - 1, (int) mode->load()));
    pendingMode = -1;
    fade = 1.0f;
    currentLowCut = currentHighCut = -1.0f;

    for (auto& states : inputStates)
        for (auto& state : states)
            state.reset();

    smoothPreDelay.setCurrentAndTargetValue (preDelayMs() * 0.001f * (float) currentSampleRate);
    smoothSize.setCurrentAndTargetValue (size->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothWidth.setCurrentAndTargetValue (width->load());
    smoothEarly.setCurrentAndTargetValue (early->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothFreeze.setCurrentAndTargetValue (freeze->load() > 0.5f ? 1.0f : 0.0f);
    smoothDrive.setCurrentAndTargetValue (driveOn->load() > 0.5f ? driveAmount->load() : 0.0f);
    dcIn = {};
    dcOut = {};
    duckEnvelope = 0.0f;
    duckGain = gateGain = 1.0f;
    gateHoldLeft = 0;
    historyCount = 0;
    historyPeak = {};

    for (auto& line : history)
        for (auto& value : line)
            value.store (-100.0f);

    for (auto& level : levels)
        level.store (0.0f);

    tailLevel.store (0.0f);
}

// Il modo nuovo: le sue misure, tutto a zero
void ReverbProcessor::configureMode (Mode which)
{
    const auto& shape = shapeOf (which);
    const auto rate = (float) currentSampleRate;
    const auto toSamples = [rate] (float ms) { return std::max (2, (int) std::round (ms * 0.001f * rate)); };
    const auto middle = 0.5f * (shape.sizeLow + shape.sizeHigh);
    currentMode = (int) which;

    // Le linee: da la più corta alla più lunga a passi uguali (in proporzione), un poco spostate, ognuna lunga un
    // numero primo di campioni diverso dalle altre: le risonanze non cadono mai insieme
    const auto isPrime = [] (int value)
    {
        if (value < 2)
            return false;

        for (int d = 2; d * d <= value; ++d)
            if (value % d == 0)
                return false;

        return true;
    };

    std::vector<int> used;

    for (int i = 0; i < numLines; ++i)
    {
        const auto ms = shape.shortestMs * std::pow (shape.longestMs / shape.shortestMs, (float) i / (float) (numLines - 1))
                      * (1.0f + 0.035f * std::sin ((float) i * 2.39996f));
        auto length = std::max (3, (int) std::round (ms * 0.001f * rate));

        while (! isPrime (length) || std::find (used.begin(), used.end(), length) != used.end())
            ++length;

        used.push_back (length);
        baseLengths[(size_t) i] = (float) length;
    }

    for (int i = 0; i < numLines; ++i)
    {
        auto& line = lines[(size_t) i];
        line.diffuser.length = std::max (2, (int) std::round (baseLengths[(size_t) i] * 0.15f * middle));
        line.delay.clear();
        line.diffuser.delay.clear();
        line.lowShelf.z = line.highShelf.z = line.colorState = 0.0f;

        // Il movimento: ogni linea al suo passo (sparsi, mai multipli), con un secondo movimento più lento sopra.
        // Tutte della stessa quantità: le lunghe non stonano più delle corte
        const auto golden = (float) i * 0.618034f - std::floor ((float) i * 0.618034f);
        line.lfoPhase = golden;
        line.lfoPhase2 = (float) i * 0.381966f - std::floor ((float) i * 0.381966f);
        line.lfoSpeed = 0.55f + 0.9f * golden;
    }

    for (int side = 0; side < 2; ++side)
    {
        const auto spread = side == 0 ? 1.0f : 1.07f; // destra un po' diversa: lo stereo nasce qui
        auto& diffusers = inputDiffusers[(size_t) side];

        for (size_t i = 0; i < diffusers.size(); ++i)
        {
            diffusers[i].length = toSamples (shape.diffusersMs[i] * spread);
            diffusers[i].delay.clear();
        }

        static constexpr std::array<float, 6> bloomMs { 41.0f, 59.0f, 73.0f, 97.0f, 113.0f, 139.0f };
        auto& blooms = bloomDiffusers[(size_t) side];

        for (size_t i = 0; i < blooms.size(); ++i)
        {
            blooms[i].length = toSamples (bloomMs[i] * spread * middle);
            blooms[i].gain = 0.68f;
            blooms[i].delay.clear();
        }

        preDelayLines[(size_t) side].clear();
        earlyLines[(size_t) side].clear();
    }

    // Le prime riflessioni: sempre le stesse per ogni modo (un generatore di numeri con il seme del modo),
    // sempre più fitte e più deboli
    taps.clear();
    juce::Random random ((juce::int64) (which == Mode::plate ? 7 : 1000 + (int) which));
    const auto count = shape.earlyCount;

    for (int k = 0; k < count; ++k)
    {
        const auto position = std::pow ((float) (k + 1) / (float) count, 1.4f);
        const auto ms = shape.earlySpanMs * middle * position * (0.9f + 0.2f * random.nextFloat());
        Tap tap;
        tap.left = toSamples (ms + 0.3f);
        tap.right = toSamples (ms * (1.04f + 0.06f * random.nextFloat()) + 0.3f);
        tap.gain = std::exp (-2.2f * (float) k / (float) count) * ((k & 1) != 0 ? -0.8f : 1.0f) * 1.6f / std::sqrt ((float) count);
        taps.push_back (tap);
    }

    earlySoften = {};
    shimmerLine.clear();
    shimmerPhase = shimmerSoften = 0.0f;
    maxModulation = shape.modulationMs * 0.001f * rate;
}

// I guadagni delle linee: in Decay secondi il suono scende di 60 dB (i bassi in Decay × Low ×, gli acuti in
// Decay × High ×). La lunghezza del giro conta: una linea lunga perde di più a ogni giro
void ReverbProcessor::updateLoop (float decaySeconds, float sizeScale)
{
    const auto& shape = shapeOf ((Mode) currentMode);
    const auto rate = (float) currentSampleRate;
    const auto lowTime = decaySeconds * lowMult->load(), highTime = decaySeconds * highMult->load();
    const auto lowK = std::tan (pi * std::min (lowFreq->load(), rate * 0.45f) / rate);
    const auto highK = std::tan (pi * std::min (highFreq->load(), rate * 0.45f) / rate);
    const auto loopGain = [rate] (float samples, float seconds) { return std::min (0.9999f, std::pow (10.0f, -3.0f * samples / (seconds * rate))); };

    for (int i = 0; i < numLines; ++i)
    {
        auto& line = lines[(size_t) i];
        const auto samples = baseLengths[(size_t) i] * sizeScale + (float) line.diffuser.length;
        const auto middle = loopGain (samples, decaySeconds);
        const auto lowRatio = loopGain (samples, lowTime) / middle;
        const auto highRatio = loopGain (samples, highTime) / middle;
        line.gain = middle;
        line.diffuser.gain = shape.loopDiffusion * diffusion->load();

        // Shelf a un polo: i bassi lontano dal punto di passaggio hanno il loro guadagno, gli acuti il loro
        line.lowShelf.b0 = (1.0f + lowRatio * lowK) / (1.0f + lowK);
        line.lowShelf.b1 = (lowRatio * lowK - 1.0f) / (1.0f + lowK);
        line.lowShelf.a1 = (lowK - 1.0f) / (1.0f + lowK);
        line.highShelf.b0 = (highRatio + highK) / (1.0f + highK);
        line.highShelf.b1 = (highK - highRatio) / (1.0f + highK);
        line.highShelf.a1 = (highK - 1.0f) / (1.0f + highK);
    }
}

void ReverbProcessor::updateFilters()
{
    const auto low = lowCut->load(), high = highCut->load();

    if (std::abs (low - currentLowCut) > 0.01f || std::abs (high - currentHighCut) > 0.01f)
    {
        inputFilters[0] = EqFilters::highPass (currentSampleRate, low, 0.71);
        inputFilters[1] = EqFilters::lowPass (currentSampleRate, high, 0.71);
        currentLowCut = low;
        currentHighCut = high;
    }

    // Il colore: quanto è scuro il giro, quanto si muove, la grana
    const auto which = (Color) juce::jlimit (0, 2, (int) color->load());
    const auto colorHz = which == Color::now ? 0.0f : (which == Color::eighties ? 9500.0f : 6000.0f);
    colorCoefficient = colorHz > 0.0f ? 1.0f - std::exp (-2.0f * pi * colorHz / (float) currentSampleRate) : 1.0f;
    modulationScale = which == Color::now ? 1.0f : (which == Color::eighties ? 1.4f : 2.2f);
    grain = which == Color::eighties;
}

//==============================================================================

void ReverbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm())
                songBpm.store (*bpm);

    // Cambiare modo: la coda sfuma, poi si rifà tutto (all'inizio di un blocco)
    const auto wantedMode = juce::jlimit (0, numModes - 1, (int) mode->load());

    if (wantedMode != currentMode)
        pendingMode = wantedMode;

    if (pendingMode >= 0 && fade <= 0.0f)
    {
        configureMode ((Mode) pendingMode);
        pendingMode = -1;
    }

    updateFilters();
    const auto& shape = shapeOf ((Mode) currentMode);
    const auto rate = (float) currentSampleRate;

    smoothPreDelay.setTargetValue (juce::jlimit (0.0f, rate * 2.1f, preDelayMs() * 0.001f * rate));
    smoothSize.setTargetValue (size->load());
    smoothMix.setTargetValue (mix->load());
    smoothWidth.setTargetValue (width->load());
    smoothEarly.setTargetValue (early->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothFreeze.setTargetValue (freeze->load() > 0.5f ? 1.0f : 0.0f);
    smoothDrive.setTargetValue (driveOn->load() > 0.5f ? 1.0f : 0.0f);

    // Il cassetto
    const auto driveKind = (Drive) juce::jlimit (0, 2, (int) driveType->load());
    const auto drive = driveAmount->load();
    const auto driveAfter = drivePost->load() > 0.5f;
    const auto ducking = duckOn->load() > 0.5f;
    const auto duckDb = duckAmount->load();
    const auto duckAttack = 1.0f - std::exp (-1.0f / (0.005f * rate));
    const auto duckLetGo = std::exp (-1.0f / (duckRelease->load() * 0.001f * rate));
    const auto duckSmoothing = 1.0f - std::exp (-1.0f / (0.01f * rate));
    const auto gating = gateOn->load() > 0.5f;
    const auto gateLevel = juce::Decibels::decibelsToGain (gateThreshold->load());
    const auto holdSamples = (int) (gateHold->load() * 0.001f * rate);
    const auto gateOpening = 1.0f - std::exp (-1.0f / (0.001f * rate)), gateClosing = 1.0f - std::exp (-1.0f / (0.04f * rate));
    const auto historyStep = std::max (1, (int) (rate / 60.0f));

    const auto decaySeconds = decay->load();
    const auto modulation = modAmount->load() * maxModulation * modulationScale;
    const auto lfoStep = modRate->load() / rate;
    const auto diffusionAmount = diffusion->load();
    const auto fadeStep = 1.0f / (0.02f * rate);
    const auto shimmerWindow = 0.08f * rate;
    const auto shimmerSoftening = 1.0f - std::exp (-2.0f * pi * 7000.0f / rate);
    const auto earlySoftening = 1.0f - std::exp (-2.0f * pi * 9000.0f / rate);
    const auto norm = 1.0f / std::sqrt ((float) numLines);

    for (int side = 0; side < 2; ++side)
        for (auto& allpass : inputDiffusers[(size_t) side])
            allpass.gain = (&allpass - inputDiffusers[(size_t) side].data() < 2 ? 0.75f : 0.625f) * shape.diffusionGain / 0.75f * diffusionAmount;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    auto peakLeft = 0.0f, peakRight = 0.0f;
    auto wetPower = 0.0f;
    auto sizeScale = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        // Ogni 32 campioni si rifanno i guadagni delle linee (la misura scivola piano)
        const auto sizeNow = smoothSize.getNextValue();

        if ((i & 31) == 0)
        {
            sizeScale = shape.sizeLow + (shape.sizeHigh - shape.sizeLow) * sizeNow;
            updateLoop (decaySeconds, sizeScale);
        }

        const auto frozen = smoothFreeze.getNextValue();
        const auto feed = 1.0f - frozen;
        const auto driveFade = smoothDrive.getNextValue();
        const auto heard = std::max (std::abs (left[i]), std::abs (right[i])); // quello che entra: Duck e Gate lo ascoltano

        // Davanti: Low cut, High cut, (80s) un po' di grana, Pre-delay
        std::array<float, 2> input { left[i], right[i] };

        for (size_t side = 0; side < 2; ++side)
        {
            auto value = inputStates[0][side].process (inputFilters[0], input[side]);
            value = inputStates[1][side].process (inputFilters[1], value);

            if (grain)
                value = std::round (value * 2048.0f) / 2048.0f;

            if (driveFade > 0.0f && ! driveAfter)
                value += driveFade * (saturate (driveKind, value, drive) - value);

            preDelayLines[side].push (value);
        }

        const auto preSamples = smoothPreDelay.getNextValue();
        std::array<float, 2> delayed { preDelayLines[0].linear (preSamples + 1.0f), preDelayLines[1].linear (preSamples + 1.0f) };

        // Le prime riflessioni
        earlyLines[0].push (delayed[0]);
        earlyLines[1].push (delayed[1]);
        std::array<float, 2> reflections {};

        for (const auto& tap : taps)
        {
            reflections[0] += tap.gain * earlyLines[0].at (tap.left);
            reflections[1] += tap.gain * earlyLines[1].at (tap.right);
        }

        for (size_t side = 0; side < 2; ++side)
        {
            earlySoften[side] += earlySoftening * (reflections[side] - earlySoften[side]);
            reflections[side] = earlySoften[side] * feed;
        }

        // La diffusione (e in Bloom le onde lunghe)
        std::array<float, 2> diffused {};

        for (size_t side = 0; side < 2; ++side)
        {
            auto value = delayed[side] * feed;

            for (auto& allpass : inputDiffusers[side])
                value = allpass.process (value);

            if (shape.bloom)
                for (auto& allpass : bloomDiffusers[side])
                    value = allpass.process (value);

            diffused[side] = value;
        }

        // La rete: si legge ogni linea (che si muove un poco), si spegne, si mescola fra tutte e si riscrive
        std::array<float, numLines> outs {}, back {};

        for (int n = 0; n < numLines; ++n)
        {
            auto& line = lines[(size_t) n];
            line.lfoPhase += lfoStep * line.lfoSpeed;
            line.lfoPhase -= std::floor (line.lfoPhase);
            line.lfoPhase2 += lfoStep * line.lfoSpeed * 0.37f;
            line.lfoPhase2 -= std::floor (line.lfoPhase2);
            const auto wave = (std::sin (2.0f * pi * line.lfoPhase) + 0.6f * std::sin (2.0f * pi * line.lfoPhase2)) / 1.6f;
            const auto length = baseLengths[(size_t) n] * sizeScale + modulation * (1.0f + wave) + 2.0f;
            const auto read = line.diffuser.process (line.delay.cubic (length));
            outs[(size_t) n] = read;

            auto damped = line.highShelf.process (line.lowShelf.process (read)) * line.gain;
            line.colorState += colorCoefficient * (damped - line.colorState);
            damped = line.colorState;
            back[(size_t) n] = damped + frozen * (read - damped); // Freeze: niente perdite, la coda resta
        }

        // Il mescolamento (Hadamard: ogni linea dà a tutte, l'energia resta la stessa)
        for (int half = 1; half < numLines; half *= 2)
            for (int start = 0; start < numLines; start += half * 2)
                for (int j = start; j < start + half; ++j)
                {
                    const auto a = back[(size_t) j], b = back[(size_t) (j + half)];
                    back[(size_t) j] = a + b;
                    back[(size_t) (j + half)] = a - b;
                }

        // Shimmer: l'ottava sopra (due letture che corrono al doppio della velocità, a turno)
        auto pitched = 0.0f;

        if (shape.shimmer > 0.0f)
        {
            auto sum = 0.0f;

            for (auto value : outs)
                sum += value;

            shimmerLine.push (sum * norm);
            shimmerPhase += 1.0f / shimmerWindow;
            shimmerPhase -= std::floor (shimmerPhase);
            const auto second = shimmerPhase + 0.5f - std::floor (shimmerPhase + 0.5f);
            const auto weight = std::sin (pi * shimmerPhase);
            pitched = shimmerLine.linear (2.0f + shimmerWindow * (1.0f - shimmerPhase)) * weight * weight
                    + shimmerLine.linear (2.0f + shimmerWindow * (1.0f - second)) * (1.0f - weight * weight);
            shimmerSoften += shimmerSoftening * (pitched - shimmerSoften);
            pitched = shimmerSoften;
        }

        for (int n = 0; n < numLines; ++n)
        {
            auto value = back[(size_t) n] * norm;

            if (shape.shimmer > 0.0f)
                value = value * (1.0f - shape.shimmer) + shape.shimmer * pitched * ((n & 1) != 0 ? -1.0f : 1.0f);

            // Il suono nuovo entra: la sinistra nelle linee pari, la destra nelle dispari
            value += diffused[(size_t) (n & 1)] * ((n & 2) != 0 ? -0.5f : 0.5f);

            // Sicurezza: mai oltre (con il Freeze e lo Shimmer insieme, per esempio)
            lines[(size_t) n].delay.push (juce::jlimit (-4.0f, 4.0f, value));
        }

        // Quello che esce: due somme diverse delle linee (sinistra e destra non uguali: lo stereo largo)
        auto lateLeft = 0.0f, lateRight = 0.0f;

        for (int n = 0; n < numLines; ++n)
        {
            lateLeft += outs[(size_t) n] * ((n & 1) != 0 ? -1.0f : 1.0f);
            lateRight += outs[(size_t) n] * ((n & 2) != 0 ? -1.0f : 1.0f);
        }

        const auto earlyAmount = smoothEarly.getNextValue();
        auto wetLeft = (lateLeft * norm + reflections[0] * earlyAmount) * shape.level;
        auto wetRight = (lateRight * norm + reflections[1] * earlyAmount) * shape.level;

        // Width: quanto è largo il riverbero (0 % = in mezzo, 150 % = più largo dei lati)
        const auto mid = 0.5f * (wetLeft + wetRight);
        const auto sideAmount = 0.5f * (wetLeft - wetRight) * smoothWidth.getNextValue();
        fade = pendingMode >= 0 ? std::max (0.0f, fade - fadeStep) : std::min (1.0f, fade + fadeStep);
        wetLeft = (mid + sideAmount) * fade;
        wetRight = (mid - sideAmount) * fade;

        if (driveFade > 0.0f && driveAfter)
        {
            wetLeft += driveFade * (saturate (driveKind, wetLeft, drive) - wetLeft);
            wetRight += driveFade * (saturate (driveKind, wetRight, drive) - wetRight);
        }

        // Via lo spostamento che la valvola lascia (e qualunque cosa sotto i 4 Hz)
        std::array<float, 2> wet { wetLeft, wetRight };

        for (size_t side = 0; side < 2; ++side)
        {
            const auto value = wet[side];
            wet[side] = value - dcIn[side] + 0.9995f * dcOut[side];
            dcIn[side] = value;
            dcOut[side] = wet[side];
        }

        const auto untouched = std::max (std::abs (wet[0]), std::abs (wet[1]));

        // Duck: quanto suona quello che entra; da -45 dB in su la coda scende, del tutto (Amount) da -15 dB
        duckEnvelope = heard > duckEnvelope ? duckEnvelope + duckAttack * (heard - duckEnvelope) : duckEnvelope * duckLetGo;
        const auto pressure = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (duckEnvelope, -100.0f) + 45.0f) / 30.0f);
        duckGain += duckSmoothing * ((ducking ? juce::Decibels::decibelsToGain (-duckDb * pressure) : 1.0f) - duckGain);

        // Gate: aperto quando quello che entra supera la soglia, ancora per Hold, poi si chiude in fretta
        auto open = true;

        if (gating)
        {
            if (heard > gateLevel)
                gateHoldLeft = holdSamples;
            else if (gateHoldLeft > 0)
                --gateHoldLeft;
            else
                open = false;
        }

        gateGain += (open ? gateOpening : gateClosing) * ((open ? 1.0f : 0.0f) - gateGain);
        wetLeft = wet[0] * duckGain * gateGain;
        wetRight = wet[1] * duckGain * gateGain;
        wetPower += wetLeft * wetLeft + wetRight * wetRight;

        // La storia per il pannello: 60 punti al secondo
        historyPeak[0] = std::max ({ historyPeak[0], std::abs (wetLeft), std::abs (wetRight) });
        historyPeak[1] = std::max (historyPeak[1], untouched);
        historyPeak[2] = std::max (historyPeak[2], heard);

        if (++historyCount >= historyStep)
        {
            const auto at = historyWrite.load (std::memory_order_relaxed);

            for (size_t which = 0; which < 3; ++which)
            {
                history[which][(size_t) at].store (juce::Decibels::gainToDecibels (historyPeak[which], -100.0f), std::memory_order_relaxed);
                historyPeak[which] = 0.0f;
            }

            historyWrite.store ((at + 1) % historySize, std::memory_order_release);
            historyCount = 0;
        }

        // Mix: fino a metà il suono originale resta pieno, da metà in su lascia posto al riverbero
        const auto amount = smoothMix.getNextValue();
        const auto dryGain = std::min (1.0f, 2.0f * (1.0f - amount)), wetGain = std::min (1.0f, 2.0f * amount);
        const auto gain = smoothOutput.getNextValue();
        left[i] = (left[i] * dryGain + wetLeft * wetGain) * gain;
        right[i] = (right[i] * dryGain + wetRight * wetGain) * gain;
        peakLeft = std::max (peakLeft, std::abs (left[i]));
        peakRight = std::max (peakRight, std::abs (right[i]));
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));
    tailLevel.store (std::max (std::sqrt (wetPower / (2.0f * (float) numSamples)) * 4.0f, tailLevel.load() * fall));
}

juce::AudioProcessorEditor* ReverbProcessor::createEditor()
{
    return new ReverbEditor (*this);
}
