#include "PitchProcessor.h"
#include "PitchEditor.h"

namespace
{
    using Module = PitchProcessor::Module;
    using Wave = PitchProcessor::Wave;

    constexpr auto sourceProperty = "keySource"; // il canale che modula il Ring Mod, nello stato: "track:5"
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String hertz (float value)
    {
        const auto size = std::abs (value);
        return size >= 1000.0f ? juce::String (value / 1000.0f, 2) + " kHz"
             : size >= 100.0f  ? juce::String (juce::roundToInt (value)) + " Hz"
                               : juce::String (value, 1) + " Hz";
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    // I salti dell'oscillatore senza le frequenze "sbagliate" (polyBLEP)
    float blep (double t, double dt) noexcept
    {
        if (t < dt)
        {
            t /= dt;
            return (float) (t + t - t * t - 1.0);
        }

        if (t > 1.0 - dt)
        {
            t = (t - 1.0) / dt;
            return (float) (t * t + t + t + 1.0);
        }

        return 0.0f;
    }

    // La protezione: sotto -1 dB niente, sopra si arrotonda fino a 0 dB (mai oltre)
    float protect (float value, bool& held) noexcept
    {
        constexpr float knee = 0.89f, room = 1.0f - knee;
        const auto size = std::abs (value);

        if (size <= knee)
            return value;

        held = true;
        return std::copysign (knee + room * std::tanh ((size - knee) / room), value);
    }
}

PitchProcessor::PitchProcessor()
    : SolEffect ("Pitch", createLayout (this))
{
    const auto get = [this] (const juce::String& id) { return parameters.getRawParameterValue (id); };

    for (int i = 0; i < numModules; ++i)
        moduleOn[(size_t) i] = get (onId ((Module) i));

    routing = get ("routing");
    order = get ("order");
    semitones = get ("pitch");
    cents = get ("cents");
    formant = get ("formant");
    keepFormants = get ("keepFormants");
    pitchMode = get ("pitchMode");
    quality = get ("quality");
    pitchMix = get ("pitchMix");
    range = get ("range");
    shift = get ("shift");
    direction = get ("direction");
    shiftFine = get ("shiftFine");
    shiftStereo = get ("shiftStereo");
    feedback = get ("feedback");
    shiftMix = get ("shiftMix");
    ringFrequency = get ("ringFrequency");
    wave = get ("wave");
    source = get ("source");
    sync = get ("sync");
    syncNote = get ("syncNote");
    depth = get ("depth");
    balance = get ("balance");
    spread = get ("spread");
    lfoRate = get ("lfoRate");
    lfoAmount = get ("lfoAmount");
    ringMix = get ("ringMix");
    mix = get ("mix");
    output = get ("output");
}

juce::String PitchProcessor::moduleName (Module which)
{
    static const std::array<const char*, numModules> names { "Pitch", "Freq Shift", "Ring Mod" };
    return names[(size_t) juce::jlimit (0, numModules - 1, (int) which)];
}

juce::String PitchProcessor::onId (Module which)
{
    static const std::array<const char*, numModules> ids { "pitchOn", "shiftOn", "ringOn" };
    return ids[(size_t) juce::jlimit (0, numModules - 1, (int) which)];
}

juce::String PitchProcessor::waveName (Wave which)
{
    static const std::array<const char*, numWaves> names { "Sine", "Triangle", "Square", "Saw" };
    return names[(size_t) juce::jlimit (0, numWaves - 1, (int) which)];
}

std::array<Module, PitchProcessor::numModules> PitchProcessor::orderOf (int which)
{
    static const std::array<std::array<Module, numModules>, numOrders> orders { {
        { Module::pitch, Module::shift, Module::ring }, { Module::pitch, Module::ring, Module::shift },
        { Module::shift, Module::pitch, Module::ring }, { Module::shift, Module::ring, Module::pitch },
        { Module::ring, Module::pitch, Module::shift }, { Module::ring, Module::shift, Module::pitch } } };
    return orders[(size_t) juce::jlimit (0, numOrders - 1, which)];
}

int PitchProcessor::orderFor (const std::array<Module, numModules>& modules)
{
    for (int i = 0; i < numOrders; ++i)
        if (orderOf (i) == modules)
            return i;

    return 0;
}

juce::String PitchProcessor::orderName (int which)
{
    const auto modules = orderOf (which);
    return moduleName (modules[0]) + " > " + moduleName (modules[1]) + " > " + moduleName (modules[2]);
}

float PitchProcessor::rangeHz (int which)
{
    static const std::array<float, numRanges> ranges { 50.0f, 500.0f, 5000.0f };
    return ranges[(size_t) juce::jlimit (0, numRanges - 1, which)];
}

juce::String PitchProcessor::noteName (int which)
{
    static const std::array<const char*, numNotes> names { "1/1", "1/2", "1/2 T", "1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" };
    return names[(size_t) juce::jlimit (0, numNotes - 1, which)];
}

double PitchProcessor::noteBeats (int which)
{
    static const std::array<double, numNotes> beats { 4.0, 2.0, 4.0 / 3.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return beats[(size_t) juce::jlimit (0, numNotes - 1, which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout PitchProcessor::createLayout (PitchProcessor* owner)
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray orders, waves, notes;

    for (int i = 0; i < numOrders; ++i)
        orders.add (orderName (i));

    for (int i = 0; i < numWaves; ++i)
        waves.add (waveName ((Wave) i));

    for (int i = 0; i < numNotes; ++i)
        notes.add (noteName (i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };

    // I valori di Freq Shift in Hz dipendono dalla portata scelta (che si legge quando si scrive il testo)
    const auto rangeNow = [owner] { return owner != nullptr && owner->range != nullptr ? rangeHz ((int) owner->range->load()) : 500.0f; };

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("pitchOn", 1), "Pitch on", true),
                std::make_unique<AudioParameterBool> (ParameterID ("shiftOn", 1), "Freq Shift on", false),
                std::make_unique<AudioParameterBool> (ParameterID ("ringOn", 1), "Ring Mod on", false),
                std::make_unique<AudioParameterChoice> (ParameterID ("routing", 1), "Routing", StringArray { "Serial", "Parallel", "Custom" }, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("order", 1), "Order", orders, 0),

                std::make_unique<Float> (ParameterID ("pitch", 1), "Pitch", NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto steps = roundToInt (value);
                                             return (steps > 0 ? "+" : "") + String (steps) + " st";
                                         })),
                std::make_unique<Float> (ParameterID ("cents", 1), "Fine", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = roundToInt (value);
                                             return (amount > 0 ? "+" : "") + String (amount) + " ct";
                                         })),
                std::make_unique<Float> (ParameterID ("formant", 1), "Formant", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return (value > 0.05f ? "+" : "") + String (value, 1) + " st";
                                         })),
                std::make_unique<AudioParameterBool> (ParameterID ("keepFormants", 1), "Keep formants", true),
                std::make_unique<AudioParameterChoice> (ParameterID ("pitchMode", 1), "Pitch mode", StringArray { "Poly", "Mono" }, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("quality", 1), "Quality", StringArray { "Eco", "Standard", "High", "Ultra" }, 1),
                unit ("pitchMix", "Pitch mix", 1.0f),

                std::make_unique<AudioParameterChoice> (ParameterID ("range", 1), "Range", StringArray { "50 Hz", "500 Hz", "5000 Hz" }, 1),
                std::make_unique<Float> (ParameterID ("shift", 1), "Shift", NormalisableRange<float> (0.0f, 1.0f), 0.2f,
                                         Attributes().withStringFromValueFunction ([rangeNow] (float value, int) { return hertz (value * rangeNow()); })),
                std::make_unique<AudioParameterChoice> (ParameterID ("direction", 1), "Direction", StringArray { "Up", "Down" }, 0),
                std::make_unique<Float> (ParameterID ("shiftFine", 1), "Shift fine", NormalisableRange<float> (-10.0f, 10.0f, 0.01f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.005f ? "+" : "") + String (value, 2) + " Hz"; })),
                std::make_unique<Float> (ParameterID ("shiftStereo", 1), "Shift stereo", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([rangeNow] (float value, int)
                                         {
                                             const auto hz = value * rangeNow() * 0.2f;
                                             return std::abs (hz) < 0.05f ? String ("0 Hz") : (hz > 0.0f ? "+" : "") + hertz (hz);
                                         })),
                std::make_unique<Float> (ParameterID ("feedback", 1), "Feedback", NormalisableRange<float> (0.0f, 0.95f), 0.0f, pc),
                unit ("shiftMix", "Freq Shift mix", 1.0f),

                std::make_unique<Float> (ParameterID ("ringFrequency", 1), "Ring frequency", logRange (1.0f, 20000.0f), 440.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return hertz (value); })),
                std::make_unique<AudioParameterChoice> (ParameterID ("wave", 1), "Wave", waves, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("source", 1), "Source", StringArray { "Oscillator", "Key" }, 0),
                std::make_unique<AudioParameterBool> (ParameterID ("sync", 1), "Sync", false),
                std::make_unique<AudioParameterChoice> (ParameterID ("syncNote", 1), "Sync note", notes, 5),
                unit ("depth", "Depth", 1.0f),
                std::make_unique<Float> (ParameterID ("balance", 1), "Balance", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = roundToInt (std::abs (value) * 100.0f);
                                             return amount == 0 ? String ("Both") : (value < 0.0f ? "Low " : "High ") + String (amount);
                                         })),
                std::make_unique<Float> (ParameterID ("spread", 1), "Spread", NormalisableRange<float> (0.0f, 180.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + String::fromUTF8 ("\xc2\xb0"); })),
                std::make_unique<Float> (ParameterID ("lfoRate", 1), "LFO rate", logRange (0.05f, 20.0f), 1.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 1.0f ? 2 : 1) + " Hz"; })),
                unit ("lfoAmount", "LFO amount", 0.0f),
                unit ("ringMix", "Ring Mod mix", 1.0f),

                unit ("mix", "Mix", 1.0f),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    return layout;
}

