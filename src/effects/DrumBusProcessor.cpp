#include "DrumBusProcessor.h"
#include "DrumBusEditor.h"
#include "CompressorProcessor.h"

namespace
{
    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String signedPercent (float value, int)
    {
        const auto amount = juce::roundToInt (value * 100.0f);
        return amount == 0 ? juce::String ("0 %") : (amount > 0 ? "+" : "") + juce::String (amount) + " %";
    }

    juce::String decibels (float value, int) { return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB"; }

    juce::String milliseconds (float value, int)
    {
        return value >= 1000.0f ? juce::String (value / 1000.0f, 2) + " s"
             : value < 10.0f    ? juce::String (value, 1) + " ms"
                                : juce::String (juce::roundToInt (value)) + " ms";
    }

    juce::NormalisableRange<float> skewed (float low, float high, float centre, float step = 0.0f)
    {
        juce::NormalisableRange<float> range (low, high, step);
        range.setSkewForCentre (centre);
        return range;
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    float toDb (float level) noexcept { return 20.0f * std::log10 (std::max (level, 1.0e-5f)); }

    constexpr float maxShapeDb = 12.0f; // Punch e Body alzano o abbassano al massimo di tanto
}

DrumBusProcessor::DrumBusProcessor()
    : SolEffect ("Drum Bus", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    character = get ("character");
    glue = get ("glue");
    punch = get ("punch");
    body = get ("body");
    drive = get ("drive");
    boom = get ("boom");
    boomTune = get ("boomTune");
    air = get ("air");
    width = get ("width");
    mix = get ("mix");
    output = get ("output");
    autoGain = get ("autoGain");
    ratio = get ("ratio");
    attack = get ("attack");
    release = get ("release");
    autoRelease = get ("autoRelease");
    knee = get ("knee");
    makeup = get ("makeup");
    detector = get ("detector");
    keyHpf = get ("keyHpf");
}

juce::String DrumBusProcessor::characterName (Character which)
{
    static const std::array<const char*, numCharacters> names { "Clean", "Punch", "Vintage" };
    return names[(size_t) juce::jlimit (0, numCharacters - 1, (int) which)];
}

SaturationProcessor::Mode DrumBusProcessor::saturationFor (Character which)
{
    switch (which)
    {
        case Character::clean:   return SaturationProcessor::Mode::tape;
        case Character::punch:   return SaturationProcessor::Mode::transistor;
        case Character::vintage: return SaturationProcessor::Mode::tube;
    }

    return SaturationProcessor::Mode::tape;
}

DrumBusProcessor::Glue DrumBusProcessor::glueFor (float amount, float ratioValue, float kneeDb, Character which) noexcept
{
    // Più Glue: la soglia scende (fino a -30 dB), il Ratio arriva al suo valore pieno (a metà Glue è a metà strada)
    // e il ginocchio si allarga (la compressione entra più dolce)
    amount = juce::jlimit (0.0f, 1.0f, amount);
    return { -30.0f * amount,
             1.0f + (std::max (1.0f, ratioValue) - 1.0f) * (0.5f + 0.5f * amount),
             kneeDb + 6.0f * amount + (which == Character::vintage ? 6.0f : 0.0f) };
}

juce::AudioProcessorValueTreeState::ParameterLayout DrumBusProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray characters;

    for (int i = 0; i < numCharacters; ++i)
        characters.add (characterName ((Character) i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto signedPc = Attributes().withStringFromValueFunction (signedPercent);
    const auto dB = Attributes().withStringFromValueFunction (decibels);
    const auto ms = Attributes().withStringFromValueFunction (milliseconds);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("character", 1), "Character", characters, 0),
                std::make_unique<Float> (ParameterID ("glue", 1), "Glue", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pc),
                std::make_unique<Float> (ParameterID ("punch", 1), "Punch", NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPc),
                std::make_unique<Float> (ParameterID ("body", 1), "Body", NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPc),
                std::make_unique<Float> (ParameterID ("drive", 1), "Drive", NormalisableRange<float> (0.0f, 1.0f), 0.1f, pc),
                std::make_unique<Float> (ParameterID ("boom", 1), "Boom", NormalisableRange<float> (0.0f, 1.0f), 0.0f, pc),
                std::make_unique<Float> (ParameterID ("boomTune", 1), "Boom tune", logRange (30.0f, 150.0f), 55.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); })),
                std::make_unique<Float> (ParameterID ("air", 1), "Air", NormalisableRange<float> (0.0f, 1.0f), 0.0f, pc),
                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 2.0f), 1.0f, pc),
                std::make_unique<Float> (ParameterID ("mix", 1), "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, pc),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterBool> (ParameterID ("autoGain", 1), "Auto gain", true),
                std::make_unique<Float> (ParameterID ("ratio", 1), "Ratio", skewed (1.0f, 10.0f, 3.0f, 0.01f), 3.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1) + " : 1"; })),
                std::make_unique<Float> (ParameterID ("attack", 1), "Attack", skewed (0.1f, 100.0f, 10.0f), 10.0f, ms),
                std::make_unique<Float> (ParameterID ("release", 1), "Release", skewed (10.0f, 1500.0f, 150.0f), 120.0f, ms),
                std::make_unique<AudioParameterBool> (ParameterID ("autoRelease", 1), "Auto release", true),
                std::make_unique<Float> (ParameterID ("knee", 1), "Knee", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (value, 1) + " dB"; })),
                std::make_unique<Float> (ParameterID ("makeup", 1), "Makeup", NormalisableRange<float> (0.0f, 18.0f, 0.1f), 0.0f, dB),
                std::make_unique<AudioParameterChoice> (ParameterID ("detector", 1), "Detector", StringArray { "Peak", "RMS" }, 0),
                std::make_unique<Float> (ParameterID ("keyHpf", 1), "Key HPF", logRange (20.0f, 300.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 21.0f ? String ("off") : EqFilters::hzText (value); })));
    return layout;
}

