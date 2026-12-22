#include "AmpProcessor.h"
#include "AmpEditor.h"

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    // I modelli: quante valvole, quanto Gain (da, a, in dB), quanto è storta la curva, i filtri e il carattere
    struct Voice
    {
        const char* name;
        int stages;
        float lowestDb, highestDb, bias, inputCut, brightDb, lowPass, bassHz, middleHz, scoopDb, trebleHz, sag;
    };

    constexpr std::array<Voice, AmpProcessor::numModels> voices { {
        { "Clean", 2,   0.0f, 24.0f, 0.05f,  60.0f, 3.0f, 9000.0f, 100.0f, 400.0f, -5.0f, 2500.0f, 0.10f },
        { "Boost", 2,   6.0f, 34.0f, 0.12f,  70.0f, 4.0f, 8000.0f, 100.0f, 700.0f, -1.0f, 2500.0f, 0.15f },
        { "Blues", 2,   8.0f, 38.0f, 0.18f,  70.0f, 0.0f, 6500.0f, 110.0f, 650.0f,  1.0f, 2200.0f, 0.25f },
        { "Rock",  3,  10.0f, 46.0f, 0.20f,  80.0f, 2.0f, 7000.0f, 100.0f, 750.0f,  1.0f, 2500.0f, 0.30f },
        { "Lead",  3,  18.0f, 56.0f, 0.15f,  90.0f, 1.0f, 5500.0f, 100.0f, 600.0f,  0.0f, 2400.0f, 0.25f },
        { "Heavy", 3,  22.0f, 60.0f, 0.10f, 130.0f, 2.0f, 6000.0f,  90.0f, 500.0f, -6.0f, 2800.0f, 0.15f },
        { "Bass",  2,   0.0f, 30.0f, 0.10f,  30.0f, 0.0f, 5000.0f,  60.0f, 500.0f, -2.0f, 2000.0f, 0.20f } } };

    const Voice& voiceOf (int which) { return voices[(size_t) juce::jlimit (0, AmpProcessor::numModels - 1, which)]; }

    // Le valvole si alternano: una storta da una parte, la seguente (che inverte) un po' meno dall'altra
    float biasOf (const Voice& voice, int stage) noexcept { return stage % 2 == 0 ? voice.bias : -0.7f * voice.bias; }

    // Una valvola: tanh spostata, con la pendenza a zero rimessa a 1 (un suono piccolo passa uguale)
    float tube (float x, float bias) noexcept
    {
        const auto rest = std::tanh (bias);
        return (std::tanh (x + bias) - rest) / (1.0f - rest * rest);
    }

    float stageGainOf (const Voice& voice, float amount) noexcept
    {
        return std::pow (juce::Decibels::decibelsToGain (juce::jmap (amount, voice.lowestDb, voice.highestDb)), 1.0f / (float) voice.stages);
    }

    float chain (const Voice& voice, float each, float x) noexcept
    {
        for (int s = 0; s < voice.stages; ++s)
            x = tube (x * each, biasOf (voice, s));

        return x;
    }

    // Il volume rimesso a posto: un suono a -20 dB (0.1) esce a 0.1, qualunque sia il Gain
    float makeupOf (const Voice& voice, float each) noexcept
    {
        constexpr auto reference = 0.1f;
        return 2.0f * reference / (std::abs (chain (voice, each, reference)) + std::abs (chain (voice, each, -reference)) + 1.0e-9f);
    }

    // La cassa: i filtri di ogni modello
    enum class Kind { highPass, lowPass, peak, lowShelf, highShelf };

    struct Shape
    {
        Kind kind;
        float hz, db, q;
    };

    const std::vector<Shape>& cabinetShape (int which)
    {
        static const std::array<std::vector<Shape>, AmpProcessor::numCabinets> shapes {
            // 1x8 Small: piccolo, nasale, niente bassi
            std::vector<Shape> { { Kind::highPass, 180.0f, 0.0f, 1.0f }, { Kind::peak, 600.0f, -2.0f, 1.0f }, { Kind::peak, 1500.0f, 5.0f, 1.0f },
                                 { Kind::lowPass, 3500.0f, 0.0f, 0.7f }, { Kind::lowPass, 3500.0f, 0.0f, 1.0f } },
            // 1x12 Open: aperto dietro, leggero
            { { Kind::highPass, 85.0f, 0.0f, 1.1f }, { Kind::peak, 120.0f, 2.0f, 1.2f }, { Kind::peak, 400.0f, -3.0f, 1.0f }, { Kind::peak, 2200.0f, 4.0f, 1.2f },
              { Kind::peak, 3400.0f, -5.0f, 4.0f }, { Kind::lowPass, 5500.0f, 0.0f, 0.7f }, { Kind::lowPass, 5500.0f, 0.0f, 1.0f } },
            // 2x12 Open
            { { Kind::highPass, 78.0f, 0.0f, 1.2f }, { Kind::peak, 110.0f, 3.0f, 1.2f }, { Kind::peak, 500.0f, -2.0f, 1.0f }, { Kind::peak, 2500.0f, 3.0f, 1.2f },
              { Kind::peak, 3800.0f, -4.0f, 3.0f }, { Kind::lowPass, 5000.0f, 0.0f, 0.7f }, { Kind::lowPass, 5200.0f, 0.0f, 1.0f } },
            // 4x12 Closed: chiuso, il colpo in basso
            { { Kind::highPass, 72.0f, 0.0f, 1.4f }, { Kind::peak, 100.0f, 5.0f, 1.3f }, { Kind::peak, 800.0f, -2.0f, 1.0f }, { Kind::peak, 2800.0f, 4.0f, 1.4f },
              { Kind::peak, 4200.0f, -6.0f, 3.0f }, { Kind::lowPass, 5000.0f, 0.0f, 0.7f }, { Kind::lowPass, 5000.0f, 0.0f, 1.0f } },
            // 4x10 Bass
            { { Kind::highPass, 50.0f, 0.0f, 1.1f }, { Kind::peak, 90.0f, 3.0f, 1.0f }, { Kind::peak, 2000.0f, 2.0f, 1.0f },
              { Kind::lowPass, 4500.0f, 0.0f, 0.7f }, { Kind::lowPass, 4500.0f, 0.0f, 1.0f } },
            // 1x15 Bass: rotondo, scuro
            { { Kind::highPass, 40.0f, 0.0f, 1.3f }, { Kind::peak, 70.0f, 4.0f, 1.0f }, { Kind::peak, 600.0f, -3.0f, 1.0f },
              { Kind::lowPass, 3000.0f, 0.0f, 0.7f }, { Kind::lowPass, 3000.0f, 0.0f, 1.0f } } };

        return shapes[(size_t) juce::jlimit (0, AmpProcessor::numCabinets - 1, which)];
    }

    const std::vector<Shape>& micShape (int which)
    {
        static const std::array<std::vector<Shape>, AmpProcessor::numMics> shapes {
            std::vector<Shape> { { Kind::peak, 5000.0f, 4.0f, 1.5f }, { Kind::lowPass, 12000.0f, 0.0f, 0.7f } },   // Dynamic: la presenza
            { { Kind::highShelf, 3000.0f, -5.0f, 0.7f }, { Kind::lowPass, 9000.0f, 0.0f, 0.6f } },                   // Ribbon: morbido, scuro
            { { Kind::peak, 200.0f, 1.0f, 0.8f }, { Kind::highShelf, 6000.0f, 2.0f, 0.7f } } };                      // Condenser: aperto

        return shapes[(size_t) juce::jlimit (0, AmpProcessor::numMics - 1, which)];
    }

    EqFilters::Coefficients filterOf (const Shape& shape, double sampleRate)
    {
        const auto hz = std::min ((double) shape.hz, sampleRate * 0.45);

        switch (shape.kind)
        {
            case Kind::highPass:  return EqFilters::highPass (sampleRate, hz, shape.q);
            case Kind::lowPass:   return EqFilters::lowPass (sampleRate, hz, shape.q);
            case Kind::peak:      return EqFilters::peak (sampleRate, hz, shape.db, shape.q);
            case Kind::lowShelf:  return EqFilters::lowShelf (sampleRate, hz, shape.db, shape.q);
            case Kind::highShelf: return EqFilters::highShelf (sampleRate, hz, shape.db, shape.q);
        }

        return {};
    }
}

