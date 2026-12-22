#include "AutoFilterProcessor.h"
#include "AutoFilterEditor.h"
#include "EqFilters.h"

namespace
{
    constexpr auto sourceProperty = "envelopeSource"; // il canale che l'Envelope ascolta, nello stato: "track:5"
    constexpr float lfoOctaves = 4.0f, envelopeOctaves = 5.0f, rhythmOctaves = 5.0f; // Amount al 100 %

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String signedPercent (float value, int)
    {
        const auto amount = juce::roundToInt (value * 100.0f);
        return amount == 0 ? juce::String ("0 %") : (amount > 0 ? "+" : "") + juce::String (amount) + " %";
    }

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

    // Le Q di un Butterworth di ordine 2n, pezzo per pezzo (l'ultimo è il più stretto)
    float butterworthQ (int stages, int stage)
    {
        return 1.0f / (2.0f * std::cos (juce::MathConstants<float>::pi * (float) (2 * stage + 1) / (float) (4 * stages)));
    }

    // Le Q di ogni pezzo e quanto si abbassa il suono che passa quando la risonanza sale (come un filtro analogico:
    // il picco cresce, il resto cala un po'; così la risonanza al massimo non esplode)
    struct Shape
    {
        std::array<float, AutoFilterProcessor::numSlopes> q {};
        float passGain = 1.0f;
    };

    Shape shapeFor (AutoFilterProcessor::Type type, int stages, float resonance)
    {
        Shape shape;
        resonance = juce::jlimit (0.0f, 1.0f, resonance);

        if (type == AutoFilterProcessor::Type::lowPass || type == AutoFilterProcessor::Type::highPass)
        {
            for (int s = 0; s < stages; ++s)
                shape.q[(size_t) s] = butterworthQ (stages, s);

            const auto flat = shape.q[(size_t) stages - 1];
            const auto peak = flat * std::pow (std::max (1.0f, 24.0f / flat), std::pow (resonance, 1.5f));
            shape.q[(size_t) stages - 1] = peak;
            shape.passGain = std::pow (flat / peak, 0.35f);
        }
        else
        {
            const auto q = 0.5f * std::pow (40.0f, std::pow (resonance, 1.2f));

            for (int s = 0; s < stages; ++s)
                shape.q[(size_t) s] = q;
        }

        return shape;
    }

    juce::uint32 hash (juce::uint32 n) noexcept
    {
        n ^= n >> 16;
        n *= 0x7feb352du;
        n ^= n >> 15;
        n *= 0x846ca68bu;
        n ^= n >> 16;
        return n;
    }

    constexpr std::array<float, AutoFilterProcessor::numSteps> defaultSteps { 1.0f, 0.2f, 0.6f, 0.2f, 0.9f, 0.2f, 0.5f, 0.8f,
                                                                               1.0f, 0.2f, 0.6f, 0.2f, 0.7f, 0.4f, 0.3f, 0.1f };
}

AutoFilterProcessor::AutoFilterProcessor()
    : SolEffect ("Auto Filter", createLayout())
{
    const auto get = [this] (const juce::String& id) { return parameters.getRawParameterValue (id); };
    type = get ("type");
    slope = get ("slope");
    cutoff = get ("cutoff");
    resonance = get ("resonance");
    drive = get ("drive");
    character = get ("character");
    lfoOn = get ("lfoOn");
    lfoShape = get ("lfoShape");
    lfoSync = get ("lfoSync");
    lfoNote = get ("lfoNote");
    lfoHz = get ("lfoHz");
    lfoAmount = get ("lfoAmount");
    lfoSpread = get ("lfoSpread");
    lfoSmooth = get ("lfoSmooth");
    envOn = get ("envOn");
    envAmount = get ("envAmount");
    envAttack = get ("envAttack");
    envRelease = get ("envRelease");
    envSense = get ("envSense");
    rhythmOn = get ("rhythmOn");
    rhythmNote = get ("rhythmNote");
    rhythmGlide = get ("rhythmGlide");
    rhythmAmount = get ("rhythmAmount");
    rhythmSwing = get ("rhythmSwing");
    rangeFrom = get ("rangeFrom");
    rangeTo = get ("rangeTo");
    restart = get ("restart");
    mix = get ("mix");
    output = get ("output");
    autoGain = get ("autoGain");

    for (int i = 0; i < numSteps; ++i)
        steps[(size_t) i] = get ("step" + juce::String (i + 1));
}