//==============================================================================

const std::vector<PitchProcessor::StartingPoint>& PitchProcessor::startingPoints()
{
    // Ogni punto parte da tutto spento e al centro, poi cambia quello che serve
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "pitchOn", 0.0f }, { "shiftOn", 0.0f }, { "ringOn", 0.0f }, { "routing", 0.0f }, { "order", 0.0f },
            { "pitch", 0.0f }, { "cents", 0.0f }, { "formant", 0.0f }, { "keepFormants", 1.0f }, { "pitchMode", 0.0f }, { "quality", 1.0f }, { "pitchMix", 1.0f },
            { "range", 1.0f }, { "shift", 0.2f }, { "direction", 0.0f }, { "shiftFine", 0.0f }, { "shiftStereo", 0.0f }, { "feedback", 0.0f }, { "shiftMix", 1.0f },
            { "ringFrequency", 440.0f }, { "wave", 0.0f }, { "source", 0.0f }, { "sync", 0.0f }, { "syncNote", 5.0f }, { "depth", 1.0f }, { "balance", 0.0f },
            { "spread", 0.0f }, { "lfoRate", 1.0f }, { "lfoAmount", 0.0f }, { "ringMix", 1.0f }, { "mix", 1.0f }, { "output", 0.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Octave Up Vocal", { { "pitchOn", 1 }, { "pitch", 12 }, { "pitchMode", 1 } }),
        point ("Deep Voice", { { "pitchOn", 1 }, { "pitch", -5 }, { "formant", -3 }, { "pitchMode", 1 } }),
        point ("Fifth Harmony", { { "pitchOn", 1 }, { "pitch", 7 }, { "pitchMix", 0.5f } }),
        point ("Octave Down Bass", { { "pitchOn", 1 }, { "pitch", -12 }, { "pitchMode", 1 }, { "keepFormants", 0 }, { "pitchMix", 0.5f } }),
        point ("Chipmunk", { { "pitchOn", 1 }, { "pitch", 7 }, { "keepFormants", 0 }, { "formant", 2 } }),
        point ("Wide Detune", { { "shiftOn", 1 }, { "range", 0 }, { "shift", 0.0f }, { "shiftFine", 1.5f }, { "shiftStereo", 0.1f }, { "shiftMix", 0.5f } }),
        point ("Alien Voice", { { "shiftOn", 1 }, { "range", 1 }, { "shift", 0.5f } }),
        point ("Metallic Pad", { { "shiftOn", 1 }, { "range", 1 }, { "shift", 0.3f }, { "direction", 1 }, { "shiftStereo", 0.3f }, { "feedback", 0.4f },
                                 { "shiftMix", 0.7f } }),
        point ("Barber Pole", { { "shiftOn", 1 }, { "range", 0 }, { "shift", 0.2f }, { "feedback", 0.7f }, { "shiftMix", 0.6f } }),
        point ("Robot Voice", { { "ringOn", 1 }, { "ringFrequency", 50.0f } }),
        point ("Bell Tones", { { "ringOn", 1 }, { "ringFrequency", 830.0f }, { "balance", 0.5f }, { "spread", 30.0f }, { "ringMix", 0.7f } }),
        point ("Tremolo Ring", { { "ringOn", 1 }, { "sync", 1 }, { "syncNote", 5 }, { "depth", 0.7f } }),
        point ("Aggressive Bass", { { "pitchOn", 1 }, { "ringOn", 1 }, { "routing", 1 }, { "pitch", -12 }, { "ringFrequency", 110.0f }, { "wave", 2 },
                                    { "depth", 0.8f } }),
    };

    return points;
}