AmpProcessor::AmpProcessor()
    : SolEffect ("Amp", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    model = get ("model");
    gain = get ("gain");
    bass = get ("bass");
    middle = get ("middle");
    treble = get ("treble");
    presence = get ("presence");
    power = get ("power");
    cabinetOn = get ("cabinetOn");
    cabinet = get ("cabinet");
    mic = get ("mic");
    position = get ("position");
    distance = get ("distance");
    mix = get ("mix");
    output = get ("output");
}

juce::String AmpProcessor::modelName (int which) { return voiceOf (which).name; }

int AmpProcessor::tubesOf (int which) { return voiceOf (which).stages; }

juce::String AmpProcessor::cabinetName (int which)
{
    static const std::array<const char*, numCabinets> names { "1x8 Small", "1x12 Open", "2x12 Open", "4x12 Closed", "4x10 Bass", "1x15 Bass" };
    return names[(size_t) juce::jlimit (0, numCabinets - 1, which)];
}

juce::String AmpProcessor::micName (int which)
{
    static const std::array<const char*, numMics> names { "Dynamic", "Ribbon", "Condenser" };
    return names[(size_t) juce::jlimit (0, numMics - 1, which)];
}

int AmpProcessor::speakersOf (int which)
{
    static const std::array<int, numCabinets> counts { 1, 1, 2, 4, 4, 1 };
    return counts[(size_t) juce::jlimit (0, numCabinets - 1, which)];
}

