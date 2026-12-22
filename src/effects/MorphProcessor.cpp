#include "MorphProcessor.h"
#include "MorphEditor.h"

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    float smoothStep (float from, float to, float x)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, (x - from) / (to - from));
        return t * t * (3.0f - 2.0f * t);
    }

    const std::array<std::vector<int>, 12>& scaleIntervals()
    {
        static const std::array<std::vector<int>, 12> intervals {
            std::vector<int> { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 1, 3, 5, 7, 8, 10 },
            { 0, 2, 3, 5, 7, 8, 11 }, { 0, 3, 5, 7, 10 }, { 0, 2, 4, 7, 9 }, { 0, 3, 7 }, { 0, 4, 7 }, { 0, 7 }, { 0 },
            { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } };
        return intervals;
    }

    float wrap (float phase)
    {
        return phase - twoPi * std::floor (phase / twoPi);
    }

    const std::array<std::pair<const char*, double>, MorphProcessor::numRates> rates {
        std::pair<const char*, double> { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 } };

    constexpr auto sourceProperty = "keySource"; // il canale di Source B (LAB), nello stato: "track:5"
    constexpr float silent = 0.01f;              // sotto questo, nello spettro, non suona niente

    using Steps = std::array<bool, MorphProcessor::numSteps>;

    Steps stepsFrom (const char* text) // "x" acceso, "." spento
    {
        Steps steps {};

        for (size_t i = 0; i < steps.size(); ++i)
            steps[i] = text[i] == 'x';

        return steps;
    }
}

juce::String MorphProcessor::rateName (int rate) { return rates[(size_t) juce::jlimit (0, numRates - 1, rate)].first; }
double MorphProcessor::rateBeats (int rate)      { return rates[(size_t) juce::jlimit (0, numRates - 1, rate)].second; }

const std::vector<std::pair<juce::String, std::array<bool, MorphProcessor::numSteps>>>& MorphProcessor::rhythmPatterns()
{
    static const std::vector<std::pair<juce::String, Steps>> patterns {
        { "Broken",   stepsFrom ("x..x..x.x.x..x..") },
        { "Straight", stepsFrom ("xxxxxxxxxxxxxxxx") },
        { "Eighths",  stepsFrom ("x.x.x.x.x.x.x.x.") },
        { "Offbeat",  stepsFrom ("..x...x...x...x.") },
        { "Gallop",   stepsFrom ("x.xxx.xxx.xxx.xx") },
        { "Dotted",   stepsFrom ("x..x..x.x..x..x.") },
        { "Sparse",   stepsFrom ("x......x..x.....") },
        { "Stutter",  stepsFrom ("xxxx..x.xxxxx.x.") },
        { "Trance",   stepsFrom ("xx.xx.xx.xx.xx.x") },
        { "Halftime", stepsFrom ("x.......x..x....") },
    };

    return patterns;
}

std::array<bool, MorphProcessor::numSteps> MorphProcessor::getSteps() const
{
    Steps steps {};

    for (size_t i = 0; i < steps.size(); ++i)
        steps[i] = rhythmSteps[i]->load() >= 0.5f;

    return steps;
}

void MorphProcessor::setSteps (const std::array<bool, numSteps>& steps)
{
    for (size_t i = 0; i < steps.size(); ++i)
        if (auto* parameter = parameters.getParameter ("rstep" + juce::String (i + 1)); parameter != nullptr && (parameter->getValue() >= 0.5f) != steps[i])
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (steps[i] ? 1.0f : 0.0f);
            parameter->endChangeGesture();
        }
}

juce::String MorphProcessor::patternName() const
{
    const auto now = getSteps();

    for (const auto& [name, steps] : rhythmPatterns())
        if (steps == now)
            return name;

    return "Custom";
}

// Un disegno a caso, ma che suona: il primo passo sempre, gli altri più probabili sui tempi forti
void MorphProcessor::randomSteps()
{
    juce::Random random;
    Steps steps {};

    for (size_t i = 0; i < steps.size(); ++i)
        steps[i] = i == 0 || random.nextFloat() < (i % 4 == 0 ? 0.7f : i % 2 == 0 ? 0.5f : 0.3f);

    setSteps (steps);
}

MorphProcessor::RhythmAmounts MorphProcessor::rhythmFor (float morphValue)
{
    // Verso RHYTHM: prima il suono pulsa, poi fra un colpo e l'altro si chiude, per ultimi Decay, Pitch e Chance
    const auto t = std::max (0.0f, -morphValue);
    RhythmAmounts a;
    a.active = t;
    a.floor = 1.0f - smoothStep (0.0f, 0.6f, t);
    a.late = smoothStep (0.3f, 1.0f, t);
    return a;
}

const juce::StringArray& MorphProcessor::evolveLengthNames()
{
    static const juce::StringArray names { "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" };
    return names;
}

const juce::StringArray& MorphProcessor::evolveShapeNames()
{
    static const juce::StringArray names { "Rise", "Fall", "Rise & fall", "Wave", "Drift" };
    return names;
}

const juce::StringArray& MorphProcessor::evolveTargetNames()
{
    static const juce::StringArray names { "Morph", juce::String::fromUTF8 ("A \xe2\x86\x94 B"), "Smear", "Tune", "Grains" };
    return names;
}

int MorphProcessor::evolveBars (int length)
{
    return 1 << juce::jlimit (0, 5, length);
}

float MorphProcessor::evolveCurve (int shape, double phase, juce::int64 cycle)
{
    const auto t = (float) juce::jlimit (0.0, 1.0, phase);

    switch (shape)
    {
        case 0:  return 1.0f - (1.0f - t) * (1.0f - t);                   // Rise: sale, prima svelta poi piano
        case 1:  return (1.0f - t) * (1.0f - t);                          // Fall: il contrario
        case 2:  return 0.5f - 0.5f * std::cos (twoPi * t);               // Rise & fall: su e giù una volta
        case 3:  return 0.5f - 0.5f * std::cos (twoPi * 4.0f * t);        // Wave: su e giù quattro volte
        default: break;
    }

    // Drift: otto punti a caso per giro (sempre gli stessi per lo stesso giro), uniti morbidi
    auto point = [cycle] (int knot)
    {
        auto x = (juce::uint32) ((cycle * 8 + knot) * 2654435761LL) ^ 0x5bd1e995u;
        x ^= x >> 15;
        x *= 0x2c1b3c6du;
        x ^= x >> 12;
        return (float) (x & 0xffffu) / 65535.0f;
    };

    const auto position = t * 8.0f;
    const auto knot = std::min (7, (int) position);
    const auto f = smoothStep (0.0f, 1.0f, position - (float) knot);
    return point (knot) + (point (knot + 1) - point (knot)) * f;
}

//==============================================================================
// I preset e GENERATE

namespace
{
    constexpr auto styleProperty = "generateStyle";

    using Values = std::vector<std::pair<juce::String, float>>;

    // I 16 passi di un disegno pronto, come valori di un preset
    void addPattern (Values& values, const juce::String& name)
    {
        for (const auto& [patternName, steps] : MorphProcessor::rhythmPatterns())
            if (patternName == name)
                for (size_t i = 0; i < steps.size(); ++i)
                    values.push_back ({ "rstep" + juce::String ((int) i + 1), steps[i] ? 1.0f : 0.0f });
    }

    Values withPattern (Values values, const juce::String& pattern)
    {
        addPattern (values, pattern);
        return values;
    }
}

