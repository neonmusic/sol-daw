#include "LofiProcessor.h"
#include "LofiEditor.h"

namespace
{
    using Engine = LofiProcessor::Engine;

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    EqFilters::Coefficients scaled (EqFilters::Coefficients c, float decibels)
    {
        const auto k = juce::Decibels::decibelsToGain ((double) decibels);
        c.b0 *= k;
        c.b1 *= k;
        c.b2 *= k;
        return c;
    }

    // Un'inclinazione: gli acuti su di amount dB, tutto giù della metà (il volume resta circa quello)
    EqFilters::Coefficients tilt (double sampleRate, float amount)
    {
        return std::abs (amount) < 0.01f ? EqFilters::Coefficients {} : scaled (EqFilters::highShelf (sampleRate, 1000.0, amount, 0.6), -amount * 0.5f);
    }

    float quantise (float value, float step) noexcept
    {
        return step > 0.0f ? std::round (value / step) * step : value;
    }

    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr double wowHz = 0.55;                  // 33 giri al minuto
    constexpr double flutterHz1 = 6.3, flutterHz2 = 9.1;
}

LofiProcessor::LofiProcessor()
    : SolEffect ("Lo-fi", createLayout())
{
    const auto get = [this] (const juce::String& id) { return parameters.getRawParameterValue (id); };

    for (int i = 0; i < numEngines; ++i)
        engineOn[(size_t) i] = get (onId ((Engine) i));

    order = get ("order");
    bits = get ("bits");
    rate = get ("rate");
    jitter = get ("jitter");
    aliasing = get ("aliasing");
    crush = get ("crush");
    reduxMix = get ("reduxMix");
    noise = get ("noise");
    crackle = get ("crackle");
    dust = get ("dust");
    wow = get ("wow");
    flutter = get ("flutter");
    wear = get ("wear");
    age = get ("age");
    stereo = get ("stereo");
    vinylMix = get ("vinylMix");
    erosionType = get ("erosionType");
    erosionNoise = get ("erosionNoise");
    modulation = get ("modulation");
    frequency = get ("frequency");
    width = get ("width");
    depth = get ("depth");
    texture = get ("texture");
    erosionMix = get ("erosionMix");
    tone = get ("tone");
    lowCut = get ("lowCut");
    highCut = get ("highCut");
    mix = get ("mix");
    output = get ("output");
    autoGain = get ("autoGain");

    channels[1].random.state = 77777;
    shared.state = 12345;
}

juce::String LofiProcessor::engineName (Engine which)
{
    static const std::array<const char*, numEngines> names { "Redux", "Vinyl", "Erosion" };
    return names[(size_t) juce::jlimit (0, numEngines - 1, (int) which)];
}

juce::String LofiProcessor::typeName (NoiseType which)
{
    static const std::array<const char*, numTypes> names { "White", "Pink", "Digital", "Metallic" };
    return names[(size_t) juce::jlimit (0, numTypes - 1, (int) which)];
}

juce::String LofiProcessor::onId (Engine which)
{
    static const std::array<const char*, numEngines> ids { "reduxOn", "vinylOn", "erosionOn" };
    return ids[(size_t) juce::jlimit (0, numEngines - 1, (int) which)];
}

std::array<Engine, LofiProcessor::numEngines> LofiProcessor::orderOf (int which)
{
    static const std::array<std::array<Engine, numEngines>, numOrders> orders { {
        { Engine::redux, Engine::vinyl, Engine::erosion }, { Engine::redux, Engine::erosion, Engine::vinyl },
        { Engine::vinyl, Engine::redux, Engine::erosion }, { Engine::vinyl, Engine::erosion, Engine::redux },
        { Engine::erosion, Engine::redux, Engine::vinyl }, { Engine::erosion, Engine::vinyl, Engine::redux } } };
    return orders[(size_t) juce::jlimit (0, numOrders - 1, which)];
}

int LofiProcessor::orderFor (const std::array<Engine, numEngines>& engines)
{
    for (int i = 0; i < numOrders; ++i)
        if (orderOf (i) == engines)
            return i;

    return 0;
}