void PitchProcessor::applyStartingPoint (const StartingPoint& point)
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

//==============================================================================

float PitchProcessor::pitchRatio() const
{
    return std::pow (2.0f, (semitones->load() + cents->load() / 100.0f) / 12.0f);
}

float PitchProcessor::shiftHz (int channel) const
{
    const auto span = rangeHz ((int) range->load());
    const auto amount = (shift->load() * span + shiftFine->load()) * (direction->load() > 0.5f ? -1.0f : 1.0f);
    const auto apart = shiftStereo->load() * span * 0.2f;
    return amount + (channel == 0 ? -0.5f : 0.5f) * apart;
}

std::array<Module, PitchProcessor::numModules> PitchProcessor::chain() const
{
    return (int) routing->load() == (int) Routing::custom ? orderOf ((int) order->load()) : orderOf (0);
}

void PitchProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);
    shifter.prepare (sampleRate, maxBlock);
    shifter.configure ((PitchShifter::Mode) (int) pitchMode->load(), (int) quality->load());

    const auto longest = std::max (PitchShifter::latencyFor (PitchShifter::Mode::mono, 0, sampleRate),
                                   PitchShifter::latencyFor (PitchShifter::Mode::poly, PitchShifter::numQualities - 1, sampleRate));

    for (auto* lines : { &pitchDry, &globalDry })
        for (auto& line : *lines)
            line.allocate (longest + 1);

    for (auto& lines : align)
        for (auto& line : lines)
            line.allocate (longest + 1);

    feedbackDelay = std::max (1, (int) (0.01 * sampleRate));

    for (auto& line : feedbackLines)
        line.allocate (feedbackDelay + 1);

    for (auto* block : { &dryBlock, &pitchBlock, &scratch })
        block->setSize (2, maxBlock);

    for (auto& block : branches)
        block.setSize (2, maxBlock);

    for (auto* smoothed : { &smoothShiftLeft, &smoothShiftRight, &smoothRingHz })
        smoothed->reset (sampleRate, 0.03);

    for (auto* smoothed : { &smoothPitchMix, &smoothShiftMix, &smoothRingMix, &smoothMix, &smoothOutput })
        smoothed->reset (sampleRate, 0.05);

    setLatencySamples (moduleOn[(size_t) Module::pitch]->load() > 0.5f ? shifter.getLatency() : 0);
    reset();
}