// scale: 0 Minor, 1 Major, 2 Dorian, 3 Phrygian, 4 Harmonic minor, 5 Pentatonic minor, 6 Pentatonic major, 7 Minor chord,
// 8 Major chord, 9 Fifths, 10 Root only, 11 Chromatic. rhythmRate: 0 1/4, 1 1/8, 2 1/8T, 3 1/16, 4 1/16T, 5 1/32.
// evolveLength: 0 1 bar ... 5 32 bars; evolveShape: 0 Rise, 1 Fall, 2 Rise & fall, 3 Wave, 4 Drift; evolveTarget: 0 Morph,
// 1 A <-> B, 2 Smear, 3 Tune, 4 Grains. grainSize in secondi
const std::vector<EffectPresets::Factory>& MorphProcessor::factoryPresets()
{
    static const std::vector<EffectPresets::Factory> presets {
        { "Drum pad", "on drums: the beat melts into a dark chord",
          { { "morph", 0.85f }, { "soften", 0.9f }, { "smear", 0.7f }, { "tune", 0.8f }, { "scale", 7.0f }, { "grains", 0.25f },
            { "width", 1.3f } } },
        { "Bell drums", "on drums: every hit rings like a bell",
          { { "morph", 0.7f }, { "soften", 0.45f }, { "smear", 0.4f }, { "tune", 1.0f }, { "scale", 9.0f }, { "grains", 0.0f } } },
        { "Laser toms", "on drums: the hits slide down like lasers",
          withPattern ({ { "morph", -0.9f }, { "rhythmRate", 3.0f }, { "rhythmGate", 0.4f }, { "rhythmDecay", 0.6f },
                         { "rhythmPitch", 12.0f }, { "rhythmChance", 0.2f } }, "Broken") },
        { "Stutter beat", "on drums: hits repeat and jump",
          withPattern ({ { "morph", -1.0f }, { "rhythmRate", 3.0f }, { "rhythmGate", 0.35f }, { "rhythmDecay", 0.3f },
                         { "rhythmChance", 0.7f } }, "Stutter") },
        { "Ghost choir", "on a voice: the words become a choir",
          { { "morph", 0.9f }, { "soften", 1.0f }, { "smear", 0.55f }, { "tune", 0.9f }, { "scale", 7.0f }, { "grains", 0.35f },
            { "grainSize", 0.3f }, { "grainDensity", 0.6f }, { "grainScatter", 0.3f }, { "width", 1.6f } } },
        { "Whisper cloud", "on a voice: a cloud of breath",
          { { "morph", 1.0f }, { "soften", 0.9f }, { "smear", 0.8f }, { "tune", 0.2f }, { "grains", 0.7f }, { "grainSize", 0.08f },
            { "grainDensity", 0.85f }, { "grainScatter", 0.8f }, { "grainReverse", 1.0f }, { "width", 1.8f } } },
        { "Robot singer", "on a voice: sung on one chord, very pure",
          { { "morph", 0.7f }, { "soften", 0.3f }, { "smear", 0.2f }, { "tune", 1.0f }, { "scale", 9.0f }, { "grains", 0.0f } } },
        { "Vocal chop", "on a voice: cut into a rhythm",
          withPattern ({ { "morph", -0.8f }, { "rhythmRate", 3.0f }, { "rhythmGate", 0.5f }, { "rhythmDecay", 0.2f },
                         { "rhythmChance", 0.25f } }, "Trance") },
        { "Melted arp", "on an arpeggio: the notes spread into a pad",
          { { "morph", 0.75f }, { "soften", 0.6f }, { "smear", 0.85f }, { "tune", 0.5f }, { "grains", 0.2f } } },
        { "Shimmer octave", "on keys or a pad: an octave cloud above",
          { { "morph", 0.9f }, { "smear", 0.7f }, { "tune", 0.6f }, { "grains", 0.6f }, { "grainPitch", 12.0f }, { "grainSize", 0.25f },
            { "grainDensity", 0.7f }, { "grainScatter", 0.35f }, { "width", 1.5f } } },
        { "Deep under", "on anything: a dark cloud an octave below",
          { { "morph", 0.9f }, { "soften", 0.8f }, { "smear", 0.9f }, { "grains", 0.55f }, { "grainPitch", -12.0f }, { "grainSize", 0.4f },
            { "grainDensity", 0.5f } } },
        { "Glass rain", "on anything: tiny bright grains",
          { { "morph", 1.0f }, { "tune", 0.6f }, { "scale", 6.0f }, { "grains", 0.8f }, { "grainSize", 0.03f }, { "grainDensity", 0.9f },
            { "grainScatter", 0.7f }, { "grainPitch", 12.0f }, { "width", 1.6f } } },
        { "Trance gate", "on a pad: the classic sixteenth gate",
          withPattern ({ { "morph", -0.7f }, { "rhythmRate", 3.0f }, { "rhythmGate", 0.55f }, { "rhythmDecay", 0.0f },
                         { "rhythmChance", 0.0f } }, "Trance") },
        { "Halftime breath", "on a pad: slow breathing pulses",
          withPattern ({ { "morph", -0.6f }, { "rhythmRate", 1.0f }, { "rhythmGate", 0.7f }, { "rhythmDecay", 0.4f },
                         { "rhythmChance", 0.0f } }, "Halftime") },
        { "Drums sing the voice", "LAB: pick the voice as Source B",
          { { "morph", 0.3f }, { "soften", 0.3f }, { "smear", 0.2f }, { "tune", 0.2f }, { "grains", 0.0f }, { "labBlend", 0.85f },
            { "labFollow", 0.2f } } },
        { "Colour of B", "LAB: this sound takes the colour of Source B",
          { { "morph", 0.3f }, { "grains", 0.0f }, { "labBlend", 0.45f }, { "labFollow", 0.3f } } },
        { "Talking pad", "LAB on a pad: it plays only when B plays",
          { { "morph", 0.5f }, { "smear", 0.3f }, { "labBlend", 0.35f }, { "labFollow", 0.9f } } },
        { "Slow bloom", "EVOLVE: melts over 16 bars, then comes back",
          { { "morph", 0.0f }, { "soften", 0.8f }, { "smear", 0.7f }, { "tune", 0.7f }, { "evolveOn", 1.0f }, { "evolveLength", 4.0f },
            { "evolveShape", 2.0f }, { "evolveTarget", 0.0f }, { "evolveAmount", 1.0f } } },
        { "Breathing cloud", "EVOLVE: the grains grow and shrink every 2 bars",
          { { "morph", 0.8f }, { "grains", 0.2f }, { "grainDensity", 0.7f }, { "evolveOn", 1.0f }, { "evolveLength", 3.0f },
            { "evolveShape", 3.0f }, { "evolveTarget", 4.0f }, { "evolveAmount", 0.7f } } },
        { "Wandering", "EVOLVE: drifts between the beat and the texture",
          withPattern ({ { "morph", -0.4f }, { "evolveOn", 1.0f }, { "evolveLength", 3.0f }, { "evolveShape", 4.0f },
                         { "evolveTarget", 0.0f }, { "evolveAmount", 1.0f } }, "Dotted") },
        { "Starting point", "the values of a new Morph", {} } };

    return presets;
}

const juce::StringArray& MorphProcessor::generateStyles()
{
    static const juce::StringArray styles { "Any", "Pad", "Choir", "Cloud", "Chop", "Glitch", "Lab", "Evolving" };
    return styles;
}

const juce::StringArray& MorphProcessor::presetKeeps()
{
    static const juce::StringArray keeps { "key", "quality" };
    return keeps;
}

