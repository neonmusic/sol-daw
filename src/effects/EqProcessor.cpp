#include "EqProcessor.h"
#include "EqEditor.h"

namespace
{
    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }

    // Le frequenze in ottave: metà manopola è circa 630 Hz, come sul grafico
    juce::NormalisableRange<float> frequencyRange()
    {
        return { 20.0f, 20000.0f,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    constexpr std::array<int, EqProcessor::numBands> defaultTypes { 0, 1, 2, 2, 2, 2, 4, 5 };
    constexpr std::array<float, EqProcessor::numBands> defaultFrequencies { 40.0f, 100.0f, 250.0f, 600.0f, 1500.0f, 3500.0f, 8000.0f, 18000.0f };
}

EqProcessor::EqProcessor()
    : SolEffect ("EQ", createLayout())
{
    for (int i = 0; i < numBands; ++i)
    {
        auto& band = bands[(size_t) i];
        band.on = parameters.getRawParameterValue (id ("on", i));
        band.type = parameters.getRawParameterValue (id ("type", i));
        band.frequency = parameters.getRawParameterValue (id ("freq", i));
        band.gain = parameters.getRawParameterValue (id ("gain", i));
        band.q = parameters.getRawParameterValue (id ("q", i));
        band.slope = parameters.getRawParameterValue (id ("slope", i));
        band.where = parameters.getRawParameterValue (id ("where", i));
    }

    output = parameters.getRawParameterValue ("output");
}

juce::String EqProcessor::whereName (Where where)
{
    static const std::array<const char*, 5> names { "Stereo", "Left", "Right", "Mid", "Side" };
    return names[(size_t) juce::jlimit (0, 4, (int) where)];
}

juce::String EqProcessor::whereShort (Where where)
{
    static const std::array<const char*, 5> names { "", "L", "R", "M", "S" };
    return names[(size_t) juce::jlimit (0, 4, (int) where)];
}

juce::AudioProcessorValueTreeState::ParameterLayout EqProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray types;

    for (int i = 0; i < EqFilters::numTypes; ++i)
        types.add (EqFilters::nameOf ((EqFilters::Type) i));

    for (int i = 0; i < numBands; ++i)
    {
        const auto name = "Band " + String (i + 1) + " ";
        NormalisableRange<float> qRange (0.1f, 18.0f, 0.01f);
        qRange.setSkewForCentre (1.0f);

        layout.add (std::make_unique<AudioParameterBool> (ParameterID (id ("on", i), 1), name + "On", false),
                    std::make_unique<AudioParameterChoice> (ParameterID (id ("type", i), 1), name + "Type", types, defaultTypes[(size_t) i]),
                    std::make_unique<AudioParameterFloat> (ParameterID (id ("freq", i), 1), name + "Freq", frequencyRange(), defaultFrequencies[(size_t) i],
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (
                                                               [] (float value, int) { return EqFilters::hzText (value); })),
                    std::make_unique<AudioParameterFloat> (ParameterID (id ("gain", i), 1), name + "Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (decibels)),
                    std::make_unique<AudioParameterFloat> (ParameterID (id ("q", i), 1), name + "Q", qRange, 0.71f,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (
                                                               [] (float value, int) { return String (value, 2); })),
                    std::make_unique<AudioParameterChoice> (ParameterID (id ("slope", i), 1), name + "Slope",
                                                            StringArray { "12 dB/oct", "24 dB/oct", "48 dB/oct" }, 1),
                    std::make_unique<AudioParameterChoice> (ParameterID (id ("where", i), 1), name + "Apply to",
                                                            StringArray { "Stereo", "Left", "Right", "Mid", "Side" }, 0));
    }

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (decibels)));
    return layout;
}

EqProcessor::BandSettings EqProcessor::settingsOf (int index) const
{
    BandSettings settings;

    if (! juce::isPositiveAndBelow (index, numBands))
        return settings;

    const auto& band = bands[(size_t) index];
    settings.on = band.on->load() > 0.5f;
    settings.type = (EqFilters::Type) juce::jlimit (0, EqFilters::numTypes - 1, (int) band.type->load());
    settings.frequency = band.frequency->load();
    settings.gain = band.gain->load();
    settings.q = band.q->load();
    settings.slope = std::array<int, 3> { 12, 24, 48 }[(size_t) juce::jlimit (0, 2, (int) band.slope->load())];
    settings.where = (Where) juce::jlimit (0, 4, (int) band.where->load());
    return settings;
}

float EqProcessor::bandDecibels (int band, double hz) const
{
    const auto settings = settingsOf (band);
    const auto rate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    return (float) EqFilters::design (settings.type, rate, settings.frequency, EqFilters::hasGain (settings.type) ? settings.gain : 0.0f,
                                      settings.q, settings.slope).decibels (hz, rate);
}

float EqProcessor::totalDecibels (double hz) const
{
    auto total = 0.0f;

    for (int i = 0; i < numBands; ++i)
        if (settingsOf (i).on)
            total += bandDecibels (i, hz);

    return total;
}

void EqProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    outputGain.reset (sampleRate, 0.03);

    for (auto& band : bands)
    {
        band.smoothFrequency.reset (sampleRate, 0.03);
        band.smoothQ.reset (sampleRate, 0.03);
        band.smoothGain.reset (sampleRate, 0.03);
        band.amount.reset (sampleRate, 0.02);
    }

    reset();
}