void PitchProcessor::reset()
{
    shifter.reset();

    for (auto* lines : { &pitchDry, &globalDry, &feedbackLines })
        for (auto& line : *lines)
            line.clear();

    for (auto& lines : align)
        for (auto& line : lines)
            line.clear();

    for (auto* hilberts : { &shiftHilbert, &ringHilbert, &modulatorHilbert })
        for (auto& hilbert : *hilberts)
            hilbert.reset();

    shiftPhase = {};
    ringPhase = lfoPhase = 0.0;

    smoothShiftLeft.setCurrentAndTargetValue (shiftHz (0));
    smoothShiftRight.setCurrentAndTargetValue (shiftHz (1));
    smoothRingHz.setCurrentAndTargetValue (ringFrequency->load());
    smoothPitchMix.setCurrentAndTargetValue (pitchMix->load());
    smoothShiftMix.setCurrentAndTargetValue (shiftMix->load());
    smoothRingMix.setCurrentAndTargetValue (ringMix->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));

    for (auto* taps : { &inputTap, &outputTap })
        for (auto& value : *taps)
            value.store (0.0f);
}

//==============================================================================
// I tre moduli

void PitchProcessor::processPitch (float* left, float* right, int numSamples) noexcept
{
    const auto ratio = pitchRatio();
    const auto colour = std::pow (2.0f, formant->load() / 12.0f);
    const auto formantRatio = keepFormants->load() > 0.5f ? colour : ratio * colour;
    const auto delay = shifter.getLatency();

    // Il suono pulito del Mix aspetta quanto il Pitch
    for (int i = 0; i < numSamples; ++i)
    {
        pitchBlock.setSample (0, i, pitchDry[0].exchange (left[i], delay));
        pitchBlock.setSample (1, i, pitchDry[1].exchange (right[i], delay));
    }

    shifter.process (left, right, numSamples, ratio, formantRatio);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto wet = smoothPitchMix.getNextValue();
        left[i] = left[i] * wet + pitchBlock.getSample (0, i) * (1.0f - wet);
        right[i] = right[i] * wet + pitchBlock.getSample (1, i) * (1.0f - wet);
    }
}