// Ogni stile ha i suoi confini; dentro, tutto a caso. Il nome: un aggettivo e una cosa ("Molten Halo")
EffectPresets::Factory MorphProcessor::generate (const juce::String& wanted, juce::Random& random)
{
    auto style = generateStyles().contains (wanted) ? wanted : juce::String ("Any");

    if (style == "Any")
        style = generateStyles()[1 + random.nextInt (generateStyles().size() - 1)];

    const auto between = [&random] (float low, float high) { return low + (high - low) * random.nextFloat(); };
    const auto pick = [&random] (std::initializer_list<float> choices) { return *(choices.begin() + random.nextInt ((int) choices.size())); };
    const auto chance = [&random] (float p) { return random.nextFloat() < p; };

    Values values;
    const auto set = [&values] (const char* id, float value) { values.push_back ({ id, value }); };

    // La parte del pad, che hanno quasi tutti
    const auto texture = [&] (float morphLow, float morphHigh)
    {
        set ("morph", between (morphLow, morphHigh));
        set ("soften", between (0.5f, 1.0f));
        set ("smear", between (0.4f, 0.9f));
        set ("tune", between (0.4f, 0.9f));
        set ("scale", pick ({ 0.0f, 1.0f, 2.0f, 5.0f, 7.0f, 8.0f, 9.0f }));
        set ("grains", between (0.05f, 0.4f));
        set ("grainSize", between (0.12f, 0.4f));
        set ("grainDensity", between (0.3f, 0.6f));
        set ("grainScatter", between (0.2f, 0.5f));
        set ("grainPitch", pick ({ 0.0f, 0.0f, 12.0f, -12.0f }));
        set ("width", between (1.0f, 1.6f));
    };

    // La parte del ritmo: un disegno pronto (o a caso, più probabile sui tempi forti)
    const auto rhythm = [&] (float morphLow, float morphHigh, std::initializer_list<float> rateChoices)
    {
        set ("morph", -between (morphLow, morphHigh));
        set ("rhythmRate", pick (rateChoices));
        set ("rhythmGate", between (0.25f, 0.7f));
        set ("rhythmDecay", between (0.1f, 0.6f));
        set ("rhythmPitch", pick ({ 0.0f, 0.0f, 0.0f, 12.0f, -12.0f, 7.0f, 24.0f }));
        set ("rhythmChance", between (0.05f, 0.35f));

        if (chance (0.6f))
        {
            const auto& patterns = rhythmPatterns();
            addPattern (values, patterns[(size_t) (2 + random.nextInt ((int) patterns.size() - 2))].first); // non Broken, non Straight
        }
        else
        {
            for (int i = 0; i < numSteps; ++i)
                set (("rstep" + juce::String (i + 1)).toRawUTF8(), i == 0 || random.nextFloat() < (i % 4 == 0 ? 0.7f : i % 2 == 0 ? 0.5f : 0.3f) ? 1.0f : 0.0f);
        }
    };

    if (style == "Pad")
    {
        texture (0.6f, 1.0f);

        if (chance (0.4f))
        {
            set ("evolveOn", 1.0f);
            set ("evolveLength", pick ({ 3.0f, 4.0f }));
            set ("evolveShape", pick ({ 2.0f, 4.0f }));
            set ("evolveTarget", 0.0f);
            set ("evolveAmount", -between (0.3f, 0.5f));
        }
    }
    else if (style == "Choir")
    {
        set ("morph", between (0.7f, 1.0f));
        set ("soften", between (0.8f, 1.0f));
        set ("smear", between (0.4f, 0.7f));
        set ("tune", between (0.75f, 1.0f));
        set ("scale", pick ({ 7.0f, 8.0f, 9.0f, 0.0f, 1.0f }));
        set ("grains", between (0.2f, 0.5f));
        set ("grainSize", between (0.2f, 0.5f));
        set ("grainDensity", between (0.5f, 0.8f));
        set ("grainScatter", between (0.2f, 0.4f));
        set ("grainPitch", pick ({ 0.0f, 0.0f, 12.0f }));
        set ("grainReverse", chance (0.3f) ? 1.0f : 0.0f);
        set ("width", between (1.3f, 1.8f));
    }
    else if (style == "Cloud")
    {
        set ("morph", between (0.8f, 1.0f));
        set ("soften", between (0.4f, 0.8f));
        set ("smear", between (0.3f, 0.7f));
        set ("tune", between (0.2f, 0.6f));
        set ("scale", pick ({ 5.0f, 6.0f, 9.0f, 0.0f }));
        set ("grains", between (0.7f, 1.0f));
        set ("grainSize", chance (0.5f) ? between (0.02f, 0.08f) : between (0.15f, 0.5f));
        set ("grainDensity", between (0.6f, 1.0f));
        set ("grainScatter", between (0.5f, 1.0f));
        set ("grainPitch", pick ({ 0.0f, 12.0f, -12.0f, 7.0f, 5.0f, -5.0f }));
        set ("grainReverse", chance (0.5f) ? 1.0f : 0.0f);
        set ("width", between (1.4f, 2.0f));
    }
    else if (style == "Chop")
    {
        rhythm (0.5f, 0.85f, { 2.0f, 3.0f, 3.0f, 4.0f });
    }
    else if (style == "Glitch")
    {
        rhythm (0.85f, 1.0f, { 3.0f, 4.0f, 5.0f });
        set ("rhythmGate", between (0.1f, 0.4f));
        set ("rhythmDecay", between (0.3f, 0.8f));
        set ("rhythmPitch", (float) (random.nextInt (49) - 24));
        set ("rhythmChance", between (0.5f, 0.9f));
    }
    else if (style == "Lab")
    {
        texture (0.3f, 0.8f);
        set ("labBlend", between (0.3f, 0.95f));
        set ("labFollow", between (0.3f, 0.9f));
    }
    else // Evolving
    {
        texture (0.2f, 0.6f);
        const auto target = (float) random.nextInt (5);
        set ("evolveOn", 1.0f);
        set ("evolveLength", (float) (2 + random.nextInt (4)));
        set ("evolveShape", (float) random.nextInt (5));
        set ("evolveTarget", target);
        set ("evolveAmount", between (0.5f, 1.0f) * (target == 0.0f && chance (0.3f) ? -1.0f : 1.0f));
    }

    // L'ultimo valore scritto per un parametro vince (Glitch riscrive quelli del ritmo)
    Values unique;

    for (auto it = values.rbegin(); it != values.rend(); ++it)
        if (std::none_of (unique.begin(), unique.end(), [&it] (const auto& v) { return v.first == it->first; }))
            unique.push_back (*it);

    static const juce::StringArray adjectives { "Molten", "Hollow", "Liquid", "Broken", "Frozen", "Velvet", "Static", "Ghost", "Drifting",
                                                "Burning", "Glass", "Rusted", "Neon", "Silent", "Shattered", "Distant", "Violet", "Sunken" };
    static const juce::StringArray things { "Choir", "Cloud", "Engine", "Tide", "Signal", "Bloom", "Machine", "Echo", "Pulse", "Dust",
                                            "Halo", "Circuit", "Rain", "Orbit", "Mirror", "Swarm", "Bells", "Lantern" };
    const auto name = adjectives[random.nextInt (adjectives.size())] + " " + things[random.nextInt (things.size())];
    return { name, "generated: " + style, unique };
}

void MorphProcessor::applyPreset (const EffectPresets::Factory& preset)
{
    EffectPresets::apply (parameters, preset, presetKeeps());
}

juce::String MorphProcessor::getGenerateStyle() const
{
    const auto style = parameters.state.getProperty (styleProperty).toString();
    return generateStyles().contains (style) ? style : juce::String ("Any");
}

void MorphProcessor::setGenerateStyle (const juce::String& style)
{
    parameters.state.setProperty (styleProperty, style, nullptr);
}

const juce::StringArray& MorphProcessor::keyNames()
{
    static const juce::StringArray names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names;
}