juce::String LofiProcessor::orderName (int which)
{
    const auto engines = orderOf (which);
    return engineName (engines[0]) + " > " + engineName (engines[1]) + " > " + engineName (engines[2]);
}

juce::AudioProcessorValueTreeState::ParameterLayout LofiProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray orders, types;

    for (int i = 0; i < numOrders; ++i)
        orders.add (orderName (i));

    for (int i = 0; i < numTypes; ++i)
        types.add (typeName ((NoiseType) i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto hz = Attributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); });
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };

    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("reduxOn", 1), "Redux on", true),
                std::make_unique<AudioParameterBool> (ParameterID ("vinylOn", 1), "Vinyl on", true),
                std::make_unique<AudioParameterBool> (ParameterID ("erosionOn", 1), "Erosion on", false),
                std::make_unique<AudioParameterChoice> (ParameterID ("order", 1), "Order", orders, 0),

                std::make_unique<Float> (ParameterID ("bits", 1), "Bits", NormalisableRange<float> (1.0f, 16.0f, 0.1f), 8.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1); })),
                std::make_unique<Float> (ParameterID ("rate", 1), "Rate", logRange (200.0f, 48000.0f), 11025.0f, hz),
                unit ("jitter", "Jitter", 0.0f),
                unit ("aliasing", "Aliasing", 0.6f),
                unit ("crush", "Crush", 0.7f),
                unit ("reduxMix", "Redux mix", 1.0f),

                unit ("noise", "Noise", 0.15f),
                unit ("crackle", "Crackle", 0.3f),
                unit ("dust", "Dust", 0.1f),
                unit ("wow", "Wow", 0.2f),
                unit ("flutter", "Flutter", 0.1f),
                unit ("wear", "Wear", 0.2f),
                unit ("age", "Age", 0.3f),
                unit ("stereo", "Stereo", 0.5f),
                unit ("vinylMix", "Vinyl mix", 1.0f),

                std::make_unique<AudioParameterChoice> (ParameterID ("erosionType", 1), "Erosion type", types, 0),
                unit ("erosionNoise", "Erosion noise", 0.2f),
                unit ("modulation", "Modulation", 0.25f),
                std::make_unique<Float> (ParameterID ("frequency", 1), "Frequency", logRange (100.0f, 12000.0f), 2400.0f, hz),
                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.2f, 4.0f, 0.01f), 1.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1) + " oct"; })),
                unit ("depth", "Depth", 0.4f),
                std::make_unique<Float> (ParameterID ("texture", 1), "Texture", NormalisableRange<float> (0.0f, 1.0f), 0.5f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return String (value < 0.33f ? "Fine " : value < 0.67f ? "Grain " : "Rough ") + String (roundToInt (value * 100.0f));
                                         })),
                unit ("erosionMix", "Erosion mix", 1.0f),

                std::make_unique<Float> (ParameterID ("tone", 1), "Tone", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             const auto amount = roundToInt (std::abs (value) * 100.0f);
                                             return amount == 0 ? String ("Neutral") : (value < 0.0f ? "Warm " : "Bright ") + String (amount);
                                         })),
                std::make_unique<Float> (ParameterID ("lowCut", 1), "Low cut", logRange (20.0f, 1000.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })),
                std::make_unique<Float> (ParameterID ("highCut", 1), "High cut", logRange (1000.0f, 20000.0f), 20000.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value > 19900.0f ? String ("off") : EqFilters::hzText (value); })),
                unit ("mix", "Mix", 1.0f),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })),
                std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", true));
    return layout;
}

//==============================================================================