void PitchProcessor::processShift (float* left, float* right, int numSamples) noexcept
{
    const auto amount = feedback->load();
    const std::array<float*, 2> data { left, right };
    auto held = false;

    for (int i = 0; i < numSamples; ++i)
    {
        const std::array<float, 2> hz { smoothShiftLeft.getNextValue(), smoothShiftRight.getNextValue() };
        const auto wet = smoothShiftMix.getNextValue();

        for (size_t c = 0; c < 2; ++c)
        {
            const auto x = data[c][i];

            // Il Feedback: quello che è uscito 10 ms fa rientra (e si sposta ancora); nel giro è arrotondato, mai oltre 1
            const auto back = feedbackLines[c].read (feedbackDelay - 1);
            const auto [inPhase, quadrature] = shiftHilbert[c].process (x + amount * back);
            shiftPhase[c] += hz[c] / currentSampleRate;
            shiftPhase[c] -= std::floor (shiftPhase[c]);
            const auto angle = twoPi * shiftPhase[c];
            const auto y = inPhase * (float) std::cos (angle) + quadrature * (float) std::sin (angle);

            if (std::abs (y) > 0.9f && amount > 0.0f)
                held = true;

            feedbackLines[c].push (std::tanh (y));
            data[c][i] = y * wet + x * (1.0f - wet);
        }
    }

    shiftHeld = shiftHeld || held;
}

float PitchProcessor::oscillator (Wave shape, double t, double dt) const noexcept
{
    switch (shape)
    {
        case Wave::sine:     return (float) std::sin (twoPi * t);
        case Wave::triangle: return (float) (1.0 - 4.0 * std::abs (t - 0.5));
        case Wave::square:   return (t < 0.5 ? 1.0f : -1.0f) + blep (t, dt) - blep (std::fmod (t + 0.5, 1.0), dt);
        case Wave::saw:      return (float) (2.0 * t - 1.0) - blep (t, dt);
    }

    return 0.0f;
}