const juce::StringArray& MorphProcessor::scaleNames()
{
    static const juce::StringArray names { "Minor", "Major", "Dorian", "Phrygian", "Harmonic minor", "Pentatonic minor",
                                           "Pentatonic major", "Minor chord", "Major chord", "Fifths", "Root only", "Chromatic" };
    return names;
}

int MorphProcessor::hopFor (int quality)
{
    return quality <= 0 ? 512 : quality == 1 ? 256 : 128;
}

MorphProcessor::Amounts MorphProcessor::amountsFor (float morphValue, float softenValue, float smearValue, float tuneValue, bool frozen,
                                                    float grainsValue)
{
    // Verso TEXTURE: prima gli attacchi si ammorbidiscono, poi il suono si spalma, per ultimo si intona
    const auto t = std::max (0.0f, morphValue);
    Amounts a;
    a.soften = softenValue * smoothStep (0.0f, 0.45f, t);
    a.smear = smearValue * smoothStep (0.1f, 0.75f, t);
    a.tune = tuneValue * smoothStep (0.35f, 1.0f, t);
    a.wet = std::max (smoothStep (0.0f, 0.3f, t), frozen ? 1.0f : 0.0f);
    a.grains = grainsValue * std::max (smoothStep (0.45f, 0.95f, t), frozen ? 1.0f : 0.0f);
    return a;
}

MorphProcessor::MorphProcessor() : SolEffect ("Morph", createLayout())
{
    morph = parameters.getRawParameterValue ("morph");
    soften = parameters.getRawParameterValue ("soften");
    smear = parameters.getRawParameterValue ("smear");
    tune = parameters.getRawParameterValue ("tune");
    key = parameters.getRawParameterValue ("key");
    scale = parameters.getRawParameterValue ("scale");
    freeze = parameters.getRawParameterValue ("freeze");
    quality = parameters.getRawParameterValue ("quality");
    mix = parameters.getRawParameterValue ("mix");
    width = parameters.getRawParameterValue ("width");
    output = parameters.getRawParameterValue ("output");
    grains = parameters.getRawParameterValue ("grains");
    grainSize = parameters.getRawParameterValue ("grainSize");
    grainDensity = parameters.getRawParameterValue ("grainDensity");
    grainScatter = parameters.getRawParameterValue ("grainScatter");
    grainPitch = parameters.getRawParameterValue ("grainPitch");
    grainReverse = parameters.getRawParameterValue ("grainReverse");
    rhythmRate = parameters.getRawParameterValue ("rhythmRate");
    rhythmGate = parameters.getRawParameterValue ("rhythmGate");
    rhythmDecay = parameters.getRawParameterValue ("rhythmDecay");
    rhythmPitch = parameters.getRawParameterValue ("rhythmPitch");
    rhythmChance = parameters.getRawParameterValue ("rhythmChance");

    for (size_t i = 0; i < rhythmSteps.size(); ++i)
        rhythmSteps[i] = parameters.getRawParameterValue ("rstep" + juce::String (i + 1));

    labBlend = parameters.getRawParameterValue ("labBlend");
    labFollow = parameters.getRawParameterValue ("labFollow");
    evolveOn = parameters.getRawParameterValue ("evolveOn");
    evolveLength = parameters.getRawParameterValue ("evolveLength");
    evolveShape = parameters.getRawParameterValue ("evolveShape");
    evolveTarget = parameters.getRawParameterValue ("evolveTarget");
    evolveAmount = parameters.getRawParameterValue ("evolveAmount");

    sourceFifo.assign ((size_t) fftSize, 0.0f);
    sourceData.assign ((size_t) fftSize * 2, 0.0f);
    sums.assign ((size_t) numBins + 1, 0.0f);

    for (auto* data : { &sourceMagnitude, &sourceEnvelope, &labMagnitude, &labEnvelope, &labTarget })
        data->assign ((size_t) numBins, 0.0f);

    grainWindow.resize (1025);

    for (size_t n = 0; n < grainWindow.size(); ++n)
        grainWindow[n] = 0.5f - 0.5f * std::cos (twoPi * (float) n / 1024.0f);

    window.resize ((size_t) fftSize);

    for (int n = 0; n < fftSize; ++n)
        window[(size_t) n] = 0.5f - 0.5f * std::cos (twoPi * (float) n / (float) fftSize);

    for (size_t c = 0; c < 2; ++c)
    {
        inFifo[c].assign ((size_t) fftSize, 0.0f);
        outFifo[c].assign ((size_t) fftSize, 0.0f);
        accumulator[c].assign ((size_t) fftSize * 2, 0.0f);
        spectrum[c].assign ((size_t) fftSize * 2, 0.0f);
        dryRing[c].assign ((size_t) fftSize * 2, 0.0f);
        smoothed[c].assign ((size_t) numBins, 0.0f);
        held[c].assign ((size_t) numBins, 0.0f);
        phases[c].assign ((size_t) numBins, 0.0f);
        tunedPhases[c].assign ((size_t) numBins, 0.0f);
    }

    gathered.assign ((size_t) numBins, 0.0f);
    targetBin.assign ((size_t) numBins, 0);
    targetAdvance.assign ((size_t) numBins, 0.0f);
}

juce::AudioProcessorValueTreeState::ParameterLayout MorphProcessor::createLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Attributes = juce::AudioParameterFloatAttributes;

    const auto percent = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; });
    const auto signedAmount = Attributes().withStringFromValueFunction ([] (float value, int)
    {
        const auto amount = juce::roundToInt (value * 100.0f);
        return amount == 0 ? juce::String ("0") : amount > 0 ? "Texture " + juce::String (amount) : "Rhythm " + juce::String (-amount);
    });
    const auto decibels = Attributes().withStringFromValueFunction ([] (float value, int)
    {
        return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB";
    });

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto id = [] (const char* name) { return juce::ParameterID { name, 1 }; };

    layout.add (std::make_unique<Float> (id ("morph"), "Morph", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedAmount),
                std::make_unique<Float> (id ("soften"), "Soften", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent),
                std::make_unique<Float> (id ("smear"), "Smear", juce::NormalisableRange<float> (0.0f, 1.0f), 0.6f, percent),
                std::make_unique<Float> (id ("tune"), "Tune", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent),
                std::make_unique<Choice> (id ("key"), "Key", keyNames(), 0),
                std::make_unique<Choice> (id ("scale"), "Scale", scaleNames(), 0),
                std::make_unique<juce::AudioParameterBool> (id ("freeze"), "Freeze", false),
                std::make_unique<Choice> (id ("quality"), "Quality", juce::StringArray { "Eco", "Normal", "High" }, 1),
                std::make_unique<Float> (id ("mix"), "Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                std::make_unique<Float> (id ("width"), "Width", juce::NormalisableRange<float> (0.0f, 2.0f), 1.0f, percent),
                std::make_unique<Float> (id ("output"), "Output", juce::NormalisableRange<float> (-24.0f, 12.0f), 0.0f, decibels));

    // GRAINS
    juce::NormalisableRange<float> size (0.02f, 0.8f);
    size.setSkewForCentre (0.15f);
    layout.add (std::make_unique<Float> (id ("grains"), "Grains", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("grainSize"), "Grain size", size, 0.15f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 1000.0f)) + " ms"; })),
                std::make_unique<Float> (id ("grainDensity"), "Grain density", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("grainScatter"), "Grain scatter", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Float> (id ("grainPitch"), "Grain pitch", juce::NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto st = juce::roundToInt (value);
                                             return (st > 0 ? "+" : "") + juce::String (st) + " st";
                                         })),
                std::make_unique<juce::AudioParameterBool> (id ("grainReverse"), "Grain reverse", false));

    // RHYTHM
    juce::StringArray rateNames;

    for (int i = 0; i < numRates; ++i)
        rateNames.add (rateName (i));

    layout.add (std::make_unique<Choice> (id ("rhythmRate"), "Rhythm rate", rateNames, 3),
                std::make_unique<Float> (id ("rhythmGate"), "Rhythm gate", juce::NormalisableRange<float> (0.05f, 1.0f), 0.45f, percent),
                std::make_unique<Float> (id ("rhythmDecay"), "Rhythm decay", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("rhythmPitch"), "Rhythm pitch", juce::NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto st = juce::roundToInt (value);
                                             return (st > 0 ? "+" : "") + juce::String (st) + " st";
                                         })),
                std::make_unique<Float> (id ("rhythmChance"), "Rhythm chance", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent));

    const auto& broken = rhythmPatterns().front().second;

    for (int i = 0; i < numSteps; ++i)
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "rstep" + juce::String (i + 1), 1 }, "Rhythm step " + juce::String (i + 1),
                                                                broken[(size_t) i]));

    // LAB, EVOLVE
    layout.add (std::make_unique<Float> (id ("labBlend"), juce::String::fromUTF8 ("Lab A \xe2\x86\x94 B"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.6f, percent),
                std::make_unique<Float> (id ("labFollow"), "Lab follow", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<juce::AudioParameterBool> (id ("evolveOn"), "Evolve", false),
                std::make_unique<Choice> (id ("evolveLength"), "Evolve length", evolveLengthNames(), 4),
                std::make_unique<Choice> (id ("evolveShape"), "Evolve shape", evolveShapeNames(), 0),
                std::make_unique<Choice> (id ("evolveTarget"), "Evolve target", evolveTargetNames(), 0),
                std::make_unique<Float> (id ("evolveAmount"), "Evolve amount", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.8f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = juce::roundToInt (value * 100.0f);
                                             return (amount > 0 ? "+" : "") + juce::String (amount) + " %";
                                         })));
    return layout;
}