const std::vector<LofiProcessor::StartingPoint>& LofiProcessor::startingPoints()
{
    // Ogni punto parte da tutto spento e pulito, poi cambia quello che serve: non si porta dietro niente del precedente
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "reduxOn", 0.0f }, { "vinylOn", 0.0f }, { "erosionOn", 0.0f }, { "order", 0.0f },
            { "bits", 12.0f }, { "rate", 22050.0f }, { "jitter", 0.0f }, { "aliasing", 0.5f }, { "crush", 1.0f }, { "reduxMix", 1.0f },
            { "noise", 0.0f }, { "crackle", 0.0f }, { "dust", 0.0f }, { "wow", 0.0f }, { "flutter", 0.0f }, { "wear", 0.0f },
            { "age", 0.0f }, { "stereo", 0.5f }, { "vinylMix", 1.0f },
            { "erosionType", 0.0f }, { "erosionNoise", 0.0f }, { "modulation", 0.0f }, { "frequency", 2400.0f }, { "width", 1.5f },
            { "depth", 0.0f }, { "texture", 0.5f }, { "erosionMix", 1.0f },
            { "tone", 0.0f }, { "lowCut", 20.0f }, { "highCut", 20000.0f }, { "mix", 1.0f }, { "output", 0.0f }, { "autoGain", 1.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Dusty Vinyl", { { "vinylOn", 1 }, { "noise", 0.25f }, { "crackle", 0.45f }, { "dust", 0.2f }, { "wow", 0.15f }, { "flutter", 0.1f },
                                { "wear", 0.25f }, { "age", 0.35f }, { "stereo", 0.6f }, { "tone", -0.15f } }),
        point ("Old Sampler", { { "reduxOn", 1 }, { "bits", 12.0f }, { "rate", 26000.0f }, { "jitter", 0.05f }, { "aliasing", 0.7f }, { "tone", -0.1f },
                                { "highCut", 12000.0f } }),
        point ("Cassette Memories", { { "vinylOn", 1 }, { "noise", 0.35f }, { "wow", 0.35f }, { "flutter", 0.4f }, { "wear", 0.4f }, { "age", 0.25f },
                                      { "stereo", 0.4f }, { "lowCut", 40.0f }, { "highCut", 11000.0f }, { "tone", -0.2f } }),
        point ("Lo-Fi Piano", { { "reduxOn", 1 }, { "vinylOn", 1 }, { "bits", 11.0f }, { "rate", 22050.0f }, { "aliasing", 0.3f }, { "crush", 0.8f },
                                { "noise", 0.2f }, { "crackle", 0.25f }, { "dust", 0.05f }, { "wow", 0.3f }, { "flutter", 0.15f }, { "wear", 0.3f },
                                { "age", 0.4f }, { "highCut", 9000.0f } }),
        point ("Vintage Drums", { { "reduxOn", 1 }, { "vinylOn", 1 }, { "bits", 10.0f }, { "rate", 18000.0f }, { "aliasing", 0.8f },
                                  { "noise", 0.1f }, { "crackle", 0.2f }, { "wear", 0.2f }, { "age", 0.3f }, { "lowCut", 30.0f } }),
        point ("Broken Digital", { { "reduxOn", 1 }, { "erosionOn", 1 }, { "bits", 5.0f }, { "rate", 6000.0f }, { "jitter", 0.5f }, { "aliasing", 1.0f },
                                   { "erosionType", 2 }, { "erosionNoise", 0.2f }, { "modulation", 0.6f }, { "frequency", 3000.0f }, { "depth", 0.5f },
                                   { "texture", 0.7f } }),
        point ("Glitch Texture", { { "reduxOn", 1 }, { "erosionOn", 1 }, { "order", 4 }, { "bits", 8.0f }, { "rate", 12000.0f }, { "jitter", 0.3f },
                                   { "aliasing", 0.9f }, { "crush", 0.6f }, { "erosionType", 2 }, { "erosionNoise", 0.5f }, { "modulation", 0.8f },
                                   { "frequency", 1800.0f }, { "width", 2.0f }, { "depth", 0.8f }, { "texture", 0.5f } }),
        point ("Warm Degradation", { { "vinylOn", 1 }, { "erosionOn", 1 }, { "noise", 0.12f }, { "crackle", 0.1f }, { "wow", 0.1f }, { "flutter", 0.05f },
                                     { "wear", 0.45f }, { "age", 0.5f }, { "erosionType", 1 }, { "erosionNoise", 0.1f }, { "modulation", 0.3f },
                                     { "frequency", 1200.0f }, { "width", 2.5f }, { "depth", 0.25f }, { "texture", 0.2f }, { "tone", -0.3f } }),
        point ("Radio From The Past", { { "reduxOn", 1 }, { "vinylOn", 1 }, { "erosionOn", 1 }, { "bits", 9.0f }, { "rate", 11025.0f }, { "aliasing", 0.3f },
                                        { "crush", 0.7f }, { "noise", 0.3f }, { "crackle", 0.2f }, { "wear", 0.3f }, { "age", 0.8f }, { "stereo", 0.0f },
                                        { "erosionType", 3 }, { "erosionNoise", 0.15f }, { "frequency", 2000.0f }, { "width", 1.0f }, { "depth", 0.15f },
                                        { "texture", 0.3f }, { "lowCut", 400.0f }, { "highCut", 3500.0f }, { "tone", 0.1f } }),
        point ("Destroy Everything", { { "reduxOn", 1 }, { "vinylOn", 1 }, { "erosionOn", 1 }, { "bits", 3.0f }, { "rate", 3000.0f }, { "jitter", 0.7f },
                                       { "aliasing", 1.0f }, { "noise", 0.5f }, { "crackle", 0.8f }, { "dust", 0.6f }, { "wow", 0.5f }, { "flutter", 0.6f },
                                       { "wear", 0.7f }, { "age", 0.4f }, { "erosionType", 3 }, { "erosionNoise", 0.6f }, { "modulation", 0.7f },
                                       { "frequency", 2500.0f }, { "width", 3.0f }, { "depth", 1.0f }, { "texture", 0.8f } }),
    };

    return points;
}