//==============================================================================

const std::vector<DrumBusProcessor::StartingPoint>& DrumBusProcessor::startingPoints()
{
    // Tutti i valori, così un punto di partenza non si porta dietro niente del precedente
    const auto point = [] (const char* name, int which, float glueValue, float punchValue, float bodyValue, float driveValue, float boomValue, float tune,
                           float airValue, float widthValue, float mixValue, float ratioValue, float attackMs, float releaseMs, int rms, float hpf)
    {
        return StartingPoint { name, { { "character", (float) which }, { "glue", glueValue }, { "punch", punchValue }, { "body", bodyValue },
                                       { "drive", driveValue }, { "boom", boomValue }, { "boomTune", tune }, { "air", airValue },
                                       { "width", widthValue }, { "mix", mixValue }, { "output", 0.0f }, { "autoGain", 1.0f },
                                       { "ratio", ratioValue }, { "attack", attackMs }, { "release", releaseMs }, { "autoRelease", 1.0f },
                                       { "knee", 6.0f }, { "makeup", 0.0f }, { "detector", (float) rms }, { "keyHpf", hpf } } };
    };

    static const std::vector<StartingPoint> points {
        point ("Gentle Polish",    0, 0.25f, 0.10f, 0.10f, 0.10f, 0.00f, 55.0f, 0.15f, 1.0f, 1.0f, 2.0f, 20.0f, 150.0f, 0, 60.0f),
        point ("Soft Glue",        0, 0.35f, 0.00f, 0.00f, 0.00f, 0.00f, 55.0f, 0.00f, 1.0f, 1.0f, 1.5f, 30.0f, 200.0f, 1, 20.0f),
        point ("Electronic Punch", 1, 0.40f, 0.45f, -0.10f, 0.20f, 0.20f, 55.0f, 0.20f, 1.0f, 1.0f, 4.0f, 15.0f, 80.0f, 0, 20.0f),
        point ("Tight Techno",     1, 0.50f, 0.30f, -0.35f, 0.25f, 0.30f, 50.0f, 0.10f, 1.0f, 1.0f, 4.0f, 8.0f, 60.0f, 0, 40.0f),
        point ("Liquid DnB",       0, 0.35f, 0.35f, 0.15f, 0.15f, 0.10f, 55.0f, 0.30f, 1.2f, 1.0f, 3.0f, 10.0f, 100.0f, 0, 60.0f),
        point ("Hip-hop Knock",    2, 0.45f, 0.40f, 0.20f, 0.30f, 0.35f, 60.0f, 0.00f, 1.0f, 1.0f, 4.0f, 25.0f, 120.0f, 0, 20.0f),
        point ("Rock Room",        2, 0.55f, 0.20f, 0.45f, 0.30f, 0.15f, 70.0f, 0.20f, 1.1f, 1.0f, 3.0f, 20.0f, 200.0f, 1, 80.0f),
        point ("Vintage Tape",     2, 0.30f, 0.00f, 0.20f, 0.45f, 0.00f, 55.0f, 0.00f, 1.0f, 1.0f, 2.0f, 30.0f, 300.0f, 1, 20.0f),
        point ("Parallel Smash",   1, 0.85f, 0.20f, 0.30f, 0.40f, 0.10f, 55.0f, 0.10f, 1.0f, 0.4f, 8.0f, 1.0f, 60.0f, 0, 20.0f),
        point ("808 Boom",         0, 0.20f, 0.20f, 0.00f, 0.25f, 0.60f, 45.0f, 0.00f, 1.0f, 1.0f, 3.0f, 15.0f, 120.0f, 0, 100.0f),
    };

    return points;
}

void DrumBusProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
}

//==============================================================================

void DrumBusProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);

    // Il Drive a 4 volte i campioni, come la Saturation: filtri a fase lineare, ritardo intero (il suono pulito del
    // Mix si allinea, e il ritardo è dichiarato: gli altri canali aspettano)
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    latency = juce::roundToInt (oversampling->getLatencyInSamples());
    setLatencySamples (latency);

    for (auto& channel : channels)
        channel.dry.allocate (latency + 1);

    dryChunk.setSize (2, maxBlock);

    smoothDrive.reset (sampleRate * 4.0, 0.05);
    smoothMix.reset (sampleRate, 0.05);
    smoothOutput.reset (sampleRate, 0.05);
    smoothMakeup.reset (sampleRate, 0.05);
    smoothWidth.reset (sampleRate, 0.05);
    reset();
}

void DrumBusProcessor::reset()
{
    if (oversampling != nullptr)
        oversampling->reset();

    for (auto& channel : channels)
    {
        for (auto& state : channel.states)
            state.reset();

        for (auto& state : channel.key)
            state.reset();

        channel.dry.clear();
        channel.dcIn = channel.dcOut = 0.0f;
    }

    punchFast = punchSlow = bodyFast = bodySlow = held = shapeDb = 0.0f;
    heldLeft = 0;
    hitArmed = true;
    fastReduction = slowReduction = meanSquare = 0.0f;
    sideLow = 0.0f;
    meanIn = meanOut = 0.0;
    compensation = 1.0f;

    const auto which = (Character) juce::jlimit (0, numCharacters - 1, (int) character->load());
    smoothDrive.setCurrentAndTargetValue (SaturationProcessor::driveGainFor (saturationFor (which), drive->load() * 0.6f));
    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothMakeup.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (makeup->load()));
    smoothWidth.setCurrentAndTargetValue (width->load());

    historyCountdown = 0;
    historyIn = historyOut = historyReduction = 0.0f;
    historyHit = false;

    for (auto* values : { &inputLevels, &outputLevels })
        for (auto& value : *values)
            value.store (0.0f);

    for (auto& point : history)
        for (auto& value : point)
            value.store (0.0f);

    reductionDb.store (0.0f);
    punchDb.store (0.0f);
    bodyDb.store (0.0f);
    saturation.store (0.0f);
}