void MorphProcessor::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    hop = hopFor (juce::roundToInt (quality->load()));
    inLatency = fftSize - hop;
    scaleFactor = (float) hop / (0.375f * (float) fftSize);
    setLatencySamples (fftSize);
    mappedKey = mappedScale = -1;

    smoothWet.reset (sampleRate, 0.05);
    smoothMix.reset (sampleRate, 0.03);
    smoothOutput.reset (sampleRate, 0.03);
    smoothWidth.reset (sampleRate, 0.05);
    smoothWet.setCurrentAndTargetValue (0.0f);
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setCurrentAndTargetValue (width->load());
    smoothGrains.reset (sampleRate, 0.1);
    smoothGrains.setCurrentAndTargetValue (0.0f);

    auto size = 1;

    while (size < (int) (4.0 * sampleRate))
        size <<= 1;

    for (auto& line : capture)
        line.assign ((size_t) size, 0.0f);

    captureMask = size - 1;

    size = 1;

    while (size < (int) (6.0 * sampleRate))
        size <<= 1;

    for (auto& line : rhythmRing)
        line.assign ((size_t) size, 0.0f);

    rhythmMask = size - 1;
    smoothRhythm.reset (sampleRate, 0.05);
    smoothRhythm.setCurrentAndTargetValue (std::max (0.0f, -morph->load()));
    reset();
}

void MorphProcessor::reset()
{
    for (size_t c = 0; c < 2; ++c)
        for (auto* data : { &inFifo[c], &outFifo[c], &accumulator[c], &dryRing[c], &smoothed[c], &held[c] })
            std::fill (data->begin(), data->end(), 0.0f);

    rover = inLatency;
    dryWrite = 0;
    wasFrozen = false;

    for (auto& line : capture)
        std::fill (line.begin(), line.end(), 0.0f);

    for (auto& grain : grainList)
        grain.active = false;

    captureWrite = 0;
    untilGrain = 0;

    for (auto& line : rhythmRing)
        std::fill (line.begin(), line.end(), 0.0f);

    rhythmWrite = 0;
    lastStepIndex = std::numeric_limits<juce::int64>::min();
    lastHitStart = -1;
    freeBeats = 0.0;
    hit.active = false;
    stepShown.store (-1);

    std::fill (sourceFifo.begin(), sourceFifo.end(), 0.0f);
    std::fill (sourceEnvelope.begin(), sourceEnvelope.end(), 0.0f);
    sourceLevel = sourcePeak = 0.0f;
    followGain = 1.0f;
}

//==============================================================================

Sidechain::Request MorphProcessor::request() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), Sidechain::Tap::postEffects };
}

void MorphProcessor::setLabSource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> MorphProcessor::getLabSource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void MorphProcessor::readSource()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
}

void MorphProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readSource();
}

namespace
{
    // Il colore di uno spettro: ogni frequenza con la media di quelle vicine (più larga in alto, come l'orecchio)
    void envelopeOf (const std::vector<float>& magnitude, std::vector<float>& sums, std::vector<float>& envelope)
    {
        const auto bins = (int) magnitude.size();
        sums[0] = 0.0f;

        for (int k = 0; k < bins; ++k)
            sums[(size_t) k + 1] = sums[(size_t) k] + magnitude[(size_t) k] * magnitude[(size_t) k];

        for (int k = 0; k < bins; ++k)
        {
            const auto w = std::max (2, k / 6);
            const auto low = std::max (0, k - w), high = std::min (bins - 1, k + w);
            envelope[(size_t) k] = std::sqrt (std::max (0.0f, sums[(size_t) high + 1] - sums[(size_t) low]) / (float) (high - low + 1));
        }
    }

    float levelOf (const std::vector<float>& magnitude)
    {
        auto sum = 0.0f;

        for (const auto m : magnitude)
            sum += m * m;

        return std::sqrt (sum);
    }
}

