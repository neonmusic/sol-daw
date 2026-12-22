#include "CompressorProcessor.h"
#include "CompressorEditor.h"

namespace
{
    constexpr auto sourceProperty = "sidechainSource"; // la sorgente del sidechain, nello stato: "track:5"

    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }

    juce::String milliseconds (float value, int)
    {
        return value >= 1000.0f ? juce::String (value / 1000.0f, 2) + " s"
             : value < 10.0f    ? juce::String (value, 1) + " ms"
                                : juce::String (juce::roundToInt (value)) + " ms";
    }

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::NormalisableRange<float> skewed (float low, float high, float centre, float step = 0.0f)
    {
        juce::NormalisableRange<float> range (low, high, step);
        range.setSkewForCentre (centre);
        return range;
    }

    // Una saturazione calda: la tangente un po' spostata dà le armoniche pari, come una valvola. Divisa per la sua
    // pendenza a zero: un suono piccolo esce uguale, solo le punte si arrotondano
    float warm (float sample)
    {
        constexpr float bias = 0.25f;
        static const float slope = 1.0f - std::tanh (bias) * std::tanh (bias);
        return (std::tanh (sample + bias) - std::tanh (bias)) / slope;
    }
}

CompressorProcessor::CompressorProcessor()
    : SolEffect ("Compressor", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    threshold = get ("threshold");
    ratio = get ("ratio");
    knee = get ("knee");
    attack = get ("attack");
    release = get ("release");
    autoRelease = get ("autoRelease");
    detector = get ("detector");
    color = get ("color");
    mix = get ("mix");
    output = get ("output");
    autoGain = get ("autoGain");
    sidechainOn = get ("scOn");
    sidechainTap = get ("scTap");
    sidechainGain = get ("scGain");
    sidechainMix = get ("scMix");
    sidechainListen = get ("scListen");
    eqOn = get ("eqOn");
    eqType = get ("eqType");
    eqFrequency = get ("eqFreq");
    eqQ = get ("eqQ");
}

juce::AudioProcessorValueTreeState::ParameterLayout CompressorProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto dB = Attributes().withStringFromValueFunction (decibels);
    const auto ms = Attributes().withStringFromValueFunction (milliseconds);
    const auto pc = Attributes().withStringFromValueFunction (percent);

    layout.add (std::make_unique<Float> (ParameterID ("threshold", 1), "Threshold", NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -18.0f, dB),
                std::make_unique<Float> (ParameterID ("ratio", 1), "Ratio", skewed (1.0f, 20.0f, 4.0f, 0.01f), 4.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return value >= 19.95f ? String ("inf : 1") : String (value, value < 10.0f ? 1 : 0) + " : 1";
                                         })),
                std::make_unique<Float> (ParameterID ("knee", 1), "Knee", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f, dB),
                std::make_unique<Float> (ParameterID ("attack", 1), "Attack", skewed (0.1f, 100.0f, 10.0f), 10.0f, ms),
                std::make_unique<Float> (ParameterID ("release", 1), "Release", skewed (10.0f, 2000.0f, 150.0f), 120.0f, ms),
                std::make_unique<AudioParameterBool> (ParameterID ("autoRelease", 1), "Auto release", true),
                std::make_unique<AudioParameterChoice> (ParameterID ("detector", 1), "Detector", StringArray { "Peak", "RMS" }, 0),
                std::make_unique<Float> (ParameterID ("color", 1), "Color", NormalisableRange<float> (0.0f, 1.0f), 0.2f, pc),
                std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, pc),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", false),
                std::make_unique<AudioParameterBool> (ParameterID ("scOn", 1), "Sidechain", false),
                std::make_unique<AudioParameterChoice> (ParameterID ("scTap", 1), "Sidechain tap", StringArray { "Pre FX", "Post FX", "Post fader" }, 1,
                                                        AudioParameterChoiceAttributes().withAutomatable (false)),
                std::make_unique<Float> (ParameterID ("scGain", 1), "Sidechain gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB),
                std::make_unique<Float> (ParameterID ("scMix", 1), "Sidechain mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, pc),
                std::make_unique<AudioParameterBool> (ParameterID ("scListen", 1), "Sidechain listen", false,
                                                      AudioParameterBoolAttributes().withAutomatable (false)),
                std::make_unique<AudioParameterBool> (ParameterID ("eqOn", 1), "Sidechain EQ", false),
                std::make_unique<AudioParameterChoice> (ParameterID ("eqType", 1), "Sidechain EQ type",
                                                        StringArray { "High-pass", "Band-pass", "Low-pass", "Bell" }, 2),
                std::make_unique<Float> (ParameterID ("eqFreq", 1), "Sidechain EQ freq", skewed (20.0f, 20000.0f, 1000.0f), 150.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int)
                                         {
                                             return value >= 1000.0f ? String (value / 1000.0f, value >= 10000.0f ? 1 : 2) + " kHz"
                                                                     : String (roundToInt (value)) + " Hz";
                                         })),
                std::make_unique<Float> (ParameterID ("eqQ", 1), "Sidechain EQ Q", skewed (0.1f, 10.0f, 1.0f), 0.71f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 2); })));
    return layout;
}

void CompressorProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;

    for (auto* smoothed : { &mixValue, &outputGain, &makeupGain })
        smoothed->reset (sampleRate, 0.03);

    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maximumExpectedSamplesPerBlock), 1 };

    // I coefficienti si fanno qui, già della misura giusta: dopo si cambiano solo i numeri (niente memoria nuova
    // nel thread audio)
    for (auto& filter : eq)
    {
        filter.coefficients = filterFor (Filter::lowPass, sampleRate, 150.0f, 0.71f);
        filter.prepare (spec);
    }

    currentFrequency = -1.0f;
    reset();
}

void CompressorProcessor::reset()
{
    fastReduction = slowReduction = smoothReduction = meanSquare = 0.0f;
    dcIn = {};
    dcOut = {};

    for (auto& filter : eq)
        filter.reset();

    mixValue.setCurrentAndTargetValue (mix->load());
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    makeupGain.setCurrentAndTargetValue (1.0f);
    reduction.store (0.0f);

    for (auto* levels : { &inputLevels, &outputLevels })
        for (auto& level : *levels)
            level.store (0.0f);
}

float CompressorProcessor::reductionFor (float inputDb, float thresholdDb, float ratioValue, float kneeDb)
{
    const auto over = inputDb - thresholdDb;
    const auto slope = 1.0f - 1.0f / std::max (1.0f, ratioValue);

    if (kneeDb > 0.0f && std::abs (over) <= kneeDb / 2.0f)
        return slope * (over + kneeDb / 2.0f) * (over + kneeDb / 2.0f) / (2.0f * kneeDb);

    return over > 0.0f ? slope * over : 0.0f;
}

float CompressorProcessor::reductionFor (float inputDb) const
{
    const auto r = ratio->load();
    return reductionFor (inputDb, threshold->load(), r >= 19.95f ? 1000.0f : r, knee->load());
}

std::array<float, 6> CompressorProcessor::arrayFor (Filter type, double sampleRate, float frequency, float q)
{
    using Make = juce::dsp::IIR::ArrayCoefficients<float>;
    frequency = juce::jlimit (20.0f, (float) sampleRate * 0.45f, frequency);
    q = std::max (0.1f, q);

    switch (type)
    {
        case Filter::highPass: return Make::makeHighPass (sampleRate, frequency, q);
        case Filter::bandPass: return Make::makeBandPass (sampleRate, frequency, q);
        case Filter::lowPass:  return Make::makeLowPass (sampleRate, frequency, q);
        case Filter::bell:     return Make::makePeakFilter (sampleRate, frequency, q, juce::Decibels::decibelsToGain (bellGainDb));
    }

    return Make::makeLowPass (sampleRate, frequency, q);
}

juce::dsp::IIR::Coefficients<float>::Ptr CompressorProcessor::filterFor (Filter type, double sampleRate, float frequency, float q)
{
    return new juce::dsp::IIR::Coefficients<float> (arrayFor (type, sampleRate, frequency, q));
}

void CompressorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    // Il suono della sorgente arriva nei canali 2 e 3 (se il sidechain è acceso e la sorgente c'è)
    const auto sidechain = sidechainOn->load() > 0.5f && buffer.getNumChannels() >= 4;
    receivingSidechain.store (sidechain);

    const auto type = (Filter) juce::jlimit (0, 3, (int) eqType->load());
    const auto frequency = eqFrequency->load(), q = eqQ->load();

    if (type != currentType || std::abs (frequency - currentFrequency) > 0.01f || std::abs (q - currentQ) > 0.001f)
    {
        const auto values = arrayFor (type, currentSampleRate, frequency, q);

        for (auto& filter : eq)
            *filter.coefficients = values;

        currentType = type;
        currentFrequency = frequency;
        currentQ = q;
    }

    const auto sr = (float) currentSampleRate;
    const auto coefficientFor = [sr] (float seconds) { return std::exp (-1.0f / (std::max (0.00005f, seconds) * sr)); };
    const auto attackCoefficient = coefficientFor (attack->load() / 1000.0f);
    const auto releaseSeconds = release->load() / 1000.0f;

    // Il rilascio passa da due stadi uguali uno dopo l'altro: invece di scattare su subito (e poi trascinarsi) il suono
    // resta giù un momento, poi risale morbido e arriva in cima in circa Release: la "bolla" del pumping. Con un quinto
    // di Release per stadio, a Release è tornato su del 96%
    const auto releaseCoefficient = coefficientFor (releaseSeconds / 5.0f);
    const auto slowAttackCoefficient = coefficientFor (0.3f);
    const auto slowReleaseCoefficient = coefficientFor (std::max (0.4f, releaseSeconds * 5.0f));
    const auto rmsCoefficient = coefficientFor (0.01f);
    const auto useAutoRelease = autoRelease->load() > 0.5f;
    const auto useRms = detector->load() > 0.5f;
    const auto colorAmount = color->load();
    const auto listen = sidechain && sidechainListen->load() > 0.5f;
    const auto filtered = eqOn->load() > 0.5f;
    const auto sourceGain = juce::Decibels::decibelsToGain (sidechainGain->load());
    const auto sourceMix = sidechainMix->load();

    const auto thresholdDb = threshold->load(), kneeDb = knee->load();
    const auto ratioValue = ratio->load() >= 19.95f ? 1000.0f : ratio->load();

    // Auto gain: rimette metà di quello che la curva toglie a un suono a 0 dB (un aiuto, non una misura esatta)
    makeupGain.setTargetValue (autoGain->load() > 0.5f ? juce::Decibels::decibelsToGain (reductionFor (0.0f, thresholdDb, ratioValue, kneeDb) * 0.5f) : 1.0f);
    mixValue.setTargetValue (mix->load());
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    const float* sourceLeft = sidechain ? buffer.getReadPointer (2) : nullptr;
    const float* sourceRight = sidechain ? buffer.getReadPointer (3) : nullptr;

    std::array<float, 2> peakIn {}, peakOut {};
    const auto historyStep = std::max (1, (int) (currentSampleRate / 60.0));
    auto sourceAt = sourceWrite.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryLeft = left[i], dryRight = right[i];
        peakIn[0] = std::max (peakIn[0], std::abs (dryLeft));
        peakIn[1] = std::max (peakIn[1], std::abs (dryRight));

        // Quello che il compressore ascolta: il suono proprio, la sorgente (filtrata) o un po' tutti e due
        auto level = std::max (std::abs (dryLeft), std::abs (dryRight));
        auto heardLeft = 0.0f, heardRight = 0.0f;

        if (sidechain)
        {
            source[(size_t) sourceAt].store (0.5f * (sourceLeft[i] + sourceRight[i]), std::memory_order_relaxed);
            sourceAt = (sourceAt + 1) % sourceSize;

            heardLeft = sourceLeft[i] * sourceGain;
            heardRight = sourceRight[i] * sourceGain;

            if (filtered)
            {
                heardLeft = eq[0].processSample (heardLeft);
                heardRight = eq[1].processSample (heardRight);
            }

            level += (std::max (std::abs (heardLeft), std::abs (heardRight)) - level) * sourceMix;
        }

        if (useRms)
        {
            meanSquare = rmsCoefficient * meanSquare + (1.0f - rmsCoefficient) * level * level;
            level = std::sqrt (meanSquare) * juce::MathConstants<float>::sqrt2; // un seno: stesso livello del picco
        }

        const auto levelDb = juce::Decibels::gainToDecibels (level, -120.0f);
        const auto target = reductionFor (levelDb, thresholdDb, ratioValue, kneeDb);

        fastReduction = target + (fastReduction - target) * (target > fastReduction ? attackCoefficient : releaseCoefficient);
        auto amount = fastReduction;

        if (useAutoRelease)
        {
            // Il lento tiene giù solo mentre il suono continua a superare la soglia (le note lunghe non pompano), al più
            // 6 dB oltre la curva; quando il suono smette (fra un colpo e l'altro) lascia libero il rilascio, così il
            // pumping resta intero
            slowReduction = target + (slowReduction - target) * (target > slowReduction ? slowAttackCoefficient : slowReleaseCoefficient);
            amount = std::max (fastReduction, std::min (slowReduction, target + std::min (6.0f, 3.0f * target)));
        }

        // Il secondo stadio del rilascio (in giù segue subito)
        smoothReduction = amount >= smoothReduction ? amount : amount + (smoothReduction - amount) * releaseCoefficient;
        amount = smoothReduction;

        const auto gain = juce::Decibels::decibelsToGain (-amount) * makeupGain.getNextValue();
        auto wetLeft = dryLeft * gain, wetRight = dryRight * gain;

        // Color: più comprime, più scalda
        if (colorAmount > 0.001f)
        {
            const auto drive = 1.0f + colorAmount * 2.5f * (0.4f + 0.6f * std::min (amount, 12.0f) / 12.0f);
            std::array<float*, 2> wet { &wetLeft, &wetRight };

            for (size_t c = 0; c < 2; ++c)
            {
                const auto saturated = warm (*wet[c] * drive) / drive;
                const auto coloured = *wet[c] + (saturated - *wet[c]) * colorAmount;

                // La saturazione storta sposta lo zero: si toglie la parte ferma (un filtro a 7 Hz)
                dcOut[c] = coloured - dcIn[c] + 0.999f * dcOut[c];
                dcIn[c] = coloured;
                *wet[c] = dcOut[c];
            }
        }

        const auto wetAmount = mixValue.getNextValue();
        const auto outGain = outputGain.getNextValue();

        if (listen)
        {
            left[i] = heardLeft;
            right[i] = heardRight;
        }
        else
        {
            left[i] = (dryLeft + (wetLeft - dryLeft) * wetAmount) * outGain;
            right[i] = (dryRight + (wetRight - dryRight) * wetAmount) * outGain;
        }

        peakOut[0] = std::max (peakOut[0], std::abs (left[i]));
        peakOut[1] = std::max (peakOut[1], std::abs (right[i]));

        // La storia della riduzione: il punto più giù ogni sessantesimo di secondo
        historyMax = std::max (historyMax, amount);

        if (++historyCount >= historyStep)
        {
            const auto at = historyWrite.load (std::memory_order_relaxed);
            history[(size_t) at].store (historyMax, std::memory_order_relaxed);
            historyWrite.store ((at + 1) % historySize, std::memory_order_release);
            historyCount = 0;
            historyMax = 0.0f;
        }

        if (i == numSamples - 1)
        {
            reduction.store (amount);
            detectorDb.store (levelDb);
        }
    }

    sourceWrite.store (sourceAt, std::memory_order_release);

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }
}