void LofiProcessor::applyStartingPoint (const StartingPoint& point)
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

float LofiProcessor::effectiveBits() const
{
    return 24.0f + (bits->load() - 24.0f) * crush->load();
}

float LofiProcessor::effectiveRate() const
{
    const auto full = (float) currentSampleRate;
    const auto chosen = std::min (rate->load(), full);
    return std::exp (std::log (full) + (std::log (chosen) - std::log (full)) * crush->load());
}

void LofiProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (auto& channel : channels)
    {
        channel.wobble.allocate ((int) (0.03 * sampleRate));
        channel.comb.allocate ((int) (sampleRate / 30.0));
        channel.erosion.allocate ((int) (0.005 * sampleRate));
    }

    for (auto* smoothed : { &smoothMix, &smoothOutput, &smoothReduxMix, &smoothVinylMix, &smoothErosionMix })
        smoothed->reset (sampleRate, 0.05);

    reset();
}

void LofiProcessor::reset()
{
    for (auto& channel : channels)
    {
        for (auto& state : channel.states)
            state.reset();

        channel.rawHold = channel.filteredHold = channel.hiss = channel.digital = 0.0f;
        channel.crackle = {};
        channel.dust = {};
        channel.pink = {};
        channel.wobble.clear();
        channel.comb.clear();
        channel.erosion.clear();
        channel.follower = 0.0f;
        channel.noisePower = 1.0e-4f;
    }

    holdPhase = 1.0f;
    wowPhase = flutterPhase1 = flutterPhase2 = 0.0;
    wowDrift = 0.0f;
    lfo = lfoTarget = 0.0f;
    grain = grainSmooth = 1.0f;
    grainLeft = bandCountdown = digitalLeft = lfoLeft = 0;
    meanIn = meanOut = 0.0;
    compensation = 1.0f;

    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothReduxMix.setCurrentAndTargetValue (reduxMix->load());
    smoothVinylMix.setCurrentAndTargetValue (vinylMix->load());
    smoothErosionMix.setCurrentAndTargetValue (erosionMix->load());

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);
}