void EqProcessor::reset()
{
    for (auto& band : bands)
    {
        band.smoothFrequency.setCurrentAndTargetValue (band.frequency->load());
        band.smoothQ.setCurrentAndTargetValue (band.q->load());
        band.smoothGain.setCurrentAndTargetValue (band.gain->load());
        band.amount.setCurrentAndTargetValue (band.on->load() > 0.5f ? 1.0f : 0.0f);
        band.currentType = -1;

        for (auto& chain : band.chains)
            chain.reset();
    }

    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));

    for (auto& state : listenStates)
        state.reset();

    for (auto& level : levels)
        level.store (0.0f);
}

void EqProcessor::processBand (Band& band, float* left, float* right, int count)
{
    if (! band.amount.isSmoothing() && band.amount.getTargetValue() < 0.5f)
    {
        for (auto& chain : band.chains)
            chain.reset();

        return;
    }

    const auto type = (EqFilters::Type) juce::jlimit (0, EqFilters::numTypes - 1, (int) band.type->load());
    const auto slopeIndex = juce::jlimit (0, 2, (int) band.slope->load());
    const auto where = (Where) juce::jlimit (0, 4, (int) band.where->load());
    auto changed = false;

    // Tipo, pendenza o lato nuovi: la memoria del filtro di prima non serve più
    if ((int) type != band.currentType || slopeIndex != band.currentSlope || (int) where != band.currentWhere)
    {
        if (band.currentType >= 0)
            for (auto& chain : band.chains)
                chain.reset();

        band.currentType = (int) type;
        band.currentSlope = slopeIndex;
        band.currentWhere = (int) where;
        changed = true;
    }

    changed = changed || band.smoothFrequency.isSmoothing() || band.smoothQ.isSmoothing() || band.smoothGain.isSmoothing();
    const auto frequency = band.smoothFrequency.skip (count);
    const auto q = band.smoothQ.skip (count);
    const auto gain = band.smoothGain.skip (count);

    if (changed)
        band.design = EqFilters::design (type, currentSampleRate, frequency, EqFilters::hasGain (type) ? gain : 0.0f, q,
                                         std::array<int, 3> { 12, 24, 48 }[(size_t) slopeIndex]);

    auto& first = band.chains[0];
    auto& second = band.chains[1];
    const auto& design = band.design;

    for (int i = 0; i < count; ++i)
    {
        const auto amount = band.amount.getNextValue();
        const auto blend = [amount] (float dry, float wet) { return dry + amount * (wet - dry); };

        switch (where)
        {
            case Where::stereo:
                left[i] = blend (left[i], first.process (design, left[i]));
                right[i] = blend (right[i], second.process (design, right[i]));
                break;

            case Where::left:  left[i] = blend (left[i], first.process (design, left[i])); break;
            case Where::right: right[i] = blend (right[i], first.process (design, right[i])); break;

            case Where::mid:
            case Where::side:
            {
                auto mid = 0.5f * (left[i] + right[i]);
                auto side = 0.5f * (left[i] - right[i]);

                if (where == Where::mid)
                    mid = blend (mid, first.process (design, mid));
                else
                    side = blend (side, first.process (design, side));

                left[i] = mid + side;
                right[i] = mid - side;
                break;
            }
        }
    }
}

void EqProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    for (auto& band : bands)
    {
        band.smoothFrequency.setTargetValue (band.frequency->load());
        band.smoothQ.setTargetValue (band.q->load());
        band.smoothGain.setTargetValue (band.gain->load());
        band.amount.setTargetValue (band.on->load() > 0.5f ? 1.0f : 0.0f);
    }

    const auto listen = listenBand.load();

    if (listen != currentListen)
    {
        for (auto& state : listenStates)
            state.reset();

        // Tornando dall'ascolto, le bande ripartono pulite
        if (listen < 0)
            for (auto& band : bands)
                for (auto& chain : band.chains)
                    chain.reset();

        currentListen = listen;
    }

    if (juce::isPositiveAndBelow (listen, numBands))
    {
        // Listen: solo la fascia della banda (per i tagli e gli shelf, quello che toccano)
        const auto settings = settingsOf (listen);
        using EqFilters::Type;

        switch (settings.type)
        {
            case Type::lowCut:
            case Type::lowShelf:  listenFilter = EqFilters::lowPass (currentSampleRate, settings.frequency, 0.71); break;
            case Type::highCut:
            case Type::highShelf: listenFilter = EqFilters::highPass (currentSampleRate, settings.frequency, 0.71); break;
            case Type::bell:
            case Type::notch:     listenFilter = EqFilters::bandPass (currentSampleRate, settings.frequency, std::max (0.7f, settings.q)); break;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            left[i] = listenStates[0].process (listenFilter, left[i]);
            right[i] = listenStates[1].process (listenFilter, right[i]);
        }
    }
    else
    {
        // A pezzi di 16 campioni: le bande che si muovono rifanno i loro numeri spesso, senza scatti
        for (int start = 0; start < numSamples; start += 16)
        {
            const auto count = std::min (16, numSamples - start);

            for (auto& band : bands)
                processBand (band, left + start, right + start, count);
        }
    }

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    auto peakLeft = 0.0f, peakRight = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = outputGain.getNextValue();
        left[i] *= gain;
        right[i] *= gain;
        peakLeft = std::max (peakLeft, std::abs (left[i]));
        peakRight = std::max (peakRight, std::abs (right[i]));
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    levels[0].store (std::max (peakLeft, levels[0].load() * fall));
    levels[1].store (std::max (peakRight, levels[1].load() * fall));
    spectrum.push (left, right, numSamples);
}

juce::AudioProcessorEditor* EqProcessor::createEditor()
{
    return new EqEditor (*this);
}