juce::String AutoFilterProcessor::typeName (Type which)
{
    static const std::array<const char*, numTypes> names { "Low pass", "High pass", "Band pass", "Notch" };
    return names[(size_t) juce::jlimit (0, numTypes - 1, (int) which)];
}

juce::String AutoFilterProcessor::shapeName (int shape)
{
    static const std::array<const char*, numShapes> names { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random" };
    return names[(size_t) juce::jlimit (0, numShapes - 1, shape)];
}

namespace
{
    struct Note
    {
        const char* name;
        double beats;
    };

    constexpr std::array<Note, AutoFilterProcessor::numLfoNotes> lfoNotes { { { "8 bars", 32.0 }, { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 },
                                                                              { "1/2 D", 3.0 }, { "1/2", 2.0 }, { "1/2 T", 4.0 / 3.0 },
                                                                              { "1/4 D", 1.5 }, { "1/4", 1.0 }, { "1/4 T", 2.0 / 3.0 },
                                                                              { "1/8 D", 0.75 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 },
                                                                              { "1/16 D", 0.375 }, { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 },
                                                                              { "1/32", 0.125 } } };

    constexpr std::array<Note, AutoFilterProcessor::numRhythmNotes> rhythmNotes { { { "1/32", 0.125 }, { "1/16 T", 1.0 / 6.0 }, { "1/16", 0.25 },
                                                                                    { "1/8 T", 1.0 / 3.0 }, { "1/8", 0.5 }, { "1/4", 1.0 } } };
}

juce::String AutoFilterProcessor::lfoNoteName (int note)     { return lfoNotes[(size_t) juce::jlimit (0, numLfoNotes - 1, note)].name; }
double AutoFilterProcessor::lfoNoteBeats (int note)          { return lfoNotes[(size_t) juce::jlimit (0, numLfoNotes - 1, note)].beats; }
juce::String AutoFilterProcessor::rhythmNoteName (int note)  { return rhythmNotes[(size_t) juce::jlimit (0, numRhythmNotes - 1, note)].name; }
double AutoFilterProcessor::rhythmNoteBeats (int note)       { return rhythmNotes[(size_t) juce::jlimit (0, numRhythmNotes - 1, note)].beats; }

juce::AudioProcessorValueTreeState::ParameterLayout AutoFilterProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray types, shapes, lfoNoteNames, rhythmNoteNames;

    for (int i = 0; i < numTypes; ++i)
        types.add (typeName ((Type) i));

    for (int i = 0; i < numShapes; ++i)
        shapes.add (shapeName (i));

    for (int i = 0; i < numLfoNotes; ++i)
        lfoNoteNames.add (lfoNoteName (i));

    for (int i = 0; i < numRhythmNotes; ++i)
        rhythmNoteNames.add (rhythmNoteName (i));

    const auto percentText = Attributes().withStringFromValueFunction (percent);
    const auto signedText = Attributes().withStringFromValueFunction (signedPercent);
    const auto msText = Attributes().withStringFromValueFunction (milliseconds);
    const auto hzText = Attributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("type", 1), "Filter type", types, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("slope", 1), "Slope", StringArray { "12 dB", "24 dB", "36 dB", "48 dB" }, 1));
    layout.add (std::make_unique<Float> (ParameterID ("cutoff", 1), "Cutoff", logRange (20.0f, 20000.0f), 2000.0f, hzText));
    layout.add (std::make_unique<Float> (ParameterID ("resonance", 1), "Resonance", NormalisableRange<float> (0.0f, 1.0f), 0.2f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("drive", 1), "Drive", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 0.05f ? String ("off") : "+" + String (value, 1) + " dB"; })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("character", 1), "Character", StringArray { "Clean", "Warm" }, 0));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("lfoOn", 1), "LFO", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("lfoShape", 1), "LFO shape", shapes, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("lfoSync", 1), "LFO sync", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("lfoNote", 1), "LFO rate (note)", lfoNoteNames, 8));
    layout.add (std::make_unique<Float> (ParameterID ("lfoHz", 1), "LFO rate (Hz)", logRange (0.02f, 20.0f), 1.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 1.0f ? 2 : 1) + " Hz"; })));
    layout.add (std::make_unique<Float> (ParameterID ("lfoAmount", 1), "LFO amount", NormalisableRange<float> (-1.0f, 1.0f), 0.3f, signedText));
    layout.add (std::make_unique<Float> (ParameterID ("lfoSpread", 1), "LFO spread", NormalisableRange<float> (0.0f, 180.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + String::fromUTF8 ("\xc2\xb0"); })));
    layout.add (std::make_unique<Float> (ParameterID ("lfoSmooth", 1), "LFO smooth", NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentText));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("envOn", 1), "Envelope", false));
    layout.add (std::make_unique<Float> (ParameterID ("envAmount", 1), "Envelope amount", NormalisableRange<float> (-1.0f, 1.0f), 0.4f, signedText));
    layout.add (std::make_unique<Float> (ParameterID ("envAttack", 1), "Envelope attack", logRange (0.1f, 100.0f), 5.0f, msText));
    layout.add (std::make_unique<Float> (ParameterID ("envRelease", 1), "Envelope release", logRange (10.0f, 2000.0f), 150.0f, msText));
    layout.add (std::make_unique<Float> (ParameterID ("envSense", 1), "Envelope sensitivity", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("rhythmOn", 1), "Rhythm", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("rhythmNote", 1), "Rhythm rate", rhythmNoteNames, 2));
    layout.add (std::make_unique<Float> (ParameterID ("rhythmGlide", 1), "Rhythm glide", NormalisableRange<float> (0.0f, 1.0f), 0.2f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("rhythmAmount", 1), "Rhythm amount", NormalisableRange<float> (-1.0f, 1.0f), 0.6f, signedText));
    layout.add (std::make_unique<Float> (ParameterID ("rhythmSwing", 1), "Rhythm swing", NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentText));

    for (int i = 0; i < numSteps; ++i)
        layout.add (std::make_unique<Float> (ParameterID ("step" + String (i + 1), 1), "Step " + String (i + 1), NormalisableRange<float> (0.0f, 1.0f),
                                             defaultSteps[(size_t) i], percentText));

    layout.add (std::make_unique<Float> (ParameterID ("rangeFrom", 1), "Range from", logRange (20.0f, 20000.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<Float> (ParameterID ("rangeTo", 1), "Range to", logRange (20.0f, 20000.0f), 20000.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value > 19900.0f ? String ("off") : EqFilters::hzText (value); })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("restart", 1), "Restart on play", true));

    layout.add (std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentText));
    layout.add (std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", true));
    return layout;
}