void PitchProcessor::processRing (float* left, float* right, int numSamples, const float* keyLeft, const float* keyRight) noexcept
{
    const auto shape = (Wave) juce::jlimit (0, numWaves - 1, (int) wave->load());
    const auto amount = depth->load(), sides = balance->load();
    const auto offset = spread->load() / 360.0;
    const auto swing = lfoAmount->load();
    const auto synced = sync->load() > 0.5f;
    const auto fromKey = keyLeft != nullptr && keyRight != nullptr;
    const std::array<float*, 2> data { left, right };
    const std::array<const float*, 2> keys { keyLeft, keyRight };

    // Sync: la frequenza (e la fase, mentre il brano suona) vengono dal tempo
    auto bpm = 120.0, ppq = 0.0;
    auto playing = false;

    if (synced)
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
            {
                if (const auto songBpm = position->getBpm())
                    bpm = juce::jlimit (20.0, 999.0, *songBpm);

                if (const auto songPpq = position->getPpqPosition())
                    ppq = *songPpq;

                playing = position->getIsPlaying();
            }

    const auto beats = noteBeats ((int) syncNote->load());
    const auto beatsPerSample = bpm / 60.0 / currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto wet = smoothRingMix.getNextValue();
        auto hz = (double) smoothRingHz.getNextValue();
        lfoPhase += lfoRate->load() / currentSampleRate;
        lfoPhase -= std::floor (lfoPhase);

        if (synced)
        {
            hz = 1.0 / (beats / (bpm / 60.0));

            if (playing)
                ringPhase = std::fmod ((ppq + i * beatsPerSample) / beats, 1.0);
        }

        if (swing > 0.0f)
            hz *= std::pow (2.0, 2.0 * swing * std::sin (twoPi * lfoPhase));

        const auto step = hz / currentSampleRate;

        for (size_t c = 0; c < 2; ++c)
        {
            const auto x = data[c][i];
            auto t = ringPhase + (c == 1 ? offset : 0.0);
            t -= std::floor (t);
            const auto modulator = fromKey ? keys[c][i] : oscillator (shape, t, step);

            // Depth: da niente (il suono com'è) alla modulazione piena
            auto ringed = x * ((1.0f - amount) + amount * modulator);

            // Balance: con le due versioni sfasate di 90 gradi resta una banda sola (sotto o sopra)
            if (std::abs (sides) > 0.001f)
            {
                const auto [xI, xQ] = ringHilbert[c].process (x);
                const auto [mI, mQ] = modulatorHilbert[c].process (modulator);
                const auto real = (1.0f - amount) + amount * mI, imaginary = amount * mQ;
                const auto upper = xI * real - xQ * imaginary, lower = xI * real + xQ * imaginary;
                const auto single = sides > 0.0f ? upper : lower;
                ringed += (single - ringed) * std::abs (sides);
            }
            else
            {
                ringHilbert[c].process (x);
                modulatorHilbert[c].process (modulator);
            }

            data[c][i] = ringed * wet + x * (1.0f - wet);
        }

        if (! (synced && playing))
        {
            ringPhase += step;
            ringPhase -= std::floor (ringPhase);
        }
    }
}

//==============================================================================

void PitchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    std::array<bool, numModules> active {};

    for (int i = 0; i < numModules; ++i)
        active[(size_t) i] = moduleOn[(size_t) i]->load() > 0.5f;

    shifter.configure ((PitchShifter::Mode) (int) pitchMode->load(), (int) quality->load());
    const auto latency = active[(size_t) Module::pitch] ? shifter.getLatency() : 0;

    if (latency != getLatencySamples())
        setLatencySamples (latency);

    const auto fromKey = (int) source->load() == 1 && sourceKind.load() != (int) Sidechain::Kind::none && buffer.getNumChannels() >= 4;
    receivingKey.store (fromKey);

    smoothShiftLeft.setTargetValue (shiftHz (0));
    smoothShiftRight.setTargetValue (shiftHz (1));
    smoothRingHz.setTargetValue (ringFrequency->load());
    smoothPitchMix.setTargetValue (pitchMix->load());
    smoothShiftMix.setTargetValue (shiftMix->load());
    smoothRingMix.setTargetValue (ringMix->load());
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    const auto parallel = (int) routing->load() == (int) Routing::parallel;
    const auto modules = chain();
    auto tapAt = tapWrite.load (std::memory_order_relaxed);
    auto clipped = false;
    shiftHeld = false;

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const auto count = std::min (maxBlock, numSamples - start);
        auto* left = buffer.getWritePointer (0, start);
        auto* right = buffer.getWritePointer (1, start);
        const auto* keyLeft = fromKey ? buffer.getReadPointer (2, start) : nullptr;
        const auto* keyRight = fromKey ? buffer.getReadPointer (3, start) : nullptr;

        dryBlock.copyFrom (0, 0, left, count);
        dryBlock.copyFrom (1, 0, right, count);

        const auto run = [&] (Module module, float* l, float* r)
        {
            switch (module)
            {
                case Module::pitch: processPitch (l, r, count); break;
                case Module::shift: processShift (l, r, count); break;
                case Module::ring:  processRing (l, r, count, keyLeft, keyRight); break;
            }
        };

        if (! parallel)
        {
            for (auto module : modules)
                if (active[(size_t) module])
                    run (module, left, right);
        }
        else
        {
            // Parallel: ognuno sul suono originale; gli altri aspettano il Pitch; poi la media
            auto used = 0;

            for (int m = 0; m < numModules; ++m)
            {
                if (! active[(size_t) m])
                    continue;

                auto& branch = branches[(size_t) m];
                branch.copyFrom (0, 0, dryBlock, 0, 0, count);
                branch.copyFrom (1, 0, dryBlock, 1, 0, count);
                run ((Module) m, branch.getWritePointer (0), branch.getWritePointer (1));

                if ((Module) m != Module::pitch)
                    for (int c = 0; c < 2; ++c)
                    {
                        auto* samples = branch.getWritePointer (c);

                        for (int i = 0; i < count; ++i)
                            samples[i] = align[(size_t) m][(size_t) c].exchange (samples[i], latency);
                    }

                ++used;
            }

            if (used > 0)
                for (int c = 0; c < 2; ++c)
                {
                    auto* samples = buffer.getWritePointer (c, start);
                    juce::FloatVectorOperations::clear (samples, count);

                    for (int m = 0; m < numModules; ++m)
                        if (active[(size_t) m])
                            juce::FloatVectorOperations::addWithMultiply (samples, branches[(size_t) m].getReadPointer (c), 1.0f / (float) used, count);
                }
        }

        // Mix e Output di tutto (il suono pulito aspetta quanto il Pitch), la protezione, il suono per il pannello
        for (int i = 0; i < count; ++i)
        {
            const auto wet = smoothMix.getNextValue();
            const auto gain = smoothOutput.getNextValue();
            const auto dryLeft = globalDry[0].exchange (dryBlock.getSample (0, i), latency);
            const auto dryRight = globalDry[1].exchange (dryBlock.getSample (1, i), latency);
            left[i] = protect ((left[i] * wet + dryLeft * (1.0f - wet)) * gain, clipped);
            right[i] = protect ((right[i] * wet + dryRight * (1.0f - wet)) * gain, clipped);

            inputTap[(size_t) tapAt].store (0.5f * (dryBlock.getSample (0, i) + dryBlock.getSample (1, i)), std::memory_order_relaxed);
            outputTap[(size_t) tapAt].store (0.5f * (left[i] + right[i]), std::memory_order_relaxed);
            tapAt = (tapAt + 1) % tapSize;
        }
    }

    tapWrite.store (tapAt, std::memory_order_release);

    const auto fall = (float) std::exp (-numSamples / (0.5 * currentSampleRate));
    clipHeld.store (clipped ? 1.0f : clipHeld.load() * fall);

    feedbackHeld.store (shiftHeld ? 1.0f : feedbackHeld.load() * fall);
    shiftHeld = false;
}

float PitchProcessor::getInputSample (int index) const noexcept
{
    return inputTap[(size_t) ((tapWrite.load (std::memory_order_acquire) + index) % tapSize)].load (std::memory_order_relaxed);
}

float PitchProcessor::getOutputSample (int index) const noexcept
{
    return outputTap[(size_t) ((tapWrite.load (std::memory_order_acquire) + index) % tapSize)].load (std::memory_order_relaxed);
}

//==============================================================================

Sidechain::Request PitchProcessor::request() const
{
    if ((int) source->load() != 1)
        return {};

    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), Sidechain::Tap::postEffects };
}

void PitchProcessor::setKeySource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> PitchProcessor::getKeySource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void PitchProcessor::readSource()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
}

void PitchProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readSource();
}

juce::AudioProcessorEditor* PitchProcessor::createEditor()
{
    return new PitchEditor (*this);
}
