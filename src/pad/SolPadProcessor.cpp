#include "SolPadProcessor.h"
#include "SolPadEditor.h"
#include "PadWavetables.h"
#include <map>

namespace
{
    constexpr int chunkSize = 32; // gli LFO e il giro di BLEND si ricalcolano ogni 32 campioni

    juce::NormalisableRange<float> skewed (float minimum, float maximum, float centre)
    {
        juce::NormalisableRange<float> range (minimum, maximum);
        range.setSkewForCentre (centre);
        return range;
    }

    const std::array<std::vector<int>, 12>& chordIntervals()
    {
        static const std::array<std::vector<int>, 12> intervals {
            std::vector<int> { 0 }, { 0, 4, 7 }, { 0, 3, 7 }, { 0, 2, 7 }, { 0, 5, 7 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 },
            { 0, 3, 7, 10, 14 }, { 0, 3, 7, 10, 14, 17 }, { 0, 4, 7, 14 }, { 0, 7, 12 }, { 0, 2, 3, 7 } };
        return intervals;
    }

    const std::array<double, 10>& divisionBeats()
    {
        static const std::array<double, 10> beats { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0 };
        return beats;
    }

    juce::StringArray delayDivisionNames()
    {
        juce::StringArray names;

        for (const auto& division : SynthFx::delayDivisions())
            names.add (division.name);

        return names;
    }
}

const juce::StringArray& SolPadProcessor::targetNames()
{
    static const juce::StringArray names { "A Position", "A Warp", "Cutoff", "Reso", "Pitch", "Blend X", "Blend Y", "A Level",
                                           "B Level", "C Level", "D Level", "Pan", "Detune", "B Pulse", "C Tone", "Volume",
                                           "Shimmer", "Freeze", "Space", "Dark", "Depth", "Air" };
    return names;
}

const juce::StringArray& SolPadProcessor::evolveLengthNames()
{
    static const juce::StringArray names { "4 bars", "8 bars", "16 bars", "32 bars", "64 bars" };
    return names;
}

const juce::StringArray& SolPadProcessor::evolveShapeNames()
{
    static const juce::StringArray names { "Rise", "Fall", "Rise & fall", "Wave" };
    return names;
}

const std::vector<std::pair<juce::String, juce::String>>& SolPadProcessor::macros()
{
    static const std::vector<std::pair<juce::String, juce::String>> list {
        { "mDark", "Dark" }, { "mDepth", "Depth" }, { "mMotion", "Motion" }, { "mDrift", "Drift" }, { "mAir", "Air" },
        { "mSpace", "Space" }, { "mShimmer", "Shimmer" }, { "mFreeze", "Freeze" } };
    return list;
}

float SolPadProcessor::evolveShape (int shape, double progress)
{
    const auto p = juce::jlimit (0.0, 1.0, progress);

    switch (shape)
    {
        case 1:  return (float) ((1.0 - p) * (1.0 - p));
        case 2:  return (float) std::sin (juce::MathConstants<double>::pi * p);
        case 3:  return (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * progress));
        case 0:
        default: return (float) (1.0 - (1.0 - p) * (1.0 - p));
    }
}

const juce::StringArray& SolPadProcessor::chordNames()
{
    static const juce::StringArray names { "Off", "Major", "Minor", "Sus 2", "Sus 4", "Maj 7", "Min 7", "Min 9", "Min 11",
                                           "Add 9", "Fifths", "Cluster" };
    return names;
}

const juce::StringArray& SolPadProcessor::divisionNames()
{
    static const juce::StringArray names { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" };
    return names;
}

const juce::StringArray& SolPadProcessor::lfoShapeNames()
{
    static const juce::StringArray names { "Sine", "Triangle", "Saw down", "Square", "S&H smooth", "Drift" };
    return names;
}

float SolPadProcessor::lfoShape (int shape, double phase, float from, float to)
{
    constexpr auto twoPi = juce::MathConstants<double>::twoPi;
    phase -= std::floor (phase);

    switch (shape)
    {
        case 1:  return (float) (1.0 - 4.0 * std::abs (phase - 0.5));
        case 2:  return (float) (1.0 - 2.0 * phase);
        case 3:  return phase < 0.5 ? 1.0f : -1.0f;
        case 4:  return from + (to - from) * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * phase));
        case 5:  return (float) ((0.6 * std::sin (twoPi * phase) + 0.4 * std::sin (twoPi * phase * 3.0 + 1.0)) / 0.95);
        case 0:
        default: return (float) std::sin (twoPi * phase);
    }
}