float AmpProcessor::speakerInches (int which)
{
    static const std::array<float, numCabinets> sizes { 8.0f, 12.0f, 12.0f, 12.0f, 10.0f, 15.0f };
    return sizes[(size_t) juce::jlimit (0, numCabinets - 1, which)];
}

float AmpProcessor::curve (int which, float amount, float x) noexcept
{
    const auto& voice = voiceOf (which);
    const auto each = stageGainOf (voice, amount);
    return chain (voice, each, x) * makeupOf (voice, each);
}

juce::AudioProcessorValueTreeState::ParameterLayout AmpProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray models, cabinets, mics;

    for (int i = 0; i < numModels; ++i)
        models.add (modelName (i));

    for (int i = 0; i < numCabinets; ++i)
        cabinets.add (cabinetName (i));

    for (int i = 0; i < numMics; ++i)
        mics.add (micName (i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };
    // I toni come sugli amplificatori: da 0 a 10, 5 a metà
    const auto dial = [] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial,
                                        Attributes().withStringFromValueFunction ([] (float value, int) { return String (value * 10.0f, 1); }));
    };

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("model", 1), "Amp", models, 3),
                dial ("gain", "Gain", 0.5f),
                dial ("bass", "Bass", 0.5f),
                dial ("middle", "Middle", 0.5f),
                dial ("treble", "Treble", 0.5f),
                dial ("presence", "Presence", 0.5f),
                dial ("power", "Power", 0.3f),
                std::make_unique<AudioParameterBool> (ParameterID ("cabinetOn", 1), "Cabinet on", true),
                std::make_unique<AudioParameterChoice> (ParameterID ("cabinet", 1), "Cabinet", cabinets, 3),
                std::make_unique<AudioParameterChoice> (ParameterID ("mic", 1), "Mic", mics, 0),
                unit ("position", "Mic position", 0.3f),
                unit ("distance", "Mic distance", 0.2f),
                unit ("mix", "Mix", 1.0f),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    return layout;
}

//==============================================================================