// LAB: lo spettro di B in questo passo, il suo colore, quanto è forte; Follow: il volume che ne segue
void MorphProcessor::analyseSource()
{
    for (int n = 0; n < fftSize; ++n)
        sourceData[(size_t) n] = sourceFifo[(size_t) n] * window[(size_t) n];

    std::fill (sourceData.begin() + fftSize, sourceData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (sourceData.data(), true);
    std::copy (sourceData.begin(), sourceData.begin() + numBins, sourceMagnitude.begin());
    std::copy (sourceFifo.begin() + hop, sourceFifo.end(), sourceFifo.begin());

    sourceLevel = levelOf (sourceMagnitude);
    envelopeOf (sourceMagnitude, sums, labEnvelope);

    for (size_t k = 0; k < (size_t) numBins; ++k)
        sourceEnvelope[k] += (labEnvelope[k] - sourceEnvelope[k]) * 0.5f;

    const auto hopSeconds = (float) hop / (float) sampleRate;
    sourcePeak = std::max (sourceLevel, sourcePeak * std::exp (-hopSeconds / 2.0f));
    const auto follower = sourcePeak > silent ? sourceLevel / sourcePeak : 0.0f;
    const auto wanted = 1.0f - labFollowNow + labFollowNow * follower;
    followGain += (wanted - followGain) * (1.0f - std::exp (-hopSeconds / (wanted > followGain ? 0.005f : 0.08f)));
}

// LAB su uno spettro del suono: prende il colore di B, poi (oltre il 60 %) le frequenze di B, col volume del suono
void MorphProcessor::colourFrame (int channel)
{
    auto& data = spectrum[(size_t) channel];

    for (int k = 0; k < numBins; ++k)
    {
        const auto re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
        labMagnitude[(size_t) k] = std::sqrt (re * re + im * im);
    }

    const auto level = levelOf (labMagnitude);
    const auto both = level > silent && sourceLevel > silent;
    envelopeOf (labMagnitude, sums, labEnvelope);
    auto energy = 0.0f;

    for (size_t k = 0; k < (size_t) numBins; ++k)
    {
        auto target = labMagnitude[k];

        if (both && labColour > 0.0f)
        {
            const auto ratio = (sourceEnvelope[k] / sourceLevel) / std::max (1.0e-9f, labEnvelope[k] / level);
            target *= std::pow (juce::jlimit (0.01f, 100.0f, ratio), labColour);
        }

        if (both && labSwap > 0.0f)
        {
            const auto fromB = sourceMagnitude[k] * level / sourceLevel;
            target = std::exp ((1.0f - labSwap) * std::log (target + 1.0e-9f) + labSwap * std::log (fromB + 1.0e-9f));
        }

        labTarget[k] = target;
        energy += target * target;
    }

    // Lo stesso volume di prima (il colore sposta, non alza), per quanto dice Follow
    const auto gain = (energy > 1.0e-12f ? juce::jlimit (0.05f, 20.0f, level / std::sqrt (energy)) : 1.0f) * followGain;

    for (int k = 0; k < numBins; ++k)
    {
        const auto m = labMagnitude[(size_t) k], target = labTarget[(size_t) k] * gain;

        if (m > 1.0e-9f)
        {
            data[(size_t) (2 * k)] *= target / m;
            data[(size_t) (2 * k + 1)] *= target / m;
        }
        else if (target > 1.0e-6f)
        {
            const auto phase = juce::MathConstants<float>::pi * nextRandom();
            data[(size_t) (2 * k)] = target * std::cos (phase);
            data[(size_t) (2 * k + 1)] = target * std::sin (phase);
        }
    }
}

// Un passo nuovo: se è acceso parte un colpo (da adesso, o con Chance: salta, ripete quello prima, sale d'ottava)
void MorphProcessor::startHit (int step, double stepSamples, const RhythmAmounts& amounts)
{
    if (rhythmSteps[(size_t) step]->load() < 0.5f)
        return;

    const auto now = rhythmWrite - fftSize; // il campione che esce adesso (in ritardo come il resto)
    const auto chance = rhythmChance->load() * amounts.late;
    const auto roll = (nextRandom() + 1.0f) * 0.5f;
    auto start = now;
    auto extra = 0.0f;

    if (roll < chance * 0.3f)
        return;

    if (roll < chance * 0.7f && lastHitStart >= 0 && now - lastHitStart < (juce::int64) rhythmMask - (juce::int64) (stepSamples * 2.0) - 8192)
        start = lastHitStart;
    else if (roll < chance)
        extra = 12.0f;

    if (start == now)
        lastHitStart = now;

    hit.active = true;
    hit.start = start;
    hit.read = (double) start;
    hit.age = 0;
    hit.length = std::max (64, (int) (rhythmGate->load() * stepSamples));
    hit.pitch = rhythmPitch->load() * amounts.late + extra;
    hit.decay = rhythmDecay->load() * amounts.late;
}

// Un grano nuovo: da quanto indietro (Scatter), quanto lungo (Size), a che altezza (Pitch, e un po' a caso), dove
// (a caso fra sinistra e destra), magari al contrario
void MorphProcessor::spawnGrain()
{
    for (auto& grain : grainList)
    {
        if (grain.active)
            continue;

        const auto scatter = grainScatter->load();
        const auto random01 = [this] { return (nextRandom() + 1.0f) * 0.5f; };
        const auto ratio = std::pow (2.0, (grainPitch->load() + scatter * 0.3f * nextRandom()) / 12.0);
        grain.length = std::max (16, (int) (grainSize->load() * (float) sampleRate));
        const auto span = grain.length * ratio;
        const auto back = std::min ((double) captureMask - span - 4.0, span + 64.0 + scatter * random01() * 2.0 * sampleRate);
        grain.reverse = grainReverse->load() >= 0.5f && random01() < 0.5f;
        grain.position = captureWrite - back + (grain.reverse ? span : 0.0);
        grain.step = grain.reverse ? -ratio : ratio;
        grain.age = 0;

        const auto pan = juce::jlimit (-1.0f, 1.0f, nextRandom() * (0.3f + 0.7f * scatter));
        grain.left = std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
        grain.right = std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
        grain.active = true;
        return;
    }
}

void MorphProcessor::grainSample (float& left, float& right)
{
    left = right = 0.0f;

    for (auto& grain : grainList)
    {
        if (! grain.active)
            continue;

        const auto index = (int) std::floor (grain.position);
        const auto t = (float) (grain.position - index);
        const auto a = index & captureMask, b = (index + 1) & captureMask;
        const auto shape = grainWindow[(size_t) (grain.age * 1024 / grain.length)];
        const auto l = capture[0][(size_t) a] + (capture[0][(size_t) b] - capture[0][(size_t) a]) * t;
        const auto r = capture[1][(size_t) a] + (capture[1][(size_t) b] - capture[1][(size_t) a]) * t;
        left += l * shape * grain.left * 1.41f;
        right += r * shape * grain.right * 1.41f;
        grain.position += grain.step;

        if (++grain.age >= grain.length)
            grain.active = false;
    }
}

float MorphProcessor::nextRandom()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float) ((double) seed / 4294967296.0) * 2.0f - 1.0f;
}

// Per ogni frequenza dello spettro: la nota più vicina della scala, dove finisce e di quanto gira la sua fase
void MorphProcessor::mapScale()
{
    mappedKey = juce::roundToInt (key->load());
    mappedScale = juce::jlimit (0, (int) scaleIntervals().size() - 1, juce::roundToInt (scale->load()));
    std::array<bool, 12> allowed {};

    for (const auto interval : scaleIntervals()[(size_t) mappedScale])
        allowed[(size_t) ((mappedKey + interval) % 12)] = true;

    std::fill (targetAdvance.begin(), targetAdvance.end(), 0.0f);

    for (int k = 0; k < numBins; ++k)
    {
        const auto hertz = (double) k * sampleRate / fftSize;
        targetBin[(size_t) k] = k;

        if (hertz < 40.0)
            continue;

        const auto exact = 69.0 + 12.0 * std::log2 (hertz / 440.0);
        auto best = juce::roundToInt (exact);
        auto bestDistance = 100.0;

        for (int note = juce::roundToInt (exact) - 7; note <= juce::roundToInt (exact) + 7; ++note)
            if (allowed[(size_t) ((note % 12 + 12) % 12)] && std::abs (note - exact) < bestDistance)
            {
                best = note;
                bestDistance = std::abs (note - exact);
            }

        const auto noteHertz = 440.0 * std::pow (2.0, (best - 69) / 12.0);
        const auto bin = juce::jlimit (1, numBins - 2, juce::roundToInt (noteHertz * fftSize / sampleRate));
        targetBin[(size_t) k] = bin;
        targetAdvance[(size_t) bin] = (float) std::fmod (juce::MathConstants<double>::twoPi * noteHertz * hop / sampleRate,
                                                         juce::MathConstants<double>::twoPi);
    }
}