void LofiProcessor::updateFilters()
{
    const auto sr = currentSampleRate;
    const auto limit = [sr] (double hz) { return juce::jlimit (20.0, sr * 0.45, hz); };

    // Redux: con Aliasing sotto il 100 % il suono si filtra prima (ripido, 48 dB per ottava: niente frequenze
    // sbagliate) e dopo (24 dB: i gradini si arrotondano) i campioni tenuti, il "campionatore pulito"
    const auto held = (double) effectiveRate();
    const auto filtering = held < sr * 0.99;
    const auto stage = [&] (double q) { return filtering ? EqFilters::lowPass (sr, limit (held * 0.45), q) : EqFilters::Coefficients {}; };
    filters[reduxPre1] = filters[reduxPre3] = filters[reduxPost1] = stage (0.541);
    filters[reduxPre2] = filters[reduxPre4] = filters[reduxPost2] = stage (1.307);

    // Vinyl: Wear si mangia gli alti (da 20 kHz a 3), Age taglia sotto, alza i medi, scurisce
    const auto worn = wear->load(), old = age->load();
    filters[wearFilter] = worn > 0.001f ? EqFilters::lowPass (sr, limit (20000.0 * std::pow (0.15, (double) worn)), 0.6) : EqFilters::Coefficients {};
    filters[ageLow] = old > 0.001f ? EqFilters::highPass (sr, 20.0 + 130.0 * old, 0.71) : EqFilters::Coefficients {};
    filters[ageMid] = old > 0.001f ? EqFilters::peak (sr, 1600.0, 3.0 * old, 0.8) : EqFilters::Coefficients {};
    filters[ageHigh] = old > 0.001f ? EqFilters::highShelf (sr, 6000.0, -5.0 * old, 0.7) : EqFilters::Coefficients {};

    // Dopo i motori: Tone, Low cut e High cut (24 dB per ottava)
    filters[toneFilter] = tilt (sr, tone->load() * 6.0f);
    const auto low = lowCut->load() > 21.0f ? EqFilters::highPass (sr, lowCut->load(), 0.71) : EqFilters::Coefficients {};
    const auto high = highCut->load() < 19900.0f ? EqFilters::lowPass (sr, limit (highCut->load()), 0.71) : EqFilters::Coefficients {};
    filters[lowCut1] = filters[lowCut2] = low;
    filters[highCut1] = filters[highCut2] = high;
}

//==============================================================================
// Redux: i campioni tenuti fermi e arrotondati

void LofiProcessor::processRedux (std::array<float, 2>& frame) noexcept
{
    const auto wet = smoothReduxMix.getNextValue();
    std::array<float, 2> filtered {};

    for (size_t c = 0; c < 2; ++c)
    {
        auto& states = channels[c].states;
        auto value = frame[c];

        for (auto filter : { reduxPre1, reduxPre2, reduxPre3, reduxPre4 })
            value = states[(size_t) filter].process (filters[(size_t) filter], value);

        filtered[c] = value;
    }

    // L'orologio dei campioni, uguale per i due lati; Jitter allunga a caso il prossimo
    holdPhase += holdStep;

    if (holdPhase >= 1.0f)
    {
        holdPhase -= 1.0f;
        holdPhase -= reduxJitter * 0.45f * shared.unit();

        for (size_t c = 0; c < 2; ++c)
        {
            channels[c].rawHold = quantise (frame[c], quantum);
            channels[c].filteredHold = quantise (filtered[c], quantum);
        }
    }

    for (size_t c = 0; c < 2; ++c)
    {
        auto& channel = channels[c];
        const auto smooth = channel.states[reduxPost2].process (filters[reduxPost2], channel.states[reduxPost1].process (filters[reduxPost1], channel.filteredHold));
        const auto value = channel.rawHold * aliasAmount + smooth * (1.0f - aliasAmount);
        frame[c] = value * wet + frame[c] * (1.0f - wet);
    }
}

//==============================================================================
// Vinyl: la velocità che ondeggia, il consumo, l'età, poi i rumori sopra (dopo il Mix: non rovinano il suono)