const std::vector<AmpProcessor::StartingPoint>& AmpProcessor::startingPoints()
{
    // Ogni punto parte dai valori iniziali, poi cambia quello che serve
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "model", 3.0f }, { "gain", 0.5f }, { "bass", 0.5f }, { "middle", 0.5f }, { "treble", 0.5f }, { "presence", 0.5f }, { "power", 0.3f },
            { "cabinetOn", 1.0f }, { "cabinet", 3.0f }, { "mic", 0.0f }, { "position", 0.3f }, { "distance", 0.2f }, { "mix", 1.0f }, { "output", 0.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Glass Clean", { { "model", 0 }, { "gain", 0.3f }, { "middle", 0.45f }, { "treble", 0.6f }, { "presence", 0.6f }, { "power", 0.2f }, { "cabinet", 2 } }),
        point ("Funky Clean", { { "model", 0 }, { "gain", 0.45f }, { "middle", 0.4f }, { "treble", 0.7f }, { "cabinet", 1 }, { "mic", 2 } }),
        point ("Edge of Breakup", { { "model", 1 }, { "gain", 0.55f }, { "cabinet", 1 }, { "position", 0.4f } }),
        point ("Blues Crunch", { { "model", 2 }, { "gain", 0.55f }, { "middle", 0.6f }, { "cabinet", 2 }, { "position", 0.35f } }),
        point ("Classic Rock", {}),
        point ("Lead Solo", { { "model", 4 }, { "gain", 0.75f }, { "middle", 0.65f }, { "presence", 0.55f }, { "distance", 0.4f } }),
        point ("Heavy Rhythm", { { "model", 5 }, { "gain", 0.7f }, { "bass", 0.6f }, { "middle", 0.3f }, { "treble", 0.6f }, { "position", 0.25f } }),
        point ("Fat Bass", { { "model", 6 }, { "gain", 0.3f }, { "bass", 0.65f }, { "cabinet", 4 } }),
        point ("Dirty Bass", { { "model", 6 }, { "gain", 0.75f }, { "middle", 0.6f }, { "cabinet", 5 } }),
        point ("Tiny Radio", { { "model", 1 }, { "gain", 0.6f }, { "middle", 0.7f }, { "cabinet", 0 }, { "position", 0.6f } }),
        point ("Vocal Grit", { { "model", 2 }, { "gain", 0.4f }, { "cabinet", 1 }, { "mix", 0.5f } }),
        point ("Drum Crunch", { { "gain", 0.5f }, { "cabinet", 2 }, { "distance", 0.6f }, { "mix", 0.4f } }),
    };

    return points;
}

void AmpProcessor::applyStartingPoint (const StartingPoint& point)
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

void AmpProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);

    // Le valvole a 4 volte i campioni, come la Saturation: filtri a fase lineare, ritardo intero (il pulito del Mix si
    // allinea, e il ritardo è dichiarato: gli altri canali aspettano)
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    latency = juce::roundToInt (oversampling->getLatencyInSamples());
    setLatencySamples (latency);

    for (auto& channel : channels)
    {
        channel.dry.allocate (latency + 1);
        channel.room.allocate ((int) (0.02 * sampleRate));
    }

    dryChunk.setSize (2, maxBlock);

    for (auto* smoothed : { &smoothMix, &smoothOutput })
        smoothed->reset (sampleRate, 0.05);

    smoothGain.reset (sampleRate * 4.0, 0.05);
    reset();
}

void AmpProcessor::reset()
{
    if (oversampling != nullptr)
        oversampling->reset();

    for (auto& channel : channels)
    {
        for (auto& state : channel.amp)
            state.reset();

        for (auto& state : channel.cabinet)
            state.reset();

        channel.lowPass.fill (0.0f);
        channel.dcIn.fill (0.0f);
        channel.dcOut.fill (0.0f);
        channel.sagEnvelope = channel.powerDcIn = channel.powerDcOut = 0.0f;
        channel.dry.clear();
        channel.room.clear();
    }

    designed.fill (-1.0f);
    smoothGain.setCurrentAndTargetValue (gain->load());
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
}