//==============================================================================
// Le forme e la curva

float AutoFilterProcessor::shapeValue (int shape, double cycles) noexcept
{
    const auto phase = (float) (cycles - std::floor (cycles));

    switch (shape)
    {
        case 0: return std::sin (juce::MathConstants<float>::twoPi * phase);

        case 1:
        {
            auto shifted = phase + 0.25f; // parte da zero salendo, come il seno
            shifted -= std::floor (shifted);
            return 1.0f - 4.0f * std::abs (shifted - 0.5f);
        }

        case 2: return 2.0f * phase - 1.0f;
        case 3: return 1.0f - 2.0f * phase;
        case 4: return phase < 0.5f ? 1.0f : -1.0f;
        default: break;
    }

    // Random: un valore nuovo a ogni giro (sempre lo stesso per quel giro: a tempo col brano si ripete uguale)
    const auto turn = (juce::uint32) (juce::int64) std::floor (cycles);
    return (float) (hash (turn) & 0xffffu) / 32767.5f - 1.0f;
}

float AutoFilterProcessor::magnitudeDb (Type which, int slopeIndex, float resonanceAmount, double cutoffHz, double hz) noexcept
{
    const auto stages = juce::jlimit (0, numSlopes - 1, slopeIndex) + 1;
    const auto shape = shapeFor (which, stages, resonanceAmount);
    const auto w = hz / std::max (1.0, cutoffHz);
    auto gain = (double) shape.passGain;

    for (int s = 0; s < stages; ++s)
    {
        const auto q = (double) shape.q[(size_t) s];
        const auto re = 1.0 - w * w, im = w / q;
        const auto d = std::max (1.0e-12, std::sqrt (re * re + im * im));

        switch (which)
        {
            case Type::lowPass:  gain /= d; break;
            case Type::highPass: gain *= w * w / d; break;
            case Type::bandPass: gain *= im / d; break;
            case Type::notch:    gain *= std::abs (re) / d; break;
        }
    }

    return (float) juce::Decibels::gainToDecibels (gain, -120.0);
}

//==============================================================================