float CompressorProcessor::getHistory (int index) const
{
    const auto at = (historyWrite.load (std::memory_order_acquire) + index) % historySize;
    return history[(size_t) at].load (std::memory_order_relaxed);
}

float CompressorProcessor::getSourceSample (int index) const
{
    const auto at = (sourceWrite.load (std::memory_order_acquire) + index) % sourceSize;
    return source[(size_t) at].load (std::memory_order_relaxed);
}

Sidechain::Request CompressorProcessor::request() const
{
    if (sidechainOn->load() < 0.5f)
        return {};

    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), (Sidechain::Tap) juce::jlimit (0, 2, (int) sidechainTap->load()) };
}

void CompressorProcessor::setSidechainSource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> CompressorProcessor::getSidechainSource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void CompressorProcessor::readSource()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
}

void CompressorProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readSource();
}

const std::vector<EffectPresets::Factory>& CompressorProcessor::factoryPresets()
{
    // detector: 0 Peak, 1 RMS; eqType: 0 High-pass, 1 Band-pass, 2 Low-pass, 3 Bell. Il sidechain ascolta la traccia
    // scelta nel cassetto (il preset non la cambia)
    static const std::vector<EffectPresets::Factory> presets {
        { "Pumping bass", "the kick ducks the bass (sidechain)",
          { { "threshold", -30.0f }, { "ratio", 8.0f }, { "knee", 6.0f }, { "attack", 0.5f }, { "release", 300.0f }, { "autoRelease", 0.0f },
            { "color", 0.15f }, { "scOn", 1.0f }, { "eqOn", 1.0f }, { "eqType", 2.0f }, { "eqFreq", 150.0f } } },
        { "Synthwave pump", "slow, wide bubble (sidechain)",
          { { "threshold", -28.0f }, { "ratio", 6.0f }, { "knee", 8.0f }, { "attack", 2.0f }, { "release", 420.0f }, { "autoRelease", 0.0f },
            { "color", 0.25f }, { "scOn", 1.0f }, { "eqOn", 1.0f }, { "eqType", 2.0f }, { "eqFreq", 150.0f } } },
        { "Big EDM pump", "everything ducks hard (sidechain)",
          { { "threshold", -38.0f }, { "ratio", 20.0f }, { "knee", 3.0f }, { "attack", 0.1f }, { "release", 260.0f }, { "autoRelease", 0.0f },
            { "color", 0.1f }, { "scOn", 1.0f }, { "eqOn", 1.0f }, { "eqType", 2.0f }, { "eqFreq", 120.0f } } },
        { "Gentle glue", "holds a bus together",
          { { "threshold", -18.0f }, { "ratio", 2.0f }, { "knee", 12.0f }, { "attack", 30.0f }, { "release", 250.0f }, { "autoRelease", 1.0f },
            { "detector", 1.0f }, { "color", 0.1f } } },
        { "Punchy drums", "lets the hit through, then grabs",
          { { "threshold", -20.0f }, { "ratio", 4.0f }, { "knee", 4.0f }, { "attack", 15.0f }, { "release", 150.0f }, { "autoRelease", 0.0f },
            { "color", 0.3f }, { "mix", 0.75f } } },
        { "Bass leveller", "every note the same level",
          { { "threshold", -22.0f }, { "ratio", 4.0f }, { "knee", 6.0f }, { "attack", 5.0f }, { "release", 180.0f }, { "autoRelease", 1.0f },
            { "detector", 1.0f }, { "color", 0.2f } } },
        { "Smooth vocal", "even and close",
          { { "threshold", -24.0f }, { "ratio", 3.0f }, { "knee", 10.0f }, { "attack", 5.0f }, { "release", 200.0f }, { "autoRelease", 1.0f },
            { "detector", 1.0f }, { "color", 0.15f } } },
        { "Parallel smash", "crushed, mixed under the original",
          { { "threshold", -35.0f }, { "ratio", 10.0f }, { "knee", 3.0f }, { "attack", 1.0f }, { "release", 120.0f }, { "autoRelease", 0.0f },
            { "color", 0.5f }, { "mix", 0.4f }, { "autoGain", 1.0f } } },
        { "Starting point", "the values of a new Compressor", {} } };

    return presets;
}

juce::AudioProcessorEditor* CompressorProcessor::createEditor()
{
    return new CompressorEditor (*this);
}