void MorphProcessor::processFrame (int channel, const Amounts& a, bool frozenNow)
{
    const auto c = (size_t) channel;
    auto& data = spectrum[c];
    std::fill (data.begin(), data.end(), 0.0f);

    for (int n = 0; n < fftSize; ++n)
        data[(size_t) n] = inFifo[c][(size_t) n] * window[(size_t) n];

    fft.performRealOnlyForwardTransform (data.data(), true);

    if (labActive)
        colourFrame (channel);

    const auto hopSeconds = (float) hop / (float) sampleRate;
    const auto rise = 1.0f - std::exp (-hopSeconds / (0.002f + 0.45f * std::pow (a.soften, 1.5f)));
    const auto fall = 1.0f - std::exp (-hopSeconds / (0.002f + 6.0f * a.smear * a.smear));
    const auto loose = juce::jlimit (0.0f, 1.0f, a.smear * 1.4f + (frozenNow ? 1.0f : 0.0f)); // quanto le fasi si sciolgono
    const auto jitter = a.smear * juce::MathConstants<float>::pi;
    auto& sm = smoothed[c];
    auto& hold = held[c];
    auto& phase = phases[c];
    auto& tuned = tunedPhases[c];

    if (frozenNow && ! wasFrozen)
        hold = sm;

    if (a.tune > 0.0f)
        std::fill (gathered.begin(), gathered.end(), 0.0f);

    // Le ampiezze: salgono piano (Soften) e scendono piano (Smear); con Freeze restano quelle di quel momento
    for (int k = 0; k < numBins; ++k)
    {
        const auto re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
        const auto raw = std::sqrt (re * re + im * im);
        auto& level = sm[(size_t) k];
        level += (raw - level) * (raw > level ? rise : fall);

        if (a.tune > 0.0f)
        {
            const auto m = frozenNow ? hold[(size_t) k] : level;
            gathered[(size_t) targetBin[(size_t) k]] += m * m;
        }

        if (channel == 0)
        {
            static thread_local std::array<float, numBands> inBands, outBands;

            if (k == 0)
            {
                inBands.fill (0.0f);
                outBands.fill (0.0f);
            }

            const auto hertz = (float) k * (float) sampleRate / (float) fftSize;

            if (hertz >= 40.0f && hertz < 16000.0f)
            {
                const auto band = juce::jlimit (0, numBands - 1, (int) (std::log2 (hertz / 40.0f) / std::log2 (400.0f) * numBands));
                inBands[(size_t) band] = std::max (inBands[(size_t) band], raw);
                outBands[(size_t) band] = std::max (outBands[(size_t) band], frozenNow ? hold[(size_t) k] : level);
            }

            if (k == numBins - 1)
            {
                const auto full = (float) fftSize * 0.25f;

                for (size_t b = 0; b < (size_t) numBands; ++b)
                {
                    auto shown = [full] (float magnitude) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (magnitude / full, -80.0f) + 80.0f) / 80.0f); };
                    bandsIn[b].store (std::max (shown (inBands[b]), bandsIn[b].load() * 0.85f));
                    bandsOut[b].store (std::max (shown (outBands[b]), bandsOut[b].load() * 0.85f));
                }
            }
        }
    }

    // Le fasi: quelle vere, o (Smear, Freeze) quelle che girano da sole, un po' a caso; le note di Tune girano pure
    for (int k = 0; k < numBins; ++k)
    {
        const auto re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
        const auto m = frozenNow ? hold[(size_t) k] : sm[(size_t) k];
        auto outRe = 0.0f, outIm = 0.0f;

        if (loose < 1.0f)
        {
            const auto raw = std::sqrt (re * re + im * im);
            const auto ratio = raw > 1.0e-9f ? m / raw : 0.0f;
            outRe = re * ratio * (1.0f - loose);
            outIm = im * ratio * (1.0f - loose);
        }

        auto& p = phase[(size_t) k];
        p = wrap (p + twoPi * (float) k * (float) hop / (float) fftSize + jitter * nextRandom());

        if (loose > 0.0f)
        {
            outRe += m * loose * std::cos (p);
            outIm += m * loose * std::sin (p);
        }

        if (a.tune > 0.0f)
        {
            auto& t = tuned[(size_t) k];
            t = wrap (t + targetAdvance[(size_t) k]);
            const auto note = std::sqrt (gathered[(size_t) k]);
            outRe = outRe * (1.0f - a.tune) + note * a.tune * std::cos (t);
            outIm = outIm * (1.0f - a.tune) + note * a.tune * std::sin (t);
        }

        data[(size_t) (2 * k)] = outRe;
        data[(size_t) (2 * k + 1)] = (k == 0 || k == numBins - 1) ? 0.0f : outIm;
    }

    fft.performRealOnlyInverseTransform (data.data());

    auto& acc = accumulator[c];

    for (int n = 0; n < fftSize; ++n)
        acc[(size_t) n] += data[(size_t) n] * window[(size_t) n] * scaleFactor;

    std::copy (acc.begin(), acc.begin() + hop, outFifo[c].begin());
    std::copy (acc.begin() + hop, acc.begin() + fftSize, acc.begin());
    std::fill (acc.begin() + (fftSize - hop), acc.begin() + fftSize, 0.0f);
    std::copy (inFifo[c].begin() + hop, inFifo[c].end(), inFifo[c].begin());
}

void MorphProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    // Quality: un passo più fitto o più largo (cambia il ritardo, la memoria riparte)
    if (const auto wanted = hopFor (juce::roundToInt (quality->load())); wanted != hop)
    {
        hop = wanted;
        inLatency = fftSize - hop;
        scaleFactor = (float) hop / (0.375f * (float) fftSize);
        mappedKey = -1;
        reset();
    }

    if (juce::roundToInt (key->load()) != mappedKey || juce::roundToInt (scale->load()) != mappedScale)
        mapScale();

    // Il tempo del brano (per RHYTHM ed EVOLVE)
    auto bpm = 120.0, ppq = 0.0, barBeats = 4.0;
    auto playing = false;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                bpm = juce::jlimit (20.0, 999.0, *songBpm);

            if (const auto songPpq = position->getPpqPosition())
                ppq = *songPpq;

            if (const auto signature = position->getTimeSignature(); signature && signature->numerator > 0 && signature->denominator > 0)
                barBeats = signature->numerator * 4.0 / signature->denominator;

            playing = position->getIsPlaying();
        }

    // EVOLVE: dove è la curva (a tempo col brano, o da sola se è fermo) e quanto sposta la manopola che muove
    auto moved = 0.0f;

    if (evolveOn->load() >= 0.5f)
    {
        const auto turns = (playing ? ppq : freeBeats) / (evolveBars (juce::roundToInt (evolveLength->load())) * barBeats);
        const auto cycle = (juce::int64) std::floor (turns);
        const auto phase = turns - (double) cycle;
        moved = evolveAmount->load() * evolveCurve (juce::roundToInt (evolveShape->load()), phase, cycle);
        evolvePhaseShown.store ((float) phase);
    }
    else
    {
        evolvePhaseShown.store (-1.0f);
    }

    const auto target = juce::roundToInt (evolveTarget->load());
    auto evolved = [moved, target] (int which, float value, float low, float high)
    {
        return which == target ? juce::jlimit (low, high, value + moved) : value;
    };

    const auto morphNow = evolved (0, morph->load(), -1.0f, 1.0f);
    const auto blendNow = evolved (1, labBlend->load(), 0.0f, 1.0f);
    morphShown.store (morphNow);

    // LAB: B c'è (il motore lo passa nei canali 2 e 3)?
    const auto* sourceLeft = buffer.getNumChannels() >= 4 && sourceKind.load() != (int) Sidechain::Kind::none ? buffer.getReadPointer (2) : nullptr;
    const auto* sourceRight = sourceLeft != nullptr ? buffer.getReadPointer (3) : nullptr;
    labFollowNow = labFollow->load();
    labColour = std::min (1.0f, blendNow / 0.6f);
    labSwap = std::max (0.0f, (blendNow - 0.6f) / 0.4f);
    labActive = sourceLeft != nullptr && (blendNow > 0.001f || labFollowNow > 0.001f);
    labShown.store (labActive);

    const auto frozenNow = freeze->load() >= 0.5f;
    amountsNow = amountsFor (morphNow, soften->load(), evolved (2, smear->load(), 0.0f, 1.0f), evolved (3, tune->load(), 0.0f, 1.0f), frozenNow,
                             evolved (4, grains->load(), 0.0f, 1.0f));

    if (labActive)
        amountsNow.wet = std::max (amountsNow.wet, smoothStep (0.0f, 0.15f, std::max (blendNow, labFollowNow)));

    smoothGrains.setTargetValue (amountsNow.grains);
    const auto grainsPerSecond = 3.0f + 60.0f * std::pow (grainDensity->load(), 2.0f);
    const auto grainGain = 1.0f / std::sqrt (std::max (1.0f, grainsPerSecond * grainSize->load()));
    textureShown.store (amountsNow.wet);
    smoothWet.setTargetValue (amountsNow.wet);
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setTargetValue (width->load());

    // RHYTHM: il suono esce in ritardo, il passo è quello di fftSize campioni fa
    const auto beatsPerSample = bpm / 60.0 / sampleRate;
    const auto stepBeats = rateBeats (juce::roundToInt (rhythmRate->load()));
    const auto stepSamples = stepBeats / beatsPerSample;
    smoothRhythm.setTargetValue (std::max (0.0f, -morphNow));
    const auto attack = 1.0f / (0.0015f * (float) sampleRate), release = 1.0f / (0.004f * (float) sampleRate);

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    const auto ringMask = 2 * fftSize - 1;

    for (int i = 0; i < numSamples; ++i)
    {
        inFifo[0][(size_t) rover] = left[i];
        inFifo[1][(size_t) rover] = right[i];
        sourceFifo[(size_t) rover] = sourceLeft != nullptr ? (sourceLeft[i] + sourceRight[i]) * 0.5f : 0.0f;
        auto wetLeft = outFifo[0][(size_t) (rover - inLatency)];
        auto wetRight = outFifo[1][(size_t) (rover - inLatency)];

        // GRAINS: il suono trasformato va nella memoria (non con Freeze: i grani pescano da quello fermo) e i grani
        // nascono e suonano
        if (const auto cloud = smoothGrains.getNextValue(); cloud > 1.0e-4f)
        {
            if (! frozenNow)
            {
                capture[0][(size_t) captureWrite] = wetLeft;
                capture[1][(size_t) captureWrite] = wetRight;
                captureWrite = (captureWrite + 1) & captureMask;
            }

            if (--untilGrain <= 0)
            {
                spawnGrain();
                untilGrain = std::max (1, (int) ((float) sampleRate / grainsPerSecond * (0.5f + (nextRandom() + 1.0f) * 0.5f)));
            }

            float grainLeft, grainRight;
            grainSample (grainLeft, grainRight);
            wetLeft = wetLeft * (1.0f - 0.7f * cloud) + grainLeft * grainGain * cloud;
            wetRight = wetRight * (1.0f - 0.7f * cloud) + grainRight * grainGain * cloud;
        }
        else if (! frozenNow)
        {
            capture[0][(size_t) captureWrite] = wetLeft;
            capture[1][(size_t) captureWrite] = wetRight;
            captureWrite = (captureWrite + 1) & captureMask;
        }

        // Il suono com'era, in ritardo quanto quello trasformato
        dryRing[0][(size_t) dryWrite] = left[i];
        dryRing[1][(size_t) dryWrite] = right[i];
        const auto read = (dryWrite - fftSize) & ringMask;
        const auto originalLeft = dryRing[0][(size_t) read], originalRight = dryRing[1][(size_t) read];
        auto dryLeft = originalLeft, dryRight = originalRight;
        dryWrite = (dryWrite + 1) & ringMask;

        // RHYTHM: il passo di adesso; sui passi accesi il colpo rilegge il suono (anche più su o più giù) e si spegne
        rhythmRing[0][(size_t) (rhythmWrite & rhythmMask)] = left[i];
        rhythmRing[1][(size_t) (rhythmWrite & rhythmMask)] = right[i];
        // Il tempo del campione che esce (in ritardo di fftSize), anche a brano fermo: i colpi rileggono da lì
        const auto beats = playing ? ppq + (i - fftSize) * beatsPerSample : freeBeats - fftSize * beatsPerSample;
        freeBeats += beatsPerSample;
        const auto stepIndex = (juce::int64) std::floor (beats / stepBeats);
        const auto rhythmNow = rhythmFor (-smoothRhythm.getNextValue());
        auto opening = 1.0f;

        if (stepIndex != lastStepIndex)
        {
            lastStepIndex = stepIndex;
            const auto step = (int) (((stepIndex % numSteps) + numSteps) % numSteps);
            stepShown.store (rhythmNow.active > 0.0f ? step : -1);
            hit.active = false;

            if (rhythmNow.active > 0.0f)
                startHit (step, stepSamples, rhythmNow);
        }

        if (rhythmNow.active > 0.0f)
        {
            auto hitLeft = 0.0f, hitRight = 0.0f, envelope = 0.0f;

            if (hit.active)
            {
                const auto age = (float) hit.age;
                envelope = std::min (1.0f, age * attack) * std::min (1.0f, (float) (hit.length - hit.age) * release);

                if (hit.decay > 0.0f)
                    envelope *= std::exp (-age / ((float) hit.length * (0.04f + 2.0f * (1.0f - hit.decay) * (1.0f - hit.decay))));

                const auto index = (juce::int64) std::floor (hit.read);
                const auto t = (float) (hit.read - (double) index);
                const auto a = (size_t) (index & rhythmMask), b = (size_t) ((index + 1) & rhythmMask);
                hitLeft = rhythmRing[0][a] + (rhythmRing[0][b] - rhythmRing[0][a]) * t;
                hitRight = rhythmRing[1][a] + (rhythmRing[1][b] - rhythmRing[1][a]) * t;

                // Pitch: parte da lì e scivola sulla nota vera in una trentina di millesimi
                const auto semitones = hit.pitch * std::exp (-age / (0.03f * (float) sampleRate));
                hit.read = std::min ((double) (rhythmWrite - 1), hit.read + std::pow (2.0, semitones / 12.0));

                if (++hit.age >= hit.length)
                    hit.active = false;
            }

            const auto closed = rhythmNow.floor * (1.0f - envelope);
            dryLeft = hitLeft * envelope + dryLeft * closed;
            dryRight = hitRight * envelope + dryRight * closed;
            opening = envelope + closed;
        }

        ++rhythmWrite;

        const auto spread = smoothWidth.getNextValue();
        const auto mid = (wetLeft + wetRight) * 0.5f, side = (wetLeft - wetRight) * 0.5f * spread;
        wetLeft = (mid + side) * opening; // con Freeze, il suono fermo viene tagliato a tempo
        wetRight = (mid - side) * opening;

        // TEXTURE sopra il suono (tagliato da RHYTHM, se c'è); Mix fra quello e il suono com'era
        const auto wetAmount = smoothWet.getNextValue(), mixAmount = smoothMix.getNextValue();
        const auto gain = smoothOutput.getNextValue();
        const auto changedLeft = dryLeft + (wetLeft - dryLeft) * wetAmount, changedRight = dryRight + (wetRight - dryRight) * wetAmount;
        left[i] = (originalLeft + (changedLeft - originalLeft) * mixAmount) * gain;
        right[i] = (originalRight + (changedRight - originalRight) * mixAmount) * gain;

        if (++rover >= fftSize)
        {
            rover = inLatency;

            if (labActive)
                analyseSource();
            else
                std::copy (sourceFifo.begin() + hop, sourceFifo.end(), sourceFifo.begin());

            processFrame (0, amountsNow, frozenNow);
            processFrame (1, amountsNow, frozenNow);
            wasFrozen = frozenNow;
        }
    }
}

juce::AudioProcessorEditor* MorphProcessor::createEditor()
{
    return new MorphEditor (*this);
}