void DrumBusProcessor::updateFilters()
{
    const auto rate = currentSampleRate;
    const auto which = (Character) juce::jlimit (0, numCharacters - 1, (int) character->load());
    const auto vintage = which == Character::vintage;
    const auto boomAmount = boom->load();
    const auto airAmount = air->load();

    // Vintage: gli alti arrotondati e un filo di rotondità sotto, come un vecchio banco
    filters[vintageHigh] = vintage ? EqFilters::lowPass (rate, 15000.0, 0.6) : EqFilters::Coefficients {};
    filters[vintageLow] = vintage ? EqFilters::peak (rate, 90.0, 1.5, 0.8) : EqFilters::Coefficients {};

    // Boom: una campana sulla nota della cassa, più alta e più stretta (risuona) quanto più la giri
    filters[boomFilter] = boomAmount > 0.001f ? EqFilters::peak (rate, boomTune->load(), 12.0 * boomAmount, 0.9 + 1.5 * boomAmount)
                                              : EqFilters::Coefficients {};
    filters[airFilter] = airAmount > 0.001f ? EqFilters::highShelf (rate, 9000.0, 9.0 * airAmount, 0.6) : EqFilters::Coefficients {};

    keyFiltered = keyHpf->load() > 21.0f;
    keyFilter = keyFiltered ? EqFilters::highPass (rate, keyHpf->load(), 0.71) : EqFilters::Coefficients {};
}

void DrumBusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0 || oversampling == nullptr)
        return;

    updateFilters();
    const auto which = (Character) juce::jlimit (0, numCharacters - 1, (int) character->load());
    const auto mode = saturationFor (which);
    const auto saturationBias = which == Character::vintage ? 0.3f : 0.0f;
    const auto sr = (float) currentSampleRate;
    const auto follow = [sr] (float seconds) { return 1.0f - std::exp (-1.0f / (std::max (0.00002f, seconds) * sr)); };
    const auto hold = [sr] (float seconds) { return std::exp (-1.0f / (std::max (0.00005f, seconds) * sr)); };

    // Punch: un inviluppo veloce e uno lento nell'attacco; il lento lascia andare dopo, così nella coda il veloce gli
    // passa sotto e Punch tace. Il carattere decide quanto è secco l'attacco che sente
    const auto punchFastAttack = follow (which == Character::punch ? 0.0002f : which == Character::vintage ? 0.0015f : 0.0005f);
    const auto punchSlowAttack = follow (which == Character::punch ? 0.015f : which == Character::vintage ? 0.03f : 0.02f);
    const auto punchFastRelease = follow (0.05f), punchSlowRelease = follow (0.2f);
    const auto punchWeight = which == Character::punch ? 1.2f : which == Character::vintage ? 0.8f : 1.0f;

    // Body: tutti e due salgono subito insieme (sull'attacco Body tace), nella coda il lento resta su (la parte che
    // suona ancora) e il veloce scende
    const auto bodyFastRelease = follow (0.03f);
    const auto bodySlowRelease = follow (which == Character::vintage ? 1.2f : 0.8f);
    const auto holdSamples = juce::roundToInt (0.012 * currentSampleRate);
    const auto heldFall = follow (0.002f), shapeSmoothing = follow (0.0003f);
    const auto punchAmount = punch->load(), bodyAmount = body->load();

    // Il compressore (Punch: l'attacco più lento lascia passare il colpo; Vintage: il rilascio più lungo)
    const auto settings = glueFor (glue->load(), ratio->load(), knee->load(), which);
    const auto glueOn = glue->load() > 0.0005f;
    const auto attackSeconds = attack->load() / 1000.0f * (which == Character::punch ? 1.6f : 1.0f);
    const auto releaseSeconds = release->load() / 1000.0f * (which == Character::vintage ? 1.3f : 1.0f);
    const auto attackCoefficient = hold (attackSeconds), releaseCoefficient = hold (releaseSeconds);
    const auto slowAttackCoefficient = hold (0.3f), slowReleaseCoefficient = hold (std::max (0.4f, releaseSeconds * 5.0f));
    const auto rmsCoefficient = hold (0.01f);
    const auto useAutoRelease = autoRelease->load() > 0.5f;
    const auto useRms = detector->load() > 0.5f;

    const auto averaging = follow (1.5f), settling = follow (0.5f);
    const auto automatic = autoGain->load() > 0.5f;
    const auto sideCoefficient = follow (1.0f / (juce::MathConstants<float>::twoPi * 120.0f));
    const auto samplesPerPoint = std::max (1, juce::roundToInt (currentSampleRate / historyRate));

    smoothDrive.setTargetValue (SaturationProcessor::driveGainFor (mode, drive->load() * 0.6f));
    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothMakeup.setTargetValue (juce::Decibels::decibelsToGain (makeup->load()));
    smoothWidth.setTargetValue (width->load());

    std::array<float, 2> peakIn {}, peakOut {};
    float lastReduction = 0.0f, lastPunch = 0.0f, lastBody = 0.0f;
    double cleanEnergy = 0.0, dirtEnergy = 0.0;

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const auto count = std::min (maxBlock, numSamples - start);
        std::array<float*, 2> data { buffer.getWritePointer (0, start), buffer.getWritePointer (1, start) };

        // 1. A campioni normali: Punch, Body e Glue ascoltano tutti il suono che entra, e il loro guadagno va insieme
        for (int i = 0; i < count; ++i)
        {
            const auto left = data[0][i], right = data[1][i];
            peakIn[0] = std::max (peakIn[0], std::abs (left));
            peakIn[1] = std::max (peakIn[1], std::abs (right));
            dryChunk.setSample (0, i, left);
            dryChunk.setSample (1, i, right);
            meanIn += averaging * (0.5 * ((double) left * left + (double) right * right) - meanIn);

            const auto level = std::max (std::abs (left), std::abs (right));

            // Punch, Body e i colpi sentono il picco tenuto 12 ms: un suono fermo (anche una cassa a 50 Hz) dà un
            // livello fermo, senza l'onda dentro, e un suono fermo non cambia
            if (level >= held)
            {
                held = level;
                heldLeft = holdSamples;
            }
            else if (heldLeft > 0)
            {
                --heldLeft;
            }
            else
            {
                held += heldFall * (level - held);
            }

            punchFast += (held > punchFast ? punchFastAttack : punchFastRelease) * (held - punchFast);
            punchSlow += (held > punchSlow ? punchSlowAttack : punchSlowRelease) * (held - punchSlow);
            const auto transient = std::max (0.0f, toDb (punchFast) - toDb (punchSlow));

            bodyFast = held > bodyFast ? held : bodyFast + bodyFastRelease * (held - bodyFast);
            bodySlow = held > bodySlow ? held : bodySlow + bodySlowRelease * (held - bodySlow);
            const auto sustain = std::max (0.0f, toDb (bodySlow) - toDb (bodyFast));

            const auto punchGain = juce::jlimit (-maxShapeDb, maxShapeDb, punchAmount * punchWeight * transient);
            const auto bodyGain = juce::jlimit (-maxShapeDb, maxShapeDb, bodyAmount * sustain);

            // I colpi (per il pannello): un attacco netto e abbastanza forte; si riarma quando l'attacco è finito
            if (hitArmed && transient > 6.0f && held > 0.01f)
            {
                hitArmed = false;
                historyHit = true;
                lastHit.store (std::min (1.0f, held));
                hitCount.fetch_add (1, std::memory_order_relaxed);
            }
            else if (! hitArmed && transient < 1.5f)
            {
                hitArmed = true;
            }

            // Glue: quello che ascolta (senza i bassi, se c'è il Key HPF), Peak o RMS; Vintage mezzo e mezzo
            auto heard = level;

            if (keyFiltered)
            {
                const auto filtered = [this] (size_t c, float x)
                {
                    auto& key = channels[c].key;
                    return std::abs (key[1].process (keyFilter, key[0].process (keyFilter, x))); // 24 dB per ottava
                };

                heard = std::max (filtered (0, left), filtered (1, right));
            }

            meanSquare = rmsCoefficient * meanSquare + (1.0f - rmsCoefficient) * heard * heard;
            const auto rms = std::sqrt (meanSquare) * juce::MathConstants<float>::sqrt2;
            const auto detected = useRms ? rms : (which == Character::vintage ? 0.5f * (heard + rms) : heard);

            auto reduction = 0.0f;

            if (glueOn)
            {
                const auto target = CompressorProcessor::reductionFor (toDb (detected), settings.thresholdDb, settings.ratio, settings.kneeDb);
                fastReduction = target + (fastReduction - target) * (target > fastReduction ? attackCoefficient : releaseCoefficient);
                reduction = fastReduction;

                if (useAutoRelease)
                {
                    slowReduction = target + (slowReduction - target) * (target > slowReduction ? slowAttackCoefficient : slowReleaseCoefficient);
                    reduction = std::max (fastReduction, std::min (slowReduction, target + 6.0f));
                }
            }
            else
            {
                fastReduction = slowReduction = 0.0f;
            }

            // Punch e Body insieme, appena ammorbiditi (0.3 ms: niente scalini nel suono quando Body si ferma sull'attacco)
            shapeDb += shapeSmoothing * (punchGain + bodyGain - shapeDb);
            const auto gain = juce::Decibels::decibelsToGain (shapeDb - reduction) * smoothMakeup.getNextValue();
            data[0][i] = left * gain;
            data[1][i] = right * gain;

            historyIn = std::max (historyIn, level);
            historyReduction = std::max (historyReduction, reduction);
            lastReduction = reduction;
            lastPunch = punchGain;
            lastBody = bodyGain;
        }

        // 2. Drive, a 4 volte i campioni: le curve della Saturation, al volume di prima (un suono piccolo esce uguale,
        //    le punte si piegano). Con il Drive quasi a zero si passa piano piano al suono pulito
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) start, (size_t) count);
        auto up = oversampling->processSamplesUp (block);
        const auto upCount = up.getNumSamples();

        for (size_t i = 0; i < upCount; ++i)
        {
            const auto gainIn = smoothDrive.getNextValue();
            const auto blend = juce::jlimit (0.0f, 1.0f, (gainIn - 1.0f) * 4.0f);

            for (size_t c = 0; c < 2; ++c)
            {
                auto* samples = up.getChannelPointer (c);
                const auto x = samples[i];
                const auto shaped = SaturationProcessor::shape (mode, x, gainIn, saturationBias, 0.0f) / gainIn;
                const auto y = x + (shaped - x) * blend;
                cleanEnergy += (double) x * x;
                dirtEnergy += (double) (y - x) * (y - x);
                samples[i] = y;
            }
        }

        oversampling->processSamplesDown (block);

        // 3. Dopo: via la continua, Vintage, Boom, Air, Width; Auto gain; il Mix con il suono pulito allineato
        for (int i = 0; i < count; ++i)
        {
            std::array<float, 2> wet {};

            for (size_t c = 0; c < 2; ++c)
            {
                auto& channel = channels[c];
                auto value = data[c][i];
                const auto blocked = value - channel.dcIn + 0.9999f * channel.dcOut;
                channel.dcIn = value;
                channel.dcOut = blocked;
                value = blocked;

                for (auto filter : { vintageHigh, vintageLow, boomFilter, airFilter })
                    value = channel.states[(size_t) filter].process (filters[(size_t) filter], value);

                wet[c] = value;
            }

            // Width: il lato si allarga o si stringe, ma i suoi bassi (sotto 120 Hz) non si allargano mai: la cassa
            // e il basso restano al centro
            const auto amount = smoothWidth.getNextValue();
            const auto middle = 0.5f * (wet[0] + wet[1]);
            const auto side = 0.5f * (wet[0] - wet[1]);
            sideLow += sideCoefficient * (side - sideLow);
            const auto newSide = sideLow * std::min (1.0f, amount) + (side - sideLow) * amount;
            wet[0] = middle + newSide;
            wet[1] = middle - newSide;

            meanOut += averaging * (0.5 * ((double) wet[0] * wet[0] + (double) wet[1] * wet[1]) - meanOut);

            // Auto gain: quello che esce forte come quello che entra (misurato piano, su un secondo e mezzo: segue il
            // brano, non i singoli colpi). Nel silenzio resta dov'è
            if (automatic)
            {
                if (meanIn > 1.0e-7 && meanOut > 1.0e-12)
                    compensation += settling * (juce::jlimit (0.0625f, 4.0f, (float) std::sqrt (meanIn / meanOut)) - compensation);
            }
            else
            {
                compensation += settling * (1.0f - compensation);
            }

            const auto mixAmount = smoothMix.getNextValue();
            const auto gainOut = smoothOutput.getNextValue();
            auto loudest = 0.0f;

            for (size_t c = 0; c < 2; ++c)
            {
                const auto dry = channels[c].dry.exchange (dryChunk.getSample ((int) c, i), latency);
                const auto out = (wet[c] * compensation * mixAmount + dry * (1.0f - mixAmount)) * gainOut;
                data[c][i] = out;
                peakOut[c] = std::max (peakOut[c], std::abs (out));
                loudest = std::max (loudest, std::abs (out));
            }

            // La storia, 120 punti al secondo
            historyOut = std::max (historyOut, loudest);

            if (--historyCountdown <= 0)
            {
                historyCountdown = samplesPerPoint;
                const auto at = (size_t) historyWrite.load (std::memory_order_relaxed);
                history[at][0].store (historyIn, std::memory_order_relaxed);
                history[at][1].store (historyOut, std::memory_order_relaxed);
                history[at][2].store (historyReduction, std::memory_order_relaxed);
                history[at][3].store (historyHit ? 1.0f : 0.0f, std::memory_order_relaxed);
                historyWrite.store ((int) ((at + 1) & (historySize - 1)), std::memory_order_release);
                historyIn = historyOut = historyReduction = 0.0f;
                historyHit = false;
            }
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));

    for (size_t c = 0; c < 2; ++c)
    {
        inputLevels[c].store (std::max (peakIn[c], inputLevels[c].load() * fall));
        outputLevels[c].store (std::max (peakOut[c], outputLevels[c].load() * fall));
    }

    reductionDb.store (lastReduction);
    punchDb.store (lastPunch);
    bodyDb.store (lastBody);

    // Quanto sporca il Drive: lo sporco aggiunto rispetto al suono (-40 dB = niente, -6 dB = tanto)
    const auto dirt = cleanEnergy > 1.0e-9 ? juce::Decibels::gainToDecibels ((float) std::sqrt (dirtEnergy / cleanEnergy), -100.0f) : -100.0f;
    saturation.store (std::max (juce::jlimit (0.0f, 1.0f, (dirt + 40.0f) / 34.0f), saturation.load() * fall));
}

DrumBusProcessor::Point DrumBusProcessor::getHistory (int index) const noexcept
{
    const auto at = (size_t) ((historyWrite.load (std::memory_order_acquire) + index) & (historySize - 1));
    const auto& values = history[at];
    return { values[0].load (std::memory_order_relaxed), values[1].load (std::memory_order_relaxed), values[2].load (std::memory_order_relaxed),
             values[3].load (std::memory_order_relaxed) > 0.5f };
}

juce::AudioProcessorEditor* DrumBusProcessor::createEditor()
{
    return new DrumBusEditor (*this);
}