const std::vector<AutoFilterProcessor::StartingPoint>& AutoFilterProcessor::startingPoints()
{
    static const std::vector<StartingPoint> points = []
    {
        // Spenti tutti e tre, poi si accende quello che serve
        const std::vector<std::pair<juce::String, float>> base { { "lfoOn", 0 }, { "envOn", 0 }, { "rhythmOn", 0 }, { "drive", 0 }, { "character", 0 },
                                                                 { "lfoSpread", 0 }, { "lfoSmooth", 0 }, { "lfoSync", 1 }, { "mix", 1 } };
        const auto with = [&base] (std::vector<std::pair<juce::String, float>> values)
        {
            auto all = base;
            all.insert (all.end(), values.begin(), values.end());
            return all;
        };

        std::vector<std::pair<juce::String, float>> gate { { "type", 0 }, { "slope", 1 }, { "cutoff", 9000 }, { "resonance", 0.2f }, { "rhythmOn", 1 },
                                                           { "rhythmNote", 2 }, { "rhythmGlide", 0.08f }, { "rhythmAmount", 1.0f }, { "rhythmSwing", 0 } };
        constexpr std::array<float, numSteps> gateSteps { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0 };

        for (int i = 0; i < numSteps; ++i)
            gate.push_back ({ "step" + juce::String (i + 1), gateSteps[(size_t) i] });

        return std::vector<StartingPoint> {
            { "Moving groove", with ({ { "type", 0 }, { "slope", 1 }, { "cutoff", 1200 }, { "resonance", 0.35f }, { "lfoOn", 1 }, { "lfoShape", 0 },
                                       { "lfoNote", 8 }, { "lfoAmount", 0.4f } }) },
            { "Slow sweep",    with ({ { "type", 0 }, { "slope", 1 }, { "cutoff", 800 }, { "resonance", 0.3f }, { "lfoOn", 1 }, { "lfoShape", 0 },
                                       { "lfoNote", 1 }, { "lfoAmount", 0.6f } }) },
            { "Wah",           with ({ { "type", 2 }, { "slope", 0 }, { "cutoff", 700 }, { "resonance", 0.55f }, { "envOn", 1 }, { "envAmount", 0.6f },
                                       { "envAttack", 3 }, { "envRelease", 120 }, { "envSense", 6 } }) },
            { "Bass wobble",   with ({ { "type", 0 }, { "slope", 1 }, { "cutoff", 300 }, { "resonance", 0.5f }, { "drive", 6 }, { "character", 1 },
                                       { "lfoOn", 1 }, { "lfoShape", 0 }, { "lfoNote", 11 }, { "lfoAmount", 0.7f } }) },
            { "Kick pump",     with ({ { "type", 1 }, { "slope", 0 }, { "cutoff", 30 }, { "resonance", 0.1f }, { "envOn", 1 }, { "envAmount", 0.7f },
                                       { "envAttack", 1 }, { "envRelease", 200 }, { "envSense", 0 } }) },
            { "Trance gate",   with (gate) },
            { "Breathing pad", with ({ { "type", 0 }, { "slope", 0 }, { "cutoff", 1500 }, { "resonance", 0.15f }, { "lfoOn", 1 }, { "lfoShape", 1 },
                                       { "lfoNote", 2 }, { "lfoAmount", 0.35f }, { "lfoSpread", 90 } }) },
        };
    }();

    return points;
}

void AutoFilterProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

const std::vector<std::pair<juce::String, std::array<float, AutoFilterProcessor::numSteps>>>& AutoFilterProcessor::rhythmPatterns()
{
    static const std::vector<std::pair<juce::String, std::array<float, numSteps>>> patterns {
        { "Groove",  defaultSteps },
        { "Gate",    { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0 } },
        { "Offbeat", { 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0 } },
        { "Pulse",   { 1, 0.6f, 0.35f, 0.15f, 1, 0.6f, 0.35f, 0.15f, 1, 0.6f, 0.35f, 0.15f, 1, 0.6f, 0.35f, 0.15f } },
        { "Rise",    { 0, 0.07f, 0.13f, 0.2f, 0.27f, 0.33f, 0.4f, 0.47f, 0.53f, 0.6f, 0.67f, 0.73f, 0.8f, 0.87f, 0.93f, 1 } },
        { "Fall",    { 1, 0.93f, 0.87f, 0.8f, 0.73f, 0.67f, 0.6f, 0.53f, 0.47f, 0.4f, 0.33f, 0.27f, 0.2f, 0.13f, 0.07f, 0 } },
        { "Dotted",  { 1, 0.1f, 0.1f, 1, 0.1f, 0.1f, 1, 0.1f, 0.1f, 1, 0.1f, 0.1f, 1, 0.1f, 1, 0.1f } },
        { "Flat",    { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 } },
    };

    return patterns;
}