void AmpProcessor::design()
{
    const std::array<float, 14> wanted { model->load(), bass->load(), middle->load(), treble->load(), presence->load(), power->load(), cabinetOn->load(),
                                         cabinet->load(), mic->load(), position->load(), distance->load(), (float) currentSampleRate, 0.0f, 0.0f };

    if (wanted == designed)
        return;

    designed = wanted;
    const auto& voice = voiceOf ((int) model->load());
    const auto fast = currentSampleRate * 4.0;

    // L'amp
    ampFilters[inputCut] = EqFilters::highPass (fast, voice.inputCut, 0.71);
    ampFilters[brightFilter] = EqFilters::highShelf (fast, 1500.0, voice.brightDb, 0.7);
    ampFilters[bassFilter] = EqFilters::lowShelf (fast, voice.bassHz, (bass->load() - 0.5f) * 24.0f, 0.7);
    ampFilters[middleFilter] = EqFilters::peak (fast, voice.middleHz, voice.scoopDb + (middle->load() - 0.5f) * 20.0f, 0.8);
    ampFilters[trebleFilter] = EqFilters::highShelf (fast, voice.trebleHz, (treble->load() - 0.5f) * 24.0f, 0.7);
    ampFilters[presenceFilter] = EqFilters::highShelf (fast, 4500.0, (presence->load() - 0.5f) * 16.0f, 0.7);
    stageLowPass = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * voice.lowPass / fast);
    dcCoefficient = (float) std::exp (-juce::MathConstants<double>::twoPi * 20.0 / fast);

    // Il finale: Power lo spinge (da 2 a 11 volte), il volume rimesso a posto come per le valvole; più spinto, più "si siede"
    powerDrive = 2.0f * juce::Decibels::decibelsToGain (power->load() * 15.0f);
    powerMakeup = 0.1f / std::tanh (powerDrive * 0.1f);
    sagAmount = voice.sag * (0.3f + power->load());

    // La cassa: altoparlante, microfono, posizione, distanza
    std::vector<Shape> shapes = cabinetShape ((int) cabinet->load());

    for (const auto& each : micShape ((int) mic->load()))
        shapes.push_back (each);

    shapes.push_back ({ Kind::highShelf, 2500.0f, juce::jmap (position->load(), 3.0f, -9.0f), 0.6f });
    shapes.push_back ({ Kind::lowShelf, 200.0f, juce::jmap (distance->load(), 6.0f, -4.0f), 0.7f });
    numCabinetFilters = std::min ((int) shapes.size(), maxCabinetFilters);

    for (int f = 0; f < numCabinetFilters; ++f)
        cabinetFilters[(size_t) f] = filterOf (shapes[(size_t) f], currentSampleRate);

    // Il volume della cassa: in media, nel corpo del suono (fra 300 Hz e 2 kHz), passa quanto riceve. Fuori da lì
    // si sentono i bassi del microfono vicino e gli acuti del centro del cono
    auto energy = 0.0;

    for (int i = 0; i < 40; ++i)
    {
        const auto hz = 300.0 * std::pow (2000.0 / 300.0, (double) i / 39.0);
        auto magnitude = 1.0;

        for (int f = 0; f < numCabinetFilters; ++f)
            magnitude *= cabinetFilters[(size_t) f].magnitude (hz, currentSampleRate);

        energy += magnitude * magnitude / 40.0;
    }

    cabinetGain = (float) (1.0 / std::sqrt (std::max (energy, 1.0e-6)));

    // La stanza: tre riflessioni corte, più forti e più lontane con Distance
    const auto far = distance->load();
    const std::array<float, 3> times { 1.3f, 2.9f, 4.7f }, amounts { 0.4f, -0.3f, 0.22f };
    auto squares = 1.0f;

    for (size_t t = 0; t < 3; ++t)
    {
        roomDelays[t] = std::max (1, (int) (times[t] * 0.001f * (0.6f + 0.8f * far) * (float) currentSampleRate));
        roomGains[t] = amounts[t] * far;
        squares += roomGains[t] * roomGains[t];
    }

    roomNormal = 1.0f / std::sqrt (squares);
}

void AmpProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0 || oversampling == nullptr)
        return;

    if (numSamples > maxBlock)
    {
        // Un blocco più grande del previsto: a pezzi
        for (int start = 0; start < numSamples; start += maxBlock)
        {
            juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, start, std::min (maxBlock, numSamples - start));
            processBlock (part, midiMessages);
        }

        return;
    }

    design();
    const auto& voice = voiceOf ((int) model->load());

    auto peakIn = 0.0f;

    for (int c = 0; c < 2; ++c)
    {
        dryChunk.copyFrom (c, 0, buffer, c, 0, numSamples);
        peakIn = std::max (peakIn, buffer.getMagnitude (c, 0, numSamples));
    }

    // 1. L'amp, a 4 volte i campioni
    smoothGain.setTargetValue (gain->load());
    const auto sagAttack = 1.0f - std::exp (-1.0f / (0.005f * (float) currentSampleRate * 4.0f));
    const auto sagRelease = 1.0f - std::exp (-1.0f / (0.15f * (float) currentSampleRate * 4.0f));
    auto deepest = 0.0f;

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, 0, (size_t) numSamples);
    auto up = oversampling->processSamplesUp (block);
    const auto upCount = up.getNumSamples();
    auto each = stageGainOf (voice, smoothGain.getCurrentValue());
    auto makeup = makeupOf (voice, each);

    for (size_t i = 0; i < upCount; ++i)
    {
        // Il Gain si muove piano: la pendenza e il volume si ricalcolano ogni 16 campioni
        if (smoothGain.isSmoothing())
        {
            const auto amount = smoothGain.getNextValue();

            if (i % 16 == 0)
            {
                each = stageGainOf (voice, amount);
                makeup = makeupOf (voice, each);
            }
        }

        for (size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];
            auto* samples = up.getChannelPointer (c);
            auto x = channel.amp[inputCut].process (ampFilters[inputCut], samples[i]);
            x = channel.amp[brightFilter].process (ampFilters[brightFilter], x);

            // Le valvole, con fra una e l'altra il filtro che toglie le frizzanti e quello che toglie la continua
            for (int s = 0; s < voice.stages; ++s)
            {
                x = tube (x * each, biasOf (voice, s));
                channel.lowPass[(size_t) s] += stageLowPass * (x - channel.lowPass[(size_t) s]);
                x = channel.lowPass[(size_t) s];
                const auto blocked = x - channel.dcIn[(size_t) s] + dcCoefficient * channel.dcOut[(size_t) s];
                channel.dcIn[(size_t) s] = x;
                channel.dcOut[(size_t) s] = blocked;
                x = blocked;
            }

            x *= makeup;

            for (auto filter : { bassFilter, middleFilter, trebleFilter })
                x = channel.amp[(size_t) filter].process (ampFilters[(size_t) filter], x);

            // Il finale: si piega, e sulle note forti "si siede" (la spinta cala un poco e torna piano)
            const auto size = std::abs (x);
            channel.sagEnvelope += (size - channel.sagEnvelope) * (size > channel.sagEnvelope ? sagAttack : sagRelease);
            const auto seated = 1.0f / (1.0f + sagAmount * channel.sagEnvelope * 3.0f);
            deepest = std::max (deepest, 1.0f - seated);
            x = std::tanh (x * powerDrive * seated) * powerMakeup;
            const auto blocked = x - channel.powerDcIn + dcCoefficient * channel.powerDcOut;
            channel.powerDcIn = x;
            channel.powerDcOut = blocked;
            samples[i] = channel.amp[presenceFilter].process (ampFilters[presenceFilter], blocked);
        }
    }

    oversampling->processSamplesDown (block);

    // 2. La cassa, poi il Mix con il pulito allineato
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    const auto withCabinet = cabinetOn->load() > 0.5f;
    auto peakOut = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto wetAmount = smoothMix.getNextValue();
        const auto level = smoothOutput.getNextValue();

        for (int c = 0; c < 2; ++c)
        {
            auto& channel = channels[(size_t) c];
            auto x = buffer.getSample (c, i);

            if (withCabinet)
            {
                for (int f = 0; f < numCabinetFilters; ++f)
                    x = channel.cabinet[(size_t) f].process (cabinetFilters[(size_t) f], x);

                channel.room.push (x);
                auto room = x;

                for (size_t t = 0; t < 3; ++t)
                    room += roomGains[t] * channel.room.read (roomDelays[t]);

                x = room * roomNormal * cabinetGain;
            }

            const auto dry = channel.dry.exchange (dryChunk.getSample (c, i), latency);
            const auto out = (x * wetAmount + dry * (1.0f - wetAmount)) * level;
            buffer.setSample (c, i, out);
            peakOut = std::max (peakOut, std::abs (out));
        }
    }

    inputPeak.store (peakIn);
    outputPeak.store (peakOut);
    sagShown.store (deepest);
    juce::ignoreUnused (midiMessages);
}

juce::AudioProcessorEditor* AmpProcessor::createEditor()
{
    return new AmpEditor (*this);
}