SolPadProcessor::SolPadProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "SolPad", createParameterLayout())
{
    voiceModeParameter = parameters.getRawParameterValue ("voiceMode");
    PadWavetables::prepare(); // una volta sola per tutto Sol DAW

    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new SolPadVoice());

    synth.addSound (new SolPadSound());

    for (size_t i = 0; i < 2; ++i)
    {
        const auto prefix = juce::String ("lfo") + juce::String ((int) i + 1);
        auto& lfo = lfoParameters[i];
        lfo.shape = parameters.getRawParameterValue (prefix + "Shape");
        lfo.sync = parameters.getRawParameterValue (prefix + "Sync");
        lfo.rate = parameters.getRawParameterValue (prefix + "Rate");
        lfo.division = parameters.getRawParameterValue (prefix + "Division");
        lfo.amount = parameters.getRawParameterValue (prefix + "Amount");
        lfo.target = parameters.getRawParameterValue (prefix + "Target");
    }

    for (size_t slot = 0; slot < 4; ++slot)
    {
        evolveTargets[slot] = parameters.getRawParameterValue ("evolveTarget" + juce::String ((int) slot + 1));
        evolveAmounts[slot] = parameters.getRawParameterValue ("evolveAmount" + juce::String ((int) slot + 1));
    }

    setSoundName (factorySounds().front().name);

    for (size_t i = 0; i < 2; ++i)
    {
        heldFrom[i] = dice.nextFloat() * 2.0f - 1.0f;
        heldTo[i] = dice.nextFloat() * 2.0f - 1.0f;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout SolPadProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Int = juce::AudioParameterInt;
    using Bool = juce::AudioParameterBool;
    using Attributes = juce::AudioParameterFloatAttributes;

    const auto seconds = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (value, value < 10.0f ? 2 : 1) + " s"; })
                                     .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); });
    const auto percent = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; })
                                     .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue() / 100.0f; });
    const auto signedPercent = Attributes().withStringFromValueFunction ([] (float value, int)
                                           {
                                               const auto amount = juce::roundToInt (value * 100.0f);
                                               return (amount > 0 ? "+" : "") + juce::String (amount) + " %";
                                           })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue() / 100.0f; });
    const auto hertz = Attributes().withStringFromValueFunction ([] (float value, int)
                                   {
                                       return value >= 1000.0f ? juce::String (value / 1000.0f, value >= 10000.0f ? 0 : 1) + " kHz"
                                                               : juce::String (value, value < 10.0f ? 2 : 0) + " Hz";
                                   })
                                   .withValueFromStringFunction ([] (const juce::String& text)
                                   {
                                       return text.containsIgnoreCase ("k") ? text.getFloatValue() * 1000.0f : text.getFloatValue();
                                   });
    const auto semitones = Attributes().withStringFromValueFunction ([] (float value, int)
                                       {
                                           const auto rounded = juce::roundToInt (value);
                                           return (rounded > 0 ? "+" : "") + juce::String (rounded) + " st";
                                       });
    const auto cents = Attributes().withStringFromValueFunction ([] (float value, int)
                                   {
                                       const auto rounded = juce::roundToInt (value);
                                       return (rounded > 0 ? "+" : "") + juce::String (rounded) + " ct";
                                   });
    const auto pan = Attributes().withStringFromValueFunction ([] (float value, int)
                                 {
                                     const auto amount = juce::roundToInt (value * 100.0f);
                                     return amount == 0 ? juce::String ("C") : amount < 0 ? "L" + juce::String (-amount) : "R" + juce::String (amount);
                                 });
    const auto unlisted = juce::AudioParameterChoiceAttributes().withAutomatable (false);

    auto id = [] (const char* name) { return juce::ParameterID { name, 1 }; };
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // A · WAVE
    layout.add (std::make_unique<Bool> (id ("aOn"), "A on", true),
                std::make_unique<Float> (id ("aLevel"), "A level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, percent),
                std::make_unique<Float> (id ("aPan"), "A pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, pan),
                std::make_unique<Int> (id ("aOctave"), "A octave", -3, 3, 0),
                std::make_unique<Float> (id ("aSemi"), "A semitones", juce::NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f, semitones),
                std::make_unique<Float> (id ("aFine"), "A fine", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, cents),
                std::make_unique<Choice> (id ("aTable"), "A table", PadWavetables::names(), 9),
                std::make_unique<Float> (id ("aPosition"), "A position", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("aSweep"), "A sweep", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.3f, signedPercent),
                std::make_unique<Float> (id ("aSweepTime"), "A sweep time", skewed (0.1f, 30.0f, 4.0f), 8.0f, seconds),
                std::make_unique<Float> (id ("aWarp"), "A warp", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent));

    // B · ANALOG
    layout.add (std::make_unique<Bool> (id ("bOn"), "B on", true),
                std::make_unique<Float> (id ("bLevel"), "B level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.45f, percent),
                std::make_unique<Float> (id ("bPan"), "B pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, pan),
                std::make_unique<Int> (id ("bOctave"), "B octave", -3, 3, 0),
                std::make_unique<Float> (id ("bSemi"), "B semitones", juce::NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f, semitones),
                std::make_unique<Float> (id ("bFine"), "B fine", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, cents),
                std::make_unique<Choice> (id ("bShape"), "B wave", juce::StringArray { "Saw", "Square", "Triangle", "Sine", "Saw + Square" }, 0),
                std::make_unique<Float> (id ("bPulse"), "B pulse", juce::NormalisableRange<float> (0.05f, 0.95f), 0.5f, percent),
                std::make_unique<Float> (id ("bDrift"), "B drift", juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f, percent));

    // C · TEXTURE
    layout.add (std::make_unique<Bool> (id ("cOn"), "C on", true),
                std::make_unique<Float> (id ("cLevel"), "C level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.2f, percent),
                std::make_unique<Float> (id ("cPan"), "C pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, pan),
                std::make_unique<Choice> (id ("cType"), "C texture", juce::StringArray { "Breath", "Wind", "Tape", "Rain", "Ocean" }, 0),
                std::make_unique<Float> (id ("cTone"), "C tone", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPercent),
                std::make_unique<Float> (id ("cMotion"), "C motion", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Float> (id ("cKey"), "C key", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent));

    // D · DEPTH
    layout.add (std::make_unique<Bool> (id ("dOn"), "D on", true),
                std::make_unique<Float> (id ("dLevel"), "D level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.45f, percent),
                std::make_unique<Int> (id ("dOctave"), "D octave", -3, 0, -1),
                std::make_unique<Choice> (id ("dShape"), "D wave", juce::StringArray { "Sine", "Triangle", "Soft square" }, 0),
                std::make_unique<Float> (id ("dFifth"), "D fifth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("dWarmth"), "D warmth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.2f, percent));

    layout.add (std::make_unique<Int> (id ("solo"), "Solo", 0, 4, 0, juce::AudioParameterIntAttributes().withAutomatable (false)));

    // VOICE, UNISON, CHORD
    layout.add (std::make_unique<Choice> (id ("voiceMode"), "Voice mode", juce::StringArray { "Poly", "Mono" }, 0),
                std::make_unique<Float> (id ("glide"), "Glide", skewed (0.0f, 5.0f, 0.5f), 0.0f, seconds),
                std::make_unique<Float> (id ("velocity"), "Velocity", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Int> (id ("unison"), "Unison", 1, SolPadVoice::maxUnison, 5),
                std::make_unique<Float> (id ("detune"), "Detune", juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f, percent),
                std::make_unique<Float> (id ("spread"), "Spread", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, percent),
                std::make_unique<Choice> (id ("chord"), "Chord", chordNames(), 0),
                std::make_unique<Bool> (id ("hold"), "Hold", false));

    // FILTER e AMP
    layout.add (std::make_unique<Choice> (id ("filterType"), "Filter", juce::StringArray { "LP 24 warm", "LP 12", "HP", "BP", "Off" }, 0),
                std::make_unique<Float> (id ("cutoff"), "Cutoff", skewed (20.0f, 20000.0f, 1000.0f), 2200.0f, hertz),
                std::make_unique<Float> (id ("resonance"), "Reso", juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, percent),
                std::make_unique<Float> (id ("filterEnv"), "Filter env", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.2f, signedPercent),
                std::make_unique<Float> (id ("keyTrack"), "Filter key", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Float> (id ("attack"), "Attack", skewed (0.001f, 20.0f, 1.5f), 1.2f, seconds),
                std::make_unique<Float> (id ("decay"), "Decay", skewed (0.01f, 20.0f, 2.0f), 2.0f, seconds),
                std::make_unique<Float> (id ("sustain"), "Sustain", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, percent),
                std::make_unique<Float> (id ("release"), "Release", skewed (0.01f, 30.0f, 3.0f), 3.0f, seconds));

    // BLEND
    layout.add (std::make_unique<Float> (id ("blendX"), "Blend X", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("blendY"), "Blend Y", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("orbitSize"), "Orbit size", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("orbitRate"), "Orbit rate", skewed (0.01f, 2.0f, 0.15f), 0.05f, hertz));

    // MOTION: i due LFO
    for (const auto* lfo : { "lfo1", "lfo2" })
    {
        const auto name = juce::String (lfo).replace ("lfo", "LFO ");
        auto lfoId = [lfo] (const char* what) { return juce::ParameterID { juce::String (lfo) + what, 1 }; };
        const auto first = juce::String (lfo) == "lfo1";

        layout.add (std::make_unique<Choice> (lfoId ("Shape"), name + " shape", lfoShapeNames(), first ? 0 : 4),
                    std::make_unique<Bool> (lfoId ("Sync"), name + " sync", first),
                    std::make_unique<Float> (lfoId ("Rate"), name + " rate", skewed (0.01f, 20.0f, 1.0f), first ? 0.2f : 0.3f, hertz),
                    std::make_unique<Choice> (lfoId ("Division"), name + " division", divisionNames(), 6),
                    std::make_unique<Float> (lfoId ("Amount"), name + " amount", juce::NormalisableRange<float> (-1.0f, 1.0f),
                                             first ? 0.25f : 0.15f, signedPercent),
                    std::make_unique<Choice> (lfoId ("Target"), name + " target", targetNames(), first ? 0 : 2));
    }

    // FX (quelli di Sol Synth)
    layout.add (std::make_unique<Bool> (id ("chorusOn"), "Chorus", true),
                std::make_unique<Choice> (id ("chorusMode"), "Chorus mode", juce::StringArray { "I", "II", "I+II", "WIDE" }, 0),
                std::make_unique<Float> (id ("chorusRate"), "Chorus rate", skewed (0.05f, 5.0f, 0.8f), 0.5f, hertz),
                std::make_unique<Float> (id ("chorusDepth"), "Chorus depth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("chorusMix"), "Chorus mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f, percent),
                std::make_unique<Bool> (id ("delayOn"), "Tape Delay", false),
                std::make_unique<Bool> (id ("delaySync"), "Delay sync", true),
                std::make_unique<Choice> (id ("delayDivision"), "Delay division", delayDivisionNames(), 1),
                std::make_unique<Float> (id ("delayTime"), "Delay time", skewed (10.0f, 2000.0f, 400.0f), 450.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " ms"; })),
                std::make_unique<Float> (id ("delayFeedback"), "Delay feedback", juce::NormalisableRange<float> (0.0f, 0.95f), 0.45f, percent),
                std::make_unique<Float> (id ("delayTone"), "Delay tone", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Bool> (id ("delayPingPong"), "Delay ping-pong", true),
                std::make_unique<Float> (id ("delayMix"), "Delay mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, percent),
                std::make_unique<Bool> (id ("spaceOn"), "Huge Space", true),
                std::make_unique<Choice> (id ("spaceType"), "Space type", juce::StringArray { "Room", "Plate", "Hall" }, 2),
                std::make_unique<Float> (id ("spaceSize"), "Space size", juce::NormalisableRange<float> (0.0f, 1.0f), 0.85f, percent),
                std::make_unique<Float> (id ("spaceDamp"), "Space damp", juce::NormalisableRange<float> (0.0f, 1.0f), 0.45f, percent),
                std::make_unique<Float> (id ("spaceMix"), "Space mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent));

    // Le macro: lavorano sopra il suono (al centro, o a zero, il suono è com'è)
    for (const auto& [macroId, name] : macros())
    {
        const auto unipolar = macroId == "mShimmer" || macroId == "mFreeze";
        layout.add (std::make_unique<Float> (juce::ParameterID { macroId, 1 }, "Macro " + name,
                                             juce::NormalisableRange<float> (unipolar ? 0.0f : -1.0f, 1.0f), 0.0f,
                                             unipolar ? percent : signedPercent));
    }

    // EVOLVE: una curva lentissima (da 4 a 64 battute) che porta il suono da qualche parte, su quattro bersagli
    layout.add (std::make_unique<Bool> (id ("evolveOn"), "Evolve", false),
                std::make_unique<Choice> (id ("evolveLength"), "Evolve length", evolveLengthNames(), 2),
                std::make_unique<Choice> (id ("evolveShape"), "Evolve shape", evolveShapeNames(), 0),
                std::make_unique<Choice> (id ("evolveStart"), "Evolve starts", juce::StringArray { "Each chord", "Song bars" }, 0));

    const std::array<int, 4> evolveTargets { 0, 2, 6, 16 };          // A Position, Cutoff, Blend Y, Shimmer
    const std::array<float, 4> evolveAmounts { 0.6f, 0.35f, 0.5f, 0.7f };

    for (size_t slot = 0; slot < 4; ++slot)
    {
        const auto number = juce::String ((int) slot + 1);
        layout.add (std::make_unique<Choice> (juce::ParameterID { "evolveTarget" + number, 1 }, "Evolve target " + number, targetNames(),
                                              evolveTargets[slot]),
                    std::make_unique<Float> (juce::ParameterID { "evolveAmount" + number, 1 }, "Evolve amount " + number,
                                             juce::NormalisableRange<float> (-1.0f, 1.0f), evolveAmounts[slot], signedPercent));
    }

    layout.add (std::make_unique<Float> (id ("volume"), "Volume", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent));
    juce::ignoreUnused (unlisted);
    return layout;
}

float SolPadProcessor::value (const char* id) const
{
    if (auto* raw = parameters.getRawParameterValue (id))
        return raw->load();

    jassertfalse;
    return 0.0f;
}

PadSettings SolPadProcessor::currentSettings() const
{
    PadSettings s;
    auto on = [this] (const char* id) { return value (id) >= 0.5f; };
    auto whole = [this] (const char* id) { return juce::roundToInt (value (id)); };

    s.wave = { on ("aOn"), value ("aLevel"), value ("aPan"), whole ("aOctave"), value ("aSemi"), value ("aFine"), whole ("aTable"),
               value ("aPosition"), value ("aSweep"), value ("aSweepTime"), value ("aWarp") };
    s.analog = { on ("bOn"), value ("bLevel"), value ("bPan"), whole ("bOctave"), value ("bSemi"), value ("bFine"), whole ("bShape"),
                 value ("bPulse"), value ("bDrift") };
    s.texture = { on ("cOn"), value ("cLevel"), value ("cPan"), whole ("cType"), value ("cTone"), value ("cMotion"), value ("cKey") };
    s.depth = { on ("dOn"), value ("dLevel"), whole ("dOctave"), whole ("dShape"), value ("dFifth"), value ("dWarmth") };
    s.solo = whole ("solo");
    s.unison = whole ("unison");
    s.detune = value ("detune");
    s.spread = value ("spread");
    s.glide = value ("glide");
    s.velocity = value ("velocity");
    s.filterType = whole ("filterType");
    s.cutoff = value ("cutoff");
    s.resonance = value ("resonance");
    s.filterEnv = value ("filterEnv");
    s.keyTrack = value ("keyTrack");
    s.amp = { value ("attack"), value ("decay"), value ("sustain"), value ("release") };
    s.modWheel = getModWheel();
    return s;
}

SynthFxSettings SolPadProcessor::fxSettings() const
{
    SynthFxSettings s;
    s.chorus = value ("chorusOn") >= 0.5f;
    s.chorusMode = juce::roundToInt (value ("chorusMode"));
    s.chorusRate = value ("chorusRate");
    s.chorusDepth = value ("chorusDepth");
    s.chorusMix = value ("chorusMix");
    s.delay = value ("delayOn") >= 0.5f;
    s.delaySync = value ("delaySync") >= 0.5f;
    const auto& divisions = SynthFx::delayDivisions();
    s.delayBeats = divisions[(size_t) juce::jlimit (0, (int) divisions.size() - 1, juce::roundToInt (value ("delayDivision")))].beats;
    s.delayMs = value ("delayTime");
    s.feedback = value ("delayFeedback");
    s.tone = value ("delayTone");
    s.pingPong = value ("delayPingPong") >= 0.5f;
    s.delayMix = value ("delayMix");
    s.space = value ("spaceOn") >= 0.5f;
    s.spaceType = juce::roundToInt (value ("spaceType"));
    s.spaceSize = value ("spaceSize");
    s.spaceDamp = value ("spaceDamp");
    s.spaceMix = value ("spaceMix");

    // La macro Space: più grande e più lunga (accende lo Space se era spento), o meno
    if (const auto more = macroSpace.load(); more > 0.0f)
    {
        if (! s.space)
        {
            s.space = true;
            s.spaceMix = 0.0f;
            s.spaceType = 2;
        }

        s.spaceMix = juce::jlimit (0.0f, 1.0f, s.spaceMix + 0.35f * more);
        s.spaceSize = juce::jlimit (0.0f, 1.0f, s.spaceSize + 0.2f * more);
    }
    else
    {
        s.spaceMix *= 1.0f + more;
    }

    // Un accordo tenuto a lungo dentro una Hall di 10 secondi si accumula e diventa enorme: la parte bagnata scende
    // quanto più lunga è la coda, così Huge Space resta grande ma non copre il pad
    const auto seconds = SynthFxSettings::reverbSeconds (s.spaceType, s.spaceSize);
    s.spaceMix *= (float) std::min (1.0, std::sqrt (1.5 / std::max (0.1, seconds)));
    s.bpm = tempoBpm;
    return s;
}

double SolPadProcessor::getTailLengthSeconds() const
{
    const auto effects = std::max ({ fxSettings().tailSeconds(), macroShimmer.load() > 0.0f ? 10.0 : 0.0, macroFreeze.load() > 0.0f ? 30.0 : 0.0 });
    return value ("release") * 2.0 + effects;
}

void SolPadProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    fx.prepare (sampleRate);
    shimmer.prepare (sampleRate);
    freeze.prepare (sampleRate);
    preparedRate = sampleRate;
    voiced.ensureSize (2048);
    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (value ("volume"));
}

void SolPadProcessor::reset()
{
    synth.allNotesOff (0, false);
    chordSize.fill (0);
    soundingCount.fill (0);
    keyDown.fill (false);
    holding = false;
}

//==============================================================================
// CHORD e HOLD: dalle note dei tasti a quelle che suonano le voci

void SolPadProcessor::releaseLatched (int samplePosition)
{
    for (int key = 0; key < 128; ++key)
    {
        if (keyDown[(size_t) key] || chordSize[(size_t) key] == 0)
            continue;

        for (int i = 0; i < chordSize[(size_t) key]; ++i)
        {
            const auto note = chordOf[(size_t) key][(size_t) i];

            if (--soundingCount[(size_t) note] <= 0)
            {
                soundingCount[(size_t) note] = 0;
                voiced.addEvent (juce::MidiMessage::noteOff (keyChannel[(size_t) key], note), samplePosition);
            }
        }

        chordSize[(size_t) key] = 0;
    }
}

void SolPadProcessor::chordAndHold (const juce::MidiBuffer& input, int numSamples)
{
    voiced.clear();
    const auto hold = value ("hold") >= 0.5f;
    const auto chord = juce::jlimit (0, (int) chordIntervals().size() - 1, juce::roundToInt (value ("chord")));

    // HOLD spento: le note tenute solo da HOLD si chiudono
    if (holding && ! hold)
        releaseLatched (0);

    holding = hold;
    lastChord = chord;

    for (const auto metadata : input)
    {
        const auto message = metadata.getMessage();
        const auto at = juce::jlimit (0, std::max (0, numSamples - 1), metadata.samplePosition);

        if (message.isNoteOn())
        {
            const auto key = message.getNoteNumber();

            // Un accordo nuovo (nessun tasto giù prima): EVOLVE riparte; con HOLD cambia l'accordo tenuto
            if (std::none_of (keyDown.begin(), keyDown.end(), [] (bool down) { return down; }))
            {
                evolveBeats = 0.0;

                if (hold)
                    releaseLatched (at);
            }

            // Lo stesso tasto ancora acceso (HOLD): si richiude prima
            if (chordSize[(size_t) key] > 0)
            {
                for (int i = 0; i < chordSize[(size_t) key]; ++i)
                {
                    const auto note = chordOf[(size_t) key][(size_t) i];

                    if (--soundingCount[(size_t) note] <= 0)
                    {
                        soundingCount[(size_t) note] = 0;
                        voiced.addEvent (juce::MidiMessage::noteOff (keyChannel[(size_t) key], note), at);
                    }
                }
            }

            keyDown[(size_t) key] = true;
            keyChannel[(size_t) key] = message.getChannel();
            chordSize[(size_t) key] = 0;

            for (const auto interval : chordIntervals()[(size_t) chord])
            {
                const auto note = key + interval;

                if (note > 127 || chordSize[(size_t) key] >= 8)
                    break;

                chordOf[(size_t) key][(size_t) chordSize[(size_t) key]++] = note;
                ++soundingCount[(size_t) note];
                voiced.addEvent (juce::MidiMessage::noteOn (message.getChannel(), note, message.getVelocity()), at);
            }
        }
        else if (message.isNoteOff())
        {
            const auto key = message.getNoteNumber();
            keyDown[(size_t) key] = false;

            if (hold)
                continue;

            for (int i = 0; i < chordSize[(size_t) key]; ++i)
            {
                const auto note = chordOf[(size_t) key][(size_t) i];

                if (--soundingCount[(size_t) note] <= 0)
                {
                    soundingCount[(size_t) note] = 0;
                    voiced.addEvent (juce::MidiMessage::noteOff (message.getChannel(), note), at);
                }
            }

            chordSize[(size_t) key] = 0;
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            chordSize.fill (0);
            soundingCount.fill (0);
            keyDown.fill (false);
            voiced.addEvent (message, at);
        }
        else
        {
            if (message.isControllerOfType (1))
                ccMod.store (message.getControllerValue() / 127.0f);

            voiced.addEvent (message, at);
        }
    }
}

//==============================================================================

void SolPadProcessor::advanceLfos (PadSettings& settings, int numSamples)
{
    using T = PadSettings::Target;
    const auto seconds = numSamples / std::max (1.0, preparedRate);
    float blendXMove = 0.0f, blendYMove = 0.0f;
    auto move = [&settings, &blendXMove, &blendYMove] (int target, float amount)
    {
        if (target < 0 || target >= PadSettings::numTargets)
            return;

        settings.mod[(size_t) target] += amount;

        if (target == (int) T::blendX) blendXMove += amount;
        if (target == (int) T::blendY) blendYMove += amount;
    };

    // La macro Motion: gli LFO e il giro di BLEND si muovono di più (o di meno, fino a fermarsi)
    const auto motion = value ("mMotion");
    const auto lfoScale = std::max (0.0f, 1.0f + motion);

    for (size_t i = 0; i < 2; ++i)
    {
        const auto& lfo = lfoParameters[i];
        const auto shape = juce::roundToInt (lfo.shape->load());
        const auto sync = lfo.sync->load() >= 0.5f;
        const auto amount = lfo.amount->load();
        const auto target = juce::roundToInt (lfo.target->load());
        const auto division = juce::jlimit (0, (int) divisionBeats().size() - 1, juce::roundToInt (lfo.division->load()));
        const auto beats = divisionBeats()[(size_t) division];
        const auto previous = lfoPhases[i];

        if (sync && tempoPlaying)
            lfoPhases[i] = tempoPpq / beats; // con il brano che suona: agganciato alle battute
        else
            lfoPhases[i] += (sync ? tempoBpm / 60.0 / beats : (double) lfo.rate->load()) * seconds;

        // S&H: a ogni giro un valore nuovo a caso, verso cui scivolare
        if ((juce::int64) std::floor (lfoPhases[i]) != (juce::int64) std::floor (previous))
        {
            heldFrom[i] = heldTo[i];
            heldTo[i] = dice.nextFloat() * 2.0f - 1.0f;
        }

        const auto valueNow = lfoShape (shape, lfoPhases[i], heldFrom[i], heldTo[i]);
        lfoPhaseShown[i].store ((float) (lfoPhases[i] - std::floor (lfoPhases[i])));
        lfoValueShown[i].store (valueNow);

        move (target, valueNow * amount * lfoScale);
    }

    // EVOLVE: dall'ultimo accordo (o a battute del brano) la curva va avanti e sposta i suoi quattro bersagli
    evolveBeats += tempoBpm / 60.0 * seconds;

    if (value ("evolveOn") >= 0.5f)
    {
        static constexpr std::array<double, 5> lengthBars { 4.0, 8.0, 16.0, 32.0, 64.0 };
        const auto beats = lengthBars[(size_t) juce::jlimit (0, 4, juce::roundToInt (value ("evolveLength")))] * 4.0;
        const auto shape = juce::roundToInt (value ("evolveShape"));
        const auto withSong = value ("evolveStart") >= 0.5f && tempoPlaying;
        auto progress = (withSong ? tempoPpq : evolveBeats) / beats;

        if (withSong || shape == 3)
            progress -= std::floor (progress); // a battute del brano, e la Wave: ricomincia

        const auto curve = evolveShape (shape, progress);
        evolveProgressShown.store ((float) juce::jlimit (0.0, 1.0, progress));

        for (size_t slot = 0; slot < 4; ++slot)
            move (juce::roundToInt (evolveTargets[slot]->load()), curve * evolveAmounts[slot]->load());
    }

    // Le macro (girate a mano, più quello che le muove)
    auto macro = [this, &settings] (const char* id, T target, float lowest)
    {
        return juce::jlimit (lowest, 1.0f, value (id) + settings.moved (target));
    };

    const auto dark = macro ("mDark", T::dark, -1.0f), depth = macro ("mDepth", T::depth, -1.0f), air = macro ("mAir", T::air, -1.0f);
    const auto drift = value ("mDrift");
    macroSpace.store (macro ("mSpace", T::space, -1.0f));
    macroShimmer.store (macro ("mShimmer", T::shimmer, 0.0f));
    macroFreeze.store (macro ("mFreeze", T::freeze, 0.0f));

    // Dark: il filtro si chiude, le onde e il rumore più scuri; Air: più aria e più acuti
    settings.cutoff = juce::jlimit (20.0f, 20000.0f, settings.cutoff * std::pow (2.0f, -2.5f * dark + 1.0f * air));
    settings.wave.position = juce::jlimit (0.0f, 1.0f, settings.wave.position - 0.3f * dark);
    settings.texture.tone = juce::jlimit (-1.0f, 1.0f, settings.texture.tone - 0.5f * dark + 0.4f * air);
    settings.texture.level = juce::jlimit (0.0f, 1.0f, settings.texture.level * std::max (0.0f, 1.0f + 1.5f * air));

    // Depth: il tappeto più forte, e sopra metà corsa anche un'ottava più giù
    settings.depth.level = juce::jlimit (0.0f, 1.0f, settings.depth.level * std::max (0.0f, 1.0f + depth));
    settings.depth.sub = std::max (0.0f, depth);

    // Drift: l'Unison più largo, le copie che ondeggiano, e tutto il pad che scivola piano, come un nastro vecchio
    settings.detune = juce::jlimit (0.0f, 1.0f, settings.detune + 0.4f * drift);
    settings.analog.drift = juce::jlimit (0.0f, 1.0f, settings.analog.drift + 0.6f * drift);
    driftPhase += 0.07 * seconds;
    driftPhase -= std::floor (driftPhase);

    if (drift > 0.0f)
        settings.mod[(size_t) T::pitch] += drift * 0.06f * lfoShape (5, driftPhase);

    // BLEND: il punto (con il suo giro) dice quanto pesa ogni strato
    orbitPhase += value ("orbitRate") * std::pow (2.0f, motion) * seconds;
    orbitPhase -= std::floor (orbitPhase);
    const auto orbit = juce::jlimit (0.0f, 1.0f, value ("orbitSize") + 0.4f * motion);
    const auto angle = juce::MathConstants<double>::twoPi * orbitPhase;
    const auto x = juce::jlimit (0.0f, 1.0f, value ("blendX") + orbit * 0.4f * (float) std::cos (angle) + blendXMove * 0.5f);
    const auto y = juce::jlimit (0.0f, 1.0f, value ("blendY") + orbit * 0.3f * (float) std::sin (angle) + blendYMove * 0.5f);
    const std::array<float, 4> weights { (1.0f - x) * (1.0f - y), x * (1.0f - y), (1.0f - x) * y, x * y };

    for (size_t i = 0; i < 4; ++i)
        settings.blend[i] = 2.0f * std::sqrt (weights[i]);

    blendShownX.store (x);
    blendShownY.store (y);
}

void SolPadProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                tempoBpm = juce::jlimit (20.0, 999.0, *songBpm);

            if (const auto songPpq = position->getPpqPosition())
                tempoPpq = *songPpq;

            tempoPlaying = position->getIsPlaying();
        }

    keyboard.processNextMidiBuffer (midiMessages, 0, numSamples, true);
    chordAndHold (midiMessages, numSamples);

    // La rotella dell'altezza sullo schermo
    if (const auto wheel = juce::jlimit (0, 16383, 8192 + juce::roundToInt (wheelPitch.load() * 8191.0f)); wheel != lastWheel)
    {
        lastWheel = wheel;
        voiced.addEvent (juce::MidiMessage::pitchWheel (1, wheel), 0);
    }

    buffer.clear();
    const auto base = currentSettings();
    const auto ppqPerSample = tempoBpm / 60.0 / std::max (1.0, preparedRate);
    const auto startPpq = tempoPpq;

    for (int start = 0; start < numSamples; start += chunkSize)
    {
        const auto length = std::min (chunkSize, numSamples - start);
        auto settings = base;
        tempoPpq = startPpq + start * ppqPerSample;
        advanceLfos (settings, length);

        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* voice = dynamic_cast<SolPadVoice*> (synth.getVoice (i)))
                voice->setSettings (settings);

        if (start == 0)
            positionShown.store (juce::jlimit (0.0f, 1.0f, settings.wave.position + settings.moved (PadSettings::Target::aPosition)));

        synth.renderNextBlock (buffer, voiced, start, length);
    }

    tempoPpq = startPpq;
    fx.process (buffer, fxSettings());
    shimmer.process (buffer, macroShimmer.load());
    freeze.process (buffer, macroFreeze.load());
    outputGain.setTargetValue (value ("volume"));
    outputGain.applyGain (buffer, numSamples);

    // Sopra 0,8 il suono si piega piano invece di saturare (un accordo di dieci note, la risonanza in alto)
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        auto* samples = buffer.getWritePointer (channel);

        for (int i = 0; i < numSamples; ++i)
            if (const auto magnitude = std::abs (samples[i]); magnitude > 0.8f)
                samples[i] = std::copysign (0.8f + 0.2f * std::tanh ((magnitude - 0.8f) / 0.2f), samples[i]);
    }

    // Per la finestra: le note che suonano, quante voci, il livello, il display
    std::array<juce::uint64, 2> notes {};
    auto voices = 0;

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = synth.getVoice (i); voice->isVoiceActive())
        {
            ++voices;
            const auto note = voice->getCurrentlyPlayingNote();

            if (note >= 0 && note < 128)
                notes[(size_t) (note / 64)] |= (juce::uint64) 1 << (note % 64);
        }

    soundingNotes[0].store (notes[0]);
    soundingNotes[1].store (notes[1]);
    activeVoices.store (voices);

    auto write = scopeWrite.load();
    auto loud = false;
    const auto* left = buffer.getReadPointer (0);
    const auto* right = buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0);
    std::array<float, 2> peaks {};

    for (int i = 0; i < numSamples; ++i)
    {
        const auto mono = (left[i] + right[i]) * 0.5f;
        scope[(size_t) write] = mono;
        write = (write + 1) % scopeSize;
        loud = loud || std::abs (mono) > 1.0e-4f;
        peaks[0] = std::max (peaks[0], std::abs (left[i]));
        peaks[1] = std::max (peaks[1], std::abs (right[i]));
    }

    scopeWrite.store (write);

    for (size_t c = 0; c < 2; ++c)
        outputLevel[c].store (std::max (peaks[c], outputLevel[c].load() * 0.85f));

    if (loud)
        lastSoundTime.store (juce::Time::getMillisecondCounter());
}

bool SolPadProcessor::isNoteSounding (int note) const
{
    if (note < 0 || note > 127)
        return false;

    return (soundingNotes[(size_t) (note / 64)].load() >> (note % 64)) & 1;
}

bool SolPadProcessor::copyScope (float* destination, int count) const
{
    count = std::min (count, scopeSize);
    auto read = (scopeWrite.load() - count + scopeSize) % scopeSize;

    for (int i = 0; i < count; ++i)
    {
        destination[i] = scope[(size_t) read];
        read = (read + 1) % scopeSize;
    }

    return juce::Time::getMillisecondCounter() - lastSoundTime.load() < 150;
}

//==============================================================================
// Mono: una voce sola; i tasti tenuti si ricordano (lasciato l'ultimo torna quello di prima), e la nota scivola

void SolPadProcessor::Engine::noteOn (int midiChannel, int midiNoteNumber, float velocity)
{
    ++serial;

    for (int i = 0; i < getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SolPadVoice*> (getVoice (i)))
            voice->setNoteSeed (serial * 31u + (juce::uint32) i);

    if (! mono())
    {
        juce::Synthesiser::noteOn (midiChannel, midiNoteNumber, velocity);
        return;
    }

    auto* voice = dynamic_cast<SolPadVoice*> (getVoice (0));
    auto* sound = getSound (0).get();

    if (voice == nullptr || sound == nullptr)
        return;

    for (int i = 1; i < getNumVoices(); ++i)
        if (getVoice (i)->isVoiceActive())
            getVoice (i)->stopNote (0.0f, true);

    const auto sounding = ! held.isEmpty() && voice->isVoiceActive();
    held.removeAllInstancesOf (midiNoteNumber);
    held.add (midiNoteNumber);
    lastVelocity = velocity;

    if (sounding)
    {
        voice->glideTo (midiNoteNumber);
        return;
    }

    if (voice->isVoiceActive())
        voice->setGlideFrom (voice->getCurrentNote());

    startVoice (voice, sound, midiChannel, midiNoteNumber, velocity);
}

void SolPadProcessor::Engine::noteOff (int midiChannel, int midiNoteNumber, float velocity, bool allowTailOff)
{
    if (! mono() || ! held.contains (midiNoteNumber))
    {
        held.removeAllInstancesOf (midiNoteNumber);
        juce::Synthesiser::noteOff (midiChannel, midiNoteNumber, velocity, allowTailOff);
        return;
    }

    auto* voice = dynamic_cast<SolPadVoice*> (getVoice (0));
    const auto wasLast = held.getLast() == midiNoteNumber;
    held.removeAllInstancesOf (midiNoteNumber);

    if (voice == nullptr || ! wasLast)
        return;

    if (held.isEmpty())
        voice->stopNote (velocity, allowTailOff);
    else
        voice->glideTo (held.getLast());
}

//==============================================================================
// I suoni di fabbrica. Il primo è il suono di partenza (i valori dei parametri appena creati)

const std::vector<SolPadProcessor::FactorySound>& SolPadProcessor::factorySounds()
{
    static const std::vector<FactorySound> sounds {
        { "Below the Sea of Glass", "Dark", {} },
        { "Abyss Choir", "Deep", { { "aTable", 6 }, { "aPosition", 0.2f }, { "aSweep", 0.5f }, { "bShape", 1 }, { "bPulse", 0.3f },
                                   { "bOctave", -1 }, { "bLevel", 0.25f }, { "cType", 4 }, { "cLevel", 0.3f }, { "cTone", -0.4f },
                                   { "dOctave", -2 }, { "dLevel", 0.5f }, { "dWarmth", 0.4f }, { "cutoff", 1200 }, { "resonance", 0.35f },
                                   { "attack", 3 }, { "release", 6 }, { "spaceSize", 1 }, { "spaceMix", 0.5f },
                                   { "lfo1Shape", 5 }, { "lfo1Division", 5 }, { "lfo1Target", 5 }, { "lfo1Amount", 0.4f }, { "volume", 0.5f } } },
        { "Night Ferry", "Warm", { { "aTable", 8 }, { "aPosition", 0.1f }, { "aSweep", 0.6f }, { "aSweepTime", 12 }, { "bLevel", 0.6f },
                                   { "bFine", 7 }, { "bDrift", 0.5f }, { "cType", 2 }, { "cLevel", 0.2f }, { "dShape", 1 },
                                   { "dLevel", 0.35f }, { "chorusMode", 1 }, { "spaceType", 1 }, { "spaceSize", 0.7f },
                                   { "spaceMix", 0.35f }, { "delayOn", 1 }, { "delayDivision", 4 }, { "cutoff", 3000 } } },
        { "Iron Lung", "Alien", { { "aTable", 7 }, { "lfo1Sync", 1 }, { "lfo1Division", 3 }, { "lfo1Amount", 0.4f }, { "bShape", 1 },
                                  { "bPulse", 0.2f }, { "bLevel", 0.3f }, { "cType", 1 }, { "cLevel", 0.35f }, { "cMotion", 0.6f },
                                  { "dShape", 2 }, { "dLevel", 0.3f }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "spaceSize", 0.8f },
                                  { "volume", 0.35f } } },
        { "Ghost Signal", "Alien", { { "aTable", 0 }, { "aPosition", 0.5f }, { "aWarp", 0.3f }, { "bOn", 0 }, { "cType", 3 },
                                     { "cLevel", 0.3f }, { "dFifth", 0.3f }, { "dLevel", 0.4f }, { "lfo1Shape", 4 }, { "lfo1Sync", 0 },
                                     { "lfo1Rate", 0.25f }, { "lfo1Amount", 0.5f }, { "lfo2Shape", 5 }, { "lfo2Target", 4 },
                                     { "lfo2Rate", 0.1f }, { "lfo2Amount", 0.05f }, { "spaceSize", 1 }, { "spaceMix", 0.55f },
                                     { "delayOn", 1 }, { "delayMix", 0.3f } } },
        { "Cold Cathedral", "Cinematic", { { "aTable", 3 }, { "aPosition", 0.6f }, { "aSweep", 0.2f }, { "bShape", 3 }, { "bLevel", 0.4f },
                                           { "bOctave", 1 }, { "cLevel", 0.15f }, { "cKey", 0.8f }, { "dLevel", 0.4f },
                                           { "chorusMode", 3 }, { "spaceSize", 0.95f }, { "spaceMix", 0.5f }, { "attack", 2 },
                                           { "release", 5 }, { "cutoff", 5000 } } },
        { "Static Saints", "Lab", { { "aTable", 10 }, { "aSweep", 0.7f }, { "bShape", 4 }, { "bLevel", 0.3f }, { "bDrift", 0.6f },
                                    { "cType", 2 }, { "cLevel", 0.3f }, { "cMotion", 0.7f }, { "dShape", 1 }, { "dOctave", -2 },
                                    { "dLevel", 0.4f }, { "dWarmth", 0.5f }, { "lfo1Shape", 1 }, { "lfo1Division", 4 },
                                    { "lfo1Target", 2 }, { "lfo1Amount", 0.3f }, { "filterType", 1 }, { "cutoff", 2500 },
                                    { "resonance", 0.4f } } },
        { "Void Strings", "Cinematic", { { "aTable", 11 }, { "aPosition", 0.4f }, { "aSweep", 0.4f }, { "bLevel", 0.6f }, { "unison", 7 },
                                         { "detune", 0.45f }, { "cType", 1 }, { "cLevel", 0.15f }, { "dLevel", 0.35f },
                                         { "chorusMode", 2 }, { "attack", 1.5f }, { "release", 4 }, { "spaceSize", 0.8f },
                                         { "spaceMix", 0.35f }, { "cutoff", 3500 } } },
        { "Dead Signal", "Lab", { { "aTable", 4 }, { "lfo1Shape", 4 }, { "lfo1Division", 2 }, { "lfo1Amount", 0.6f }, { "bOn", 0 },
                                  { "cType", 3 }, { "cLevel", 0.2f }, { "dShape", 2 }, { "dLevel", 0.3f }, { "delayOn", 1 },
                                  { "delayFeedback", 0.35f }, { "spaceType", 1 } } },
        { "Ash Bells", "Glass", { { "aTable", 5 }, { "aPosition", 0.7f }, { "aSweep", -0.3f }, { "bShape", 3 }, { "bLevel", 0.3f },
                                  { "bOctave", 1 }, { "cLevel", 0.1f }, { "dLevel", 0.3f }, { "attack", 0.6f }, { "release", 6 },
                                  { "spaceSize", 1 }, { "spaceMix", 0.55f }, { "chorusMode", 3 } } },
        { "Glass Choir", "Choir", { { "aTable", 2 }, { "aSweep", 0.8f }, { "aSweepTime", 10 }, { "bShape", 2 }, { "bLevel", 0.3f },
                                    { "cLevel", 0.25f }, { "cKey", 0.9f }, { "dLevel", 0.35f }, { "spaceSize", 0.9f },
                                    { "spaceMix", 0.45f } } },
        { "Abyss", "Deep", { { "aTable", 1 }, { "aPosition", 0.3f }, { "aSweep", 0.4f }, { "bOctave", -1 }, { "bLevel", 0.3f },
                             { "cType", 4 }, { "cLevel", 0.35f }, { "dOctave", -2 }, { "dLevel", 0.55f }, { "dWarmth", 0.5f },
                             { "cutoff", 900 }, { "filterEnv", 0.4f }, { "attack", 4 }, { "release", 8 }, { "spaceSize", 1 },
                             { "spaceMix", 0.5f } } } };

    // E quelli fatti con GENERATE, dieci per stile, scelti e portati allo stesso volume una volta per tutte
    // (PadFactorySounds.inc si rifà con i test: SOL_PAD_FACTORY_OUT=file)
    static const std::vector<FactorySound> all = []
    {
        auto list = sounds;
        const std::vector<FactorySound> generated {
           #include "PadFactorySounds.inc"
        };
        list.insert (list.end(), generated.begin(), generated.end());
        return list;
    }();

    return all;
}

void SolPadProcessor::useFactorySound (int index)
{
    const auto& sounds = factorySounds();

    if (index < 0 || index >= (int) sounds.size())
        return;

    applyValues (sounds[(size_t) index].values, sounds[(size_t) index].name);
}

void SolPadProcessor::applyValues (const PadDesign::Values& values, const juce::String& name)
{
    std::map<juce::String, float> wanted;

    for (const auto& [id, amount] : values)
        wanted[id] = amount;

    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
        {
            const auto found = wanted.find (ranged->getParameterID());
            const auto target = found != wanted.end() ? ranged->convertTo0to1 (found->second) : ranged->getDefaultValue();

            if (std::abs (target - ranged->getValue()) < 1.0e-6f)
                continue;

            ranged->beginChangeGesture();
            ranged->setValueNotifyingHost (target);
            ranged->endChangeGesture();
        }

    setSoundName (name);
}

PadDesign::Values SolPadProcessor::currentValues() const
{
    PadDesign::Values values;

    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            values.emplace_back (ranged->getParameterID(), ranged->convertFrom0to1 (ranged->getValue()));

    return values;
}

juce::String SolPadProcessor::getGenerateStyle() const
{
    const auto style = parameters.state.getProperty ("generateStyle", "Dark").toString();
    return PadDesign::styles().contains (style) ? style : juce::String ("Dark");
}

void SolPadProcessor::setGenerateStyle (const juce::String& style)
{
    parameters.state.setProperty ("generateStyle", style, nullptr);
}

void SolPadProcessor::rememberStart()
{
    // La prima volta si ricorda anche il suono da cui si parte, per tornarci
    if (history.empty())
        history.push_back ({ getSoundName(), currentValues() });
}

void SolPadProcessor::generate()
{
    rememberStart();
    auto values = PadDesign::generate (getGenerateStyle(), designDice);
    values.emplace_back ("volume", PadDesign::levelledVolume (values));
    applyValues (values, PadDesign::nameFor (designDice));
    history.push_back ({ getSoundName(), values });

    if (history.size() > 8)
        history.erase (history.begin() + 1); // il suono di partenza resta
}

void SolPadProcessor::mutate (float amount)
{
    rememberStart();
    auto values = PadDesign::mutate (*this, amount, designDice);
    auto all = currentValues();

    for (auto& [id, value] : all)
        for (const auto& [changedId, changed] : values)
            if (id == changedId)
                value = changed;

    for (auto& [id, value] : all)
        if (id == "volume")
            value = PadDesign::levelledVolume (all);

    // Il nome con il numero della mutazione: "Abyss (2)", "Abyss (3)"...
    auto name = getSoundName();
    auto number = 2;

    if (name.endsWithChar (')') && name.containsChar ('('))
    {
        number = name.fromLastOccurrenceOf ("(", false, false).getIntValue() + 1;
        name = name.upToLastOccurrenceOf ("(", false, false).trimEnd();
    }

    applyValues (all, name + " (" + juce::String (number) + ")");
    history.push_back ({ getSoundName(), all });

    if (history.size() > 8)
        history.erase (history.begin() + 1);
}

void SolPadProcessor::recall (int index)
{
    if (index >= 0 && index < (int) history.size())
    {
        const auto chosen = history[(size_t) index];
        applyValues (chosen.values, chosen.name);
    }
}

juce::String SolPadProcessor::getSoundName() const
{
    return parameters.state.getProperty ("soundName", factorySounds().front().name).toString();
}

void SolPadProcessor::setSoundName (const juce::String& name)
{
    parameters.state.setProperty ("soundName", name, nullptr);
}

int SolPadProcessor::factoryIndex() const
{
    const auto name = getSoundName();
    const auto& sounds = factorySounds();

    for (size_t i = 0; i < sounds.size(); ++i)
        if (sounds[i].name == name)
            return (int) i;

    return -1;
}

//==============================================================================

juce::AudioProcessorEditor* SolPadProcessor::createEditor()
{
    return new SolPadEditor (*this);
}

std::unique_ptr<juce::XmlElement> SolPadProcessor::getStateXml()
{
    return parameters.copyState().createXml();
}

void SolPadProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = getStateXml())
        copyXmlToBinary (*xml, destData);
}

void SolPadProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        setStateXml (*xml);
}

bool SolPadProcessor::setStateXml (const juce::XmlElement& state)
{
    if (! state.hasTagName (parameters.state.getType().toString()))
        return false;

    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    parameters.replaceState (juce::ValueTree::fromXml (state));
    return true;
}

bool SolPadProcessor::isAtDefaults() const
{
    for (auto* parameter : getParameters())
        if (std::abs (parameter->getValue() - parameter->getDefaultValue()) > 1.0e-4f)
            return false;

    return true;
}