void LofiProcessor::processVinyl (std::array<float, 2>& frame) noexcept
{
    const auto wet = smoothVinylMix.getNextValue();
    const auto dry = frame;
    const auto sr = currentSampleRate;

    // Wow: un giro del disco (con una piccola deriva), Flutter: due tremolii veloci
    wowDrift += 0.0002f * (shared.next() - wowDrift);
    wowPhase += wowHz * (1.0 + 0.3 * wowDrift) / sr;
    flutterPhase1 += flutterHz1 / sr;
    flutterPhase2 += flutterHz2 / sr;
    wowPhase -= std::floor (wowPhase);
    flutterPhase1 -= std::floor (flutterPhase1);
    flutterPhase2 -= std::floor (flutterPhase2);

    const auto wobble = wowSamples * (1.0f - (float) std::cos (twoPi * wowPhase))
                      + flutterSamples * (1.0f - 0.5f * (float) (std::cos (twoPi * flutterPhase1) + std::cos (twoPi * flutterPhase2)));
    const auto wobbling = wowSamples + flutterSamples > 0.0001f;

    for (size_t c = 0; c < 2; ++c)
    {
        auto& channel = channels[c];
        channel.wobble.push (frame[c]);
        auto value = wobbling ? channel.wobble.read (1.0f + wobble) : frame[c];

        if (wearDrive > 1.001f)
            value = std::tanh (value * wearDrive) / wearDrive;

        for (auto filter : { wearFilter, ageLow, ageMid, ageHigh })
            value = channel.states[(size_t) filter].process (filters[(size_t) filter], value);

        frame[c] = value;
    }

    // Age: i dischi vecchi erano quasi mono
    const auto middle = 0.5f * (frame[0] + frame[1]), side = 0.5f * (frame[0] - frame[1]) * ageSide;
    frame[0] = middle + side;
    frame[1] = middle - side;

    for (size_t c = 0; c < 2; ++c)
        frame[c] = frame[c] * wet + dry[c] * (1.0f - wet);

    // I colpi: il crepitio (corto, chiaro) e la polvere (più forte e più cupa), da una parte o dall'altra con Stereo
    const auto start = [this, sr] (Burst Channel::* which, float level, float seconds)
    {
        const auto side = spread * shared.next();
        const auto fall = (float) std::exp (-1.0 / (seconds * sr));

        for (size_t c = 0; c < 2; ++c)
        {
            auto& burst = channels[c].*which;
            burst.level = level * (c == 0 ? 1.0f - std::max (0.0f, side) : 1.0f + std::min (0.0f, side));
            burst.fall = fall;
        }
    };

    if (crackleChance > 0.0f && shared.unit() < crackleChance)
    {
        const auto size = shared.unit();
        start (&Channel::crackle, 0.003f + 0.03f * size * size, 0.0002f + 0.0006f * shared.unit());
        crackles.fetch_add (1, std::memory_order_relaxed);
    }

    if (dustChance > 0.0f && shared.unit() < dustChance)
    {
        start (&Channel::dust, 0.04f + 0.14f * shared.unit(), 0.0015f + 0.003f * shared.unit());
        dusts.fetch_add (1, std::memory_order_relaxed);
    }

    // Il fruscio: in parte uguale sui due lati, in parte diverso (Stereo), un po' scuro
    const auto common = shared.next();

    for (size_t c = 0; c < 2; ++c)
    {
        auto& channel = channels[c];
        const auto own = channel.random.next();
        channel.hiss += 0.3f * ((common * (1.0f - spread) + own * spread) - channel.hiss);
        auto value = channel.hiss * hissLevel;

        if (channel.crackle.level > 1.0e-5f)
        {
            const auto r = channel.random.next();
            value += channel.crackle.level * 0.5f * (r - channel.crackle.tone);
            channel.crackle.tone = r;
            channel.crackle.level *= channel.crackle.fall;
        }

        if (channel.dust.level > 1.0e-5f)
        {
            channel.dust.smooth += 0.15f * (channel.random.next() - channel.dust.smooth);
            value += channel.dust.level * 3.0f * channel.dust.smooth;
            channel.dust.level *= channel.dust.fall;
        }

        frame[c] += value;
    }
}

//==============================================================================
// Erosion: un rumore nella zona di Freq e Width che rosicchia il suono