void AutoFilterProcessor::setSteps (const std::array<float, numSteps>& heights)
{
    for (int i = 0; i < numSteps; ++i)
        if (auto* parameter = parameters.getParameter ("step" + juce::String (i + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (heights[(size_t) i]));
            parameter->endChangeGesture();
        }
}

//==============================================================================

Sidechain::Request AutoFilterProcessor::request() const
{
    if (envOn->load() < 0.5f)
        return {};

    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), Sidechain::Tap::postEffects };
}

void AutoFilterProcessor::setEnvelopeSource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> AutoFilterProcessor::getEnvelopeSource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void AutoFilterProcessor::readSource()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
}

void AutoFilterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readSource();
}

float AutoFilterProcessor::getMovement (int index) const noexcept
{
    const auto at = (movementWrite.load (std::memory_order_acquire) + index) & (movementSize - 1);
    return movement[(size_t) at].load (std::memory_order_relaxed);
}

//==============================================================================

void AutoFilterProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    smoothCutoff.reset (sampleRate, 0.02);
    smoothDrive.reset (sampleRate, 0.05);
    smoothMix.reset (sampleRate, 0.05);
    smoothOutput.reset (sampleRate, 0.05);
    reset();
}

void AutoFilterProcessor::reset()
{
    const auto logCut = std::log2 (std::max (20.0f, cutoff->load()));

    for (auto& channel : channels)
    {
        channel.stages = {};
        channel.lfoSmoothed = 0.0f;
        channel.logCutoff = logCut;
        channel.meanIn = channel.meanOut = 0.0;
    }

    smoothCutoff.setCurrentAndTargetValue (logCut);
    smoothDrive.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (drive->load()));
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    follower = 0.0f;
    rhythmValue = steps[0]->load();
    compensation = 1.0f;
    freeBeats = lfoCycles = 0.0;
    wasPlaying = false;
    movementCountdown = 0;

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);

    for (auto& value : currentCutoff)
        value.store (std::exp2 (logCut));

    for (auto& point : movement)
        point.store (std::exp2 (logCut));
}

float AutoFilterProcessor::filterSample (Channel& channel, float x, float g, Type which, int stageCount,
                                         const std::array<float, numSlopes>& damping, bool warm) noexcept
{
    auto value = x;

    for (int s = 0; s < stageCount; ++s)
    {
        auto& stage = channel.stages[(size_t) s];
        const auto k = damping[(size_t) s];

        if (warm)
            value = std::tanh (1.6f * value) / 1.6f; // ogni pezzo scalda un po' (le punte si arrotondano)

        // Cytomic SVF (trapezoidale): stabile anche quando il taglio si muove a ogni campione
        const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const auto v3 = value - stage.ic2;
        const auto v1 = a1 * stage.ic1 + a2 * v3;
        const auto v2 = stage.ic2 + a2 * stage.ic1 + a3 * v3;
        stage.ic1 = 2.0f * v1 - stage.ic1;
        stage.ic2 = 2.0f * v2 - stage.ic2;

        // Warm: la parte che risuona si piega (non cresce all'infinito, "canta" come un filtro analogico)
        if (warm)
            stage.ic1 = 2.0f * std::tanh (0.5f * stage.ic1);

        switch (which)
        {
            case Type::lowPass:  value = v2; break;
            case Type::highPass: value = value - k * v1 - v2; break;
            case Type::bandPass: value = k * v1; break;
            case Type::notch:    value = value - k * v1; break;
        }
    }

    return value;
}

void AutoFilterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    const auto rate = currentSampleRate;

    // Il tempo del brano
    auto bpm = 120.0, ppq = 0.0;
    auto playing = false;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                bpm = *songBpm;

            if (const auto songPpq = position->getPpqPosition())
                ppq = *songPpq;

            playing = position->getIsPlaying();
        }

    bpm = juce::jlimit (20.0, 999.0, bpm);
    const auto restarting = restart->load() > 0.5f;
    const auto locked = playing && restarting; // LFO e Rhythm seguono la battuta del brano

    if (playing && ! wasPlaying && restarting)
        lfoCycles = 0.0;

    wasPlaying = playing;
    const auto beatsPerSample = bpm / 60.0 / rate;

    // Il filtro
    const auto which = (Type) juce::jlimit (0, numTypes - 1, (int) type->load());
    const auto stageCount = juce::jlimit (0, numSlopes - 1, (int) slope->load()) + 1;
    const auto shape = shapeFor (which, stageCount, resonance->load());
    std::array<float, numSlopes> damping {};

    for (int s = 0; s < stageCount; ++s)
        damping[(size_t) s] = 1.0f / shape.q[(size_t) s];

    const auto warm = character->load() > 0.5f;

    // Le tre sorgenti
    const auto useLfo = lfoOn->load() > 0.5f, useEnvelope = envOn->load() > 0.5f, useRhythm = rhythmOn->load() > 0.5f;
    const auto lfoForm = juce::jlimit (0, numShapes - 1, (int) lfoShape->load());
    const auto synced = lfoSync->load() > 0.5f;
    const auto lfoBeats = lfoNoteBeats ((int) lfoNote->load());
    const auto lfoFrequency = (double) lfoHz->load();
    const auto cycleSeconds = synced ? lfoBeats * 60.0 / bpm : 1.0 / lfoFrequency;
    const auto lfoDepth = lfoAmount->load() * lfoOctaves;
    const auto spreadCycles = (double) lfoSpread->load() / 360.0;
    const auto smoothTime = lfoSmooth->load() * (float) cycleSeconds * 0.3f;
    const auto lfoFollow = smoothTime > 1.0e-4f ? 1.0f - std::exp (-1.0f / (smoothTime * (float) rate)) : 1.0f;

    const auto attack = 1.0f - std::exp (-1.0f / (envAttack->load() * 0.001f * (float) rate));
    const auto release = 1.0f - std::exp (-1.0f / (envRelease->load() * 0.001f * (float) rate));
    const auto sense = envSense->load();
    const auto envDepth = envAmount->load() * envelopeOctaves;
    const auto sidechain = useEnvelope && buffer.getNumChannels() >= 4 && sourceKind.load() != (int) Sidechain::Kind::none;

    const auto stepBeats = rhythmNoteBeats ((int) rhythmNote->load());
    const auto glideTime = std::max (0.0005f, rhythmGlide->load() * (float) (stepBeats * 60.0 / bpm) * 0.5f);
    const auto glide = 1.0f - std::exp (-1.0f / (glideTime * (float) rate));
    const auto rhythmDepth = rhythmAmount->load() * rhythmOctaves;
    const auto swing = 0.5 * (double) rhythmSwing->load();
    std::array<float, numSteps> heights {};

    for (size_t i = 0; i < heights.size(); ++i)
        heights[i] = steps[i]->load();

    // Dove il taglio può andare (Movement range e i limiti del filtro)
    const auto top = std::log2 (std::min (20000.0, 0.45 * rate));
    auto lowest = juce::jlimit (std::log2 (20.0f), (float) top, std::log2 (std::max (20.0f, rangeFrom->load())));
    auto highest = juce::jlimit (std::log2 (20.0f), (float) top, std::log2 (std::max (20.0f, rangeTo->load())));

    if (lowest > highest)
        std::swap (lowest, highest);

    const auto follow = 1.0f - std::exp (-1.0f / (0.0015f * (float) rate)); // niente scalini: 1.5 ms
    const auto averaging = 1.0f - std::exp (-1.0f / (1.5f * (float) rate));  // Auto gain: lento, non "pompa"
    const auto automatic = autoGain->load() > 0.5f;
    const auto samplesPerPoint = std::max (1, juce::roundToInt (rate / movementRate));

    smoothCutoff.setTargetValue (std::log2 (std::max (20.0f, cutoff->load())));
    smoothDrive.setTargetValue (juce::Decibels::decibelsToGain (drive->load()));
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    const float* sourceLeft = sidechain ? buffer.getReadPointer (2) : nullptr;
    const float* sourceRight = sidechain ? buffer.getReadPointer (3) : nullptr;
    std::array<float, 2> peakIn {}, peakOut {}, lastCutoff {};
    auto step = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto beats = locked ? ppq + i * beatsPerSample : freeBeats;
        freeBeats = beats + beatsPerSample;
        std::array<float, 2> inputs { left[i], right[i] };

        // LFO (per lato: Spread sposta la destra)
        double cycles = 0.0;

        if (synced)
        {
            cycles = beats / lfoBeats;
        }
        else
        {
            cycles = lfoCycles;
            lfoCycles += lfoFrequency / rate;
        }

        for (size_t c = 0; c < 2; ++c)
        {
            const auto raw = shapeValue (lfoForm, cycles + (c == 1 ? spreadCycles : 0.0));
            channels[c].lfoSmoothed += lfoFollow * (raw - channels[c].lfoSmoothed);
        }

        // Envelope: il volume (di questo suono o del canale scelto), da -48 dB (chiuso) a 0 dB (tutto aperto)
        const auto level = sidechain ? std::max (std::abs (sourceLeft[i]), std::abs (sourceRight[i]))
                                     : std::max (std::abs (inputs[0]), std::abs (inputs[1]));
        follower += (level > follower ? attack : release) * (level - follower);
        const auto envelope = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (follower, -100.0f) + 48.0f + sense) / 48.0f);

        // Rhythm: il passo di adesso (con lo Swing i passi pari arrivano un po' dopo)
        const auto position = beats / stepBeats;
        const auto pair = std::floor (position / 2.0);
        const auto within = position - 2.0 * pair;
        step = (((int) (juce::int64) pair * 2 + (within < 1.0 + swing ? 0 : 1)) % numSteps + numSteps) % numSteps;
        rhythmValue += glide * (heights[(size_t) step] - rhythmValue);

        const auto shared = smoothCutoff.getNextValue() + (useEnvelope ? envDepth * envelope : 0.0f)
                          + (useRhythm ? rhythmDepth * (rhythmValue - 1.0f) : 0.0f);
        const auto driveGain = smoothDrive.getNextValue();
        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();
        std::array<float, 2> wet {};

        for (size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];
            const auto target = juce::jlimit (lowest, highest, shared + (useLfo ? lfoDepth * channel.lfoSmoothed : 0.0f));
            channel.logCutoff += follow * (target - channel.logCutoff);
            lastCutoff[c] = std::exp2 (channel.logCutoff);
            const auto g = std::tan (juce::MathConstants<float>::pi * lastCutoff[c] / (float) rate);

            auto x = inputs[c];
            peakIn[c] = std::max (peakIn[c], std::abs (x));
            channel.meanIn += averaging * ((double) x * x - channel.meanIn);

            // Drive: un po' di carattere prima del filtro (i suoni piccoli salgono, le punte si piegano)
            if (driveGain > 1.001f)
                x = std::tanh (driveGain * x) / std::sqrt (driveGain);

            wet[c] = filterSample (channel, x, g, which, stageCount, damping, warm) * shape.passGain;
            channel.meanOut += averaging * ((double) wet[c] * wet[c] - channel.meanOut);
        }

        // Auto gain: quello che esce forte come quello che entrava (al massimo -12 / +9 dB)
        if (automatic)
        {
            const auto in = channels[0].meanIn + channels[1].meanIn, out = channels[0].meanOut + channels[1].meanOut;

            if (in > 1.0e-9 && out > 1.0e-12)
                compensation += averaging * (juce::jlimit (0.25f, 2.8f, (float) std::sqrt (in / out)) - compensation);
        }
        else
        {
            compensation += averaging * (1.0f - compensation);
        }

        for (size_t c = 0; c < 2; ++c)
        {
            const auto out = (wet[c] * compensation * mixAmount + inputs[c] * (1.0f - mixAmount)) * gainOut;
            (c == 0 ? left : right)[i] = out;
            peakOut[c] = std::max (peakOut[c], std::abs (out));
        }

        if (--movementCountdown <= 0)
        {
            movementCountdown = samplesPerPoint;
            const auto at = movementWrite.load (std::memory_order_relaxed);
            movement[(size_t) at].store (lastCutoff[0], std::memory_order_relaxed);
            movementWrite.store ((at + 1) & (movementSize - 1), std::memory_order_release);
        }
    }

    spectrum.push (left, right, numSamples);
    currentStep.store (step);
    const auto fall = (float) std::exp (-numSamples / (0.3 * rate));

    for (size_t c = 0; c < 2; ++c)
    {
        currentCutoff[c].store (lastCutoff[c]);
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}

juce::AudioProcessorEditor* AutoFilterProcessor::createEditor()
{
    return new AutoFilterEditor (*this);
}