void LofiProcessor::processErosion (std::array<float, 2>& frame) noexcept
{
    const auto wet = smoothErosionMix.getNextValue();
    const auto sr = (float) currentSampleRate;

    // Mod: un movimento a caso, morbido, che sposta la zona e la profondità
    if (--lfoLeft <= 0)
    {
        lfoLeft = std::max (1, (int) (sr / (0.2f + 3.0f * modulationAmount)));
        lfoTarget = shared.next();
    }

    lfo += lfoStep * (lfoTarget - lfo);

    // I coefficienti della zona ogni 32 campioni (la zona si muove)
    if (--bandCountdown <= 0)
    {
        bandCountdown = 32;
        erosionHz = juce::jlimit (40.0f, sr * 0.45f, baseErosionHz * std::pow (2.0f, 2.0f * modulationAmount * lfo));
        filters[erosionBand] = EqFilters::bandPass (currentSampleRate, erosionHz, bandQ);
    }

    // I grani (Texture a metà): il rumore passa a pezzetti di 8-38 ms
    if (--grainLeft <= 0)
    {
        grainLeft = std::max (1, (int) ((0.008f + 0.03f * shared.unit()) * sr));
        grain = shared.unit() < 0.55f ? 1.0f : 0.0f;
    }

    grainSmooth += grainFollow * (grain - grainSmooth);
    const auto gate = 1.0f - grainAmount * (1.0f - grainSmooth);
    const auto amount = erosionDepth * (1.0f + 0.3f * modulationAmount * lfo);

    if (type == NoiseType::digital && --digitalLeft <= 0)
    {
        digitalLeft = std::max (1, (int) (sr / erosionHz * 2.0f * (0.5f + shared.unit())));

        for (auto& channel : channels)
            channel.digital = std::round (channel.random.next() * 4.0f) / 4.0f;
    }

    for (size_t c = 0; c < 2; ++c)
    {
        auto& channel = channels[c];
        const auto x = frame[c];
        const auto r = channel.random.next();
        auto source = r;

        switch (type)
        {
            case NoiseType::white:
                break;

            case NoiseType::pink:
            {
                auto& p = channel.pink;
                p[0] = 0.99765f * p[0] + r * 0.0990460f;
                p[1] = 0.96300f * p[1] + r * 0.2965164f;
                p[2] = 0.57000f * p[2] + r * 1.0526913f;
                source = 0.25f * (p[0] + p[1] + p[2] + r * 0.1848f);
                break;
            }

            case NoiseType::digital:
                source = channel.digital;
                break;

            case NoiseType::metallic:
            {
                const auto period = juce::jlimit (2.0f, (float) channel.comb.data.size() - 4.0f, sr / erosionHz);
                source = r * 0.4f + 0.88f * channel.comb.read (period - 1.0f);
                channel.comb.push (source);
                break;
            }
        }

        // Il rumore nella zona, sempre allo stesso volume qualunque sia il tipo o la larghezza
        const auto band = channel.states[erosionBand].process (filters[erosionBand], source);
        channel.noisePower += powerFollow * (band * band - channel.noisePower);
        const auto shaped = juce::jlimit (-4.0f, 4.0f, band / std::sqrt (channel.noisePower + 1.0e-9f)) * gate;

        // Fine: il rumore muove il volume (fruscio dentro il suono); Rough: muove il tempo (grana, sporco)
        channel.erosion.push (x);
        const auto inVolume = x * (1.0f + amount * 0.8f * shaped);
        const auto inTime = channel.erosion.readLinear (amount * maxErosionDelay * juce::jlimit (0.0f, 1.0f, 0.5f + 0.25f * shaped));
        auto value = amAmount * inVolume + (1.0f - amAmount) * inTime;

        // Noise: il rumore si sente anche, e segue il suono (sui pad sporca, nel silenzio quasi niente)
        const auto size = std::abs (x);
        channel.follower += (size > channel.follower ? followAttack : followRelease) * (size - channel.follower);
        value += erosionNoiseLevel * 0.35f * shaped * (channel.follower + 0.003f);

        frame[c] = value * wet + x * (1.0f - wet);
    }
}

//==============================================================================

void LofiProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    updateFilters();
    const auto sr = (float) currentSampleRate;
    const auto follow = [sr] (float seconds) { return 1.0f - std::exp (-1.0f / (seconds * sr)); };

    // Redux
    const auto bitsNow = effectiveBits();
    holdStep = std::min (1.0f, effectiveRate() / sr);
    quantum = bitsNow < 23.9f ? std::pow (2.0f, 1.0f - bitsNow) : 0.0f;
    aliasAmount = aliasing->load();
    reduxJitter = jitter->load() * crush->load();

    // Vinyl: Wow fino a 0.8 % di intonazione, Flutter fino a 0.2 %
    wowSamples = wow->load() * 0.008f / (float) (twoPi * wowHz) * sr;
    flutterSamples = flutter->load() * 0.002f / (float) (twoPi * 8.0) * sr;
    wearDrive = 1.0f + 3.0f * wear->load();
    ageSide = 1.0f - 0.7f * age->load();
    hissLevel = noise->load() * noise->load() * 0.12f;
    crackleChance = crackle->load() * 80.0f / sr;
    dustChance = dust->load() * 3.0f / sr;
    spread = stereo->load();

    // Erosion
    type = (NoiseType) juce::jlimit (0, numTypes - 1, (int) erosionType->load());
    modulationAmount = modulation->load();
    baseErosionHz = frequency->load();
    const auto octaves = std::pow (2.0f, width->load());
    bandQ = std::sqrt (octaves) / (octaves - 1.0f);
    erosionDepth = depth->load();
    amAmount = 1.0f - texture->load();
    grainAmount = 1.0f - std::abs (2.0f * texture->load() - 1.0f);
    erosionNoiseLevel = erosionNoise->load();
    maxErosionDelay = 0.0008f * sr;
    lfoStep = follow (0.15f / (0.2f + 3.0f * modulationAmount));
    grainFollow = follow (0.002f);
    powerFollow = follow (0.04f);
    followAttack = follow (0.002f);
    followRelease = follow (0.15f);

    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothReduxMix.setTargetValue (reduxMix->load());
    smoothVinylMix.setTargetValue (vinylMix->load());
    smoothErosionMix.setTargetValue (erosionMix->load());

    const auto engines = orderOf ((int) order->load());
    std::array<bool, numEngines> active {};

    for (int i = 0; i < numEngines; ++i)
        active[(size_t) i] = engineOn[(size_t) i]->load() > 0.5f;

    const auto averaging = follow (0.4f), settling = follow (0.3f);
    const auto automatic = autoGain->load() > 0.5f;
    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    std::array<float, 2> peakIn {}, peakOut {};

    for (int i = 0; i < numSamples; ++i)
    {
        const std::array<float, 2> dry { left[i], right[i] };
        peakIn[0] = std::max (peakIn[0], std::abs (dry[0]));
        peakIn[1] = std::max (peakIn[1], std::abs (dry[1]));
        meanIn += averaging * (0.5 * ((double) dry[0] * dry[0] + (double) dry[1] * dry[1]) - meanIn);

        auto frame = dry;

        for (auto engine : engines)
        {
            if (! active[(size_t) engine])
                continue;

            switch (engine)
            {
                case Engine::redux:   processRedux (frame); break;
                case Engine::vinyl:   processVinyl (frame); break;
                case Engine::erosion: processErosion (frame); break;
            }
        }

        for (size_t c = 0; c < 2; ++c)
        {
            auto& states = channels[c].states;

            for (auto filter : { toneFilter, lowCut1, lowCut2, highCut1, highCut2 })
                frame[c] = states[(size_t) filter].process (filters[(size_t) filter], frame[c]);
        }

        meanOut += averaging * (0.5 * ((double) frame[0] * frame[0] + (double) frame[1] * frame[1]) - meanOut);

        // Auto gain: quello che esce forte come quello che entra; nel silenzio resta dov'è (il fruscio non si alza)
        if (automatic)
        {
            if (meanIn > 1.0e-8 && meanOut > 1.0e-12)
                compensation += settling * (juce::jlimit (0.125f, 8.0f, (float) std::sqrt (meanIn / meanOut)) - compensation);
        }
        else
        {
            compensation += settling * (1.0f - compensation);
        }

        const auto mixAmount = smoothMix.getNextValue();
        const auto gainOut = smoothOutput.getNextValue();
        left[i] = (frame[0] * compensation * mixAmount + dry[0] * (1.0f - mixAmount)) * gainOut;
        right[i] = (frame[1] * compensation * mixAmount + dry[1] * (1.0f - mixAmount)) * gainOut;
        peakOut[0] = std::max (peakOut[0], std::abs (left[i]));
        peakOut[1] = std::max (peakOut[1], std::abs (right[i]));
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }

    shownWow.store ((float) wowPhase);
    shownErosionHz.store (erosionHz);
    shownGrain.store (grainSmooth);
}

juce::AudioProcessorEditor* LofiProcessor::createEditor()
{
    return new LofiEditor (*this);
}
