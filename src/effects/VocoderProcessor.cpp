#include "VocoderProcessor.h"
#include "VocoderEditor.h"

namespace
{
    using Algorithm = VocoderProcessor::Algorithm;
    using Source = VocoderProcessor::Source;

    constexpr auto sourceProperty = "keySource";   // l'altro canale (modulator o carrier), nello stato: "track:5"
    constexpr auto notesProperty = "notesTrack";   // la traccia MIDI che suona il synth

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String seconds (float value, int)
    {
        return value >= 1.0f ? juce::String (value, 2) + " s" : juce::String (juce::roundToInt (value * 1000.0f)) + " ms";
    }

    juce::String milliseconds (float value, int)
    {
        return value < 10.0f ? juce::String (value, 1) + " ms" : juce::String (juce::roundToInt (value)) + " ms";
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    float toDb (float level) noexcept { return 20.0f * std::log10 (std::max (level, 1.0e-6f)); }

    // Quanto si "appiattisce" il carrier, per algoritmo (1 = del tutto: il volume segue solo la voce)
    constexpr std::array<float, VocoderProcessor::numAlgorithms> whitening { 0.85f, 0.7f, 0.5f, 1.0f, 0.8f, 1.0f, 0.85f };

    // Quanto sono larghe le bande, per algoritmo
    constexpr std::array<float, VocoderProcessor::numAlgorithms> widths { 1.0f, 1.6f, 1.2f, 0.9f, 1.2f, 1.0f, 1.0f };
}

VocoderProcessor::VocoderProcessor()
    : SolEffect ("Vocoder", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    modulator = get ("modulator");
    modGain = get ("modGain");
    modLowCut = get ("modLowCut");
    drone = get ("drone");
    droneNote = get ("droneNote");
    carrier = get ("carrier");
    wave1 = get ("wave1");
    wave2 = get ("wave2");
    tune2 = get ("tune2");
    oscMix = get ("oscMix");
    unison = get ("unison");
    detune = get ("detune");
    cutoff = get ("cutoff");
    resonance = get ("resonance");
    synthAttack = get ("synthAttack");
    synthDecay = get ("synthDecay");
    synthSustain = get ("synthSustain");
    synthRelease = get ("synthRelease");
    voiceMode = get ("voiceMode");
    glide = get ("glide");
    algorithm = get ("algorithm");
    formant = get ("formant");
    attack = get ("attack");
    release = get ("release");
    bands = get ("bands");
    sens = get ("sens");
    response = get ("response");
    unvoiced = get ("unvoiced");
    hfThru = get ("hfThru");
    stereo = get ("stereo");
    characterOn = get ("characterOn");
    size = get ("size");
    bright = get ("bright");
    nasal = get ("nasal");
    breath = get ("breath");
    robot = get ("robot");
    choir = get ("choir");
    freeze = get ("freeze");
    pitch = get ("pitch");
    fxOn = get ("fxOn");
    chorus = get ("chorus");
    reverb = get ("reverb");
    roomSize = get ("roomSize");
    width = get ("width");
    mix = get ("mix");
    output = get ("output");
}

juce::String VocoderProcessor::algorithmName (Algorithm which)
{
    static const std::array<const char*, numAlgorithms> names { "Classic", "Smooth", "Vintage", "Robotic", "Choir", "Spectral", "Creative" };
    return names[(size_t) juce::jlimit (0, numAlgorithms - 1, (int) which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout VocoderProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray algorithms, waves;

    for (int i = 0; i < numAlgorithms; ++i)
        algorithms.add (algorithmName ((Algorithm) i));

    for (int i = 0; i < VocoderSynth::numWaves; ++i)
        waves.add (VocoderSynth::waveName ((VocoderSynth::Wave) i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };
    const auto decibels = Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; });
    const auto semitones = Attributes().withStringFromValueFunction ([] (float value, int)
    {
        const auto steps = roundToInt (value);
        return (steps > 0 ? "+" : "") + String (steps) + " st";
    });
    const auto hz = Attributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); });
    const auto time = Attributes().withStringFromValueFunction (seconds);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("modulator", 1), "Modulator", StringArray { "This track", "Key" }, 0),
                std::make_unique<Float> (ParameterID ("modGain", 1), "Modulator gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, decibels),
                std::make_unique<Float> (ParameterID ("modLowCut", 1), "Modulator low cut", logRange (20.0f, 500.0f), 80.0f, hz),
                std::make_unique<AudioParameterBool> (ParameterID ("drone", 1), "Drone", true),
                std::make_unique<Float> (ParameterID ("droneNote", 1), "Drone note", NormalisableRange<float> (24.0f, 96.0f, 1.0f), 48.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return MidiMessage::getMidiNoteName (roundToInt (value), true, true, 3); })),
                std::make_unique<AudioParameterChoice> (ParameterID ("carrier", 1), "Carrier", StringArray { "Synth", "This track", "Key" }, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("wave1", 1), "Osc 1", waves, 0),
                std::make_unique<AudioParameterChoice> (ParameterID ("wave2", 1), "Osc 2", waves, 2),
                std::make_unique<Float> (ParameterID ("tune2", 1), "Osc 2 tune", NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 12.0f, semitones),
                unit ("oscMix", "Osc mix", 0.3f),
                std::make_unique<Float> (ParameterID ("unison", 1), "Unison", NormalisableRange<float> (1.0f, 5.0f, 1.0f), 3.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)); })),
                std::make_unique<Float> (ParameterID ("detune", 1), "Detune", NormalisableRange<float> (0.0f, 50.0f, 0.1f), 12.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + " ct"; })),
                std::make_unique<Float> (ParameterID ("cutoff", 1), "Cutoff", logRange (200.0f, 20000.0f), 14000.0f, hz),
                unit ("resonance", "Resonance", 0.1f),
                std::make_unique<Float> (ParameterID ("synthAttack", 1), "Synth attack", logRange (0.001f, 2.0f), 0.005f, time),
                std::make_unique<Float> (ParameterID ("synthDecay", 1), "Synth decay", logRange (0.005f, 3.0f), 0.4f, time),
                unit ("synthSustain", "Synth sustain", 1.0f),
                std::make_unique<Float> (ParameterID ("synthRelease", 1), "Synth release", logRange (0.005f, 4.0f), 0.2f, time),
                std::make_unique<AudioParameterChoice> (ParameterID ("voiceMode", 1), "Voice mode", StringArray { "Poly", "Mono" }, 0),
                std::make_unique<Float> (ParameterID ("glide", 1), "Glide", logRange (0.001f, 1.0f), 0.001f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return value < 0.0015f ? String ("off") : seconds (value, 0); })),

                std::make_unique<AudioParameterChoice> (ParameterID ("algorithm", 1), "Algorithm", algorithms, 0),
                std::make_unique<Float> (ParameterID ("formant", 1), "Formant", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " st"; })),
                std::make_unique<Float> (ParameterID ("attack", 1), "Attack", logRange (0.5f, 100.0f), 4.0f, Attributes().withStringFromValueFunction (milliseconds)),
                std::make_unique<Float> (ParameterID ("release", 1), "Release", logRange (5.0f, 1000.0f), 60.0f, Attributes().withStringFromValueFunction (milliseconds)),
                std::make_unique<Float> (ParameterID ("bands", 1), "Bands", NormalisableRange<float> (8.0f, 32.0f, 1.0f), 20.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)); })),
                std::make_unique<Float> (ParameterID ("sens", 1), "Sens", NormalisableRange<float> (-90.0f, -20.0f, 0.5f), -60.0f, decibels),
                unit ("response", "Response", 0.5f),
                unit ("unvoiced", "Unvoiced", 0.6f),
                unit ("hfThru", "HF thru", 0.3f),
                unit ("stereo", "Stereo", 0.3f),

                std::make_unique<AudioParameterBool> (ParameterID ("characterOn", 1), "Character on", true),
                std::make_unique<AudioParameterChoice> (ParameterID ("size", 1), "Vocal size", StringArray { "Small", "Normal", "Large" }, 1),
                unit ("bright", "Bright", 0.2f),
                unit ("nasal", "Nasal", 0.0f),
                unit ("breath", "Breath", 0.1f),
                unit ("robot", "Robot", 0.0f),
                unit ("choir", "Choir", 0.0f),

                std::make_unique<AudioParameterBool> (ParameterID ("freeze", 1), "Freeze", false),
                std::make_unique<Float> (ParameterID ("pitch", 1), "Pitch", NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f, semitones),

                std::make_unique<AudioParameterBool> (ParameterID ("fxOn", 1), "FX on", false),
                unit ("chorus", "Chorus", 0.3f),
                unit ("reverb", "Reverb", 0.2f),
                unit ("roomSize", "Room size", 0.4f),

                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 2.0f), 1.0f, pc),
                unit ("mix", "Mix", 1.0f),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, decibels));
    return layout;
}

//==============================================================================

const std::vector<VocoderProcessor::StartingPoint>& VocoderProcessor::startingPoints()
{
    // Ogni punto parte dai valori iniziali, poi cambia quello che serve
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "modGain", 0.0f }, { "modLowCut", 80.0f }, { "drone", 1.0f }, { "droneNote", 48.0f },
            { "wave1", 0.0f }, { "wave2", 2.0f }, { "tune2", 12.0f }, { "oscMix", 0.3f }, { "unison", 3.0f }, { "detune", 12.0f }, { "cutoff", 14000.0f },
            { "resonance", 0.1f }, { "synthAttack", 0.005f }, { "synthDecay", 0.4f }, { "synthSustain", 1.0f }, { "synthRelease", 0.2f }, { "voiceMode", 0.0f },
            { "glide", 0.001f }, { "algorithm", 0.0f }, { "formant", 0.0f }, { "attack", 4.0f }, { "release", 60.0f }, { "bands", 20.0f }, { "sens", -60.0f },
            { "response", 0.5f }, { "unvoiced", 0.6f }, { "hfThru", 0.3f }, { "stereo", 0.3f }, { "characterOn", 1.0f }, { "size", 1.0f }, { "bright", 0.2f },
            { "nasal", 0.0f }, { "breath", 0.1f }, { "robot", 0.0f }, { "choir", 0.0f }, { "freeze", 0.0f }, { "pitch", 0.0f }, { "fxOn", 0.0f },
            { "chorus", 0.3f }, { "reverb", 0.2f }, { "roomSize", 0.4f }, { "width", 1.0f }, { "mix", 1.0f }, { "output", 0.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Classic Vocoder", {}),
        point ("Robot Talk", { { "algorithm", 3 }, { "unison", 1 }, { "oscMix", 0.0f }, { "voiceMode", 1 }, { "bands", 16 } }),
        point ("Smooth Pad Voice", { { "algorithm", 1 }, { "unison", 5 }, { "detune", 20.0f }, { "cutoff", 6000.0f }, { "synthAttack", 0.08f },
                                     { "synthRelease", 0.8f }, { "fxOn", 1 }, { "chorus", 0.4f }, { "reverb", 0.3f } }),
        point ("Vintage Strings", { { "algorithm", 2 }, { "wave2", 0 }, { "tune2", 0.0f }, { "oscMix", 0.5f }, { "detune", 18.0f }, { "cutoff", 5000.0f },
                                    { "bands", 12 }, { "synthAttack", 0.05f }, { "fxOn", 1 }, { "chorus", 0.6f } }),
        point ("Choir of Machines", { { "algorithm", 4 }, { "unison", 5 }, { "detune", 25.0f }, { "fxOn", 1 }, { "reverb", 0.45f }, { "roomSize", 0.7f } }),
        point ("Spectral Clear", { { "algorithm", 5 }, { "hfThru", 0.4f }, { "unvoiced", 0.7f } }),
        point ("Creative Smear", { { "algorithm", 6 }, { "release", 250.0f }, { "stereo", 0.8f }, { "fxOn", 1 }, { "reverb", 0.4f } }),
        point ("Deep Monster", { { "formant", -6.0f }, { "size", 2 }, { "pitch", -12 }, { "bright", 0.0f } }),
        point ("Tiny Bots", { { "formant", 6.0f }, { "size", 0 }, { "pitch", 12 }, { "robot", 0.6f } }),
        point ("Whisper", { { "wave1", 4 }, { "oscMix", 0.0f }, { "unison", 1 }, { "unvoiced", 1.0f }, { "breath", 0.5f } }),
        point ("Talking Bass", { { "voiceMode", 1 }, { "unison", 1 }, { "oscMix", 0.5f }, { "tune2", -12.0f }, { "wave2", 1 }, { "cutoff", 2500.0f },
                                 { "resonance", 0.3f }, { "droneNote", 36.0f }, { "bands", 14 }, { "hfThru", 0.1f } }),
    };

    return points;
}

void VocoderProcessor::applyStartingPoint (const StartingPoint& point)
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

Source VocoderProcessor::modulatorSource() const
{
    return (int) modulator->load() == 1 ? Source::key : Source::thisTrack;
}

Source VocoderProcessor::carrierSource() const
{
    const auto chosen = (int) carrier->load();
    const auto wanted = chosen == 1 ? Source::thisTrack : chosen == 2 ? Source::key : Source::synth;
    return wanted == modulatorSource() ? Source::synth : wanted;
}

void VocoderProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);
    synth.prepare (sampleRate);
    carrierBuffer.setSize (2, maxBlock);
    dryBuffer.setSize (2, maxBlock);
    modulatorBuffer.assign ((size_t) maxBlock, 0.0f);

    for (auto& band : bandList)
        band.trail.assign ((size_t) (0.2 * sampleRate) + 1, 0.0f);

    fft = std::make_unique<juce::dsp::FFT> (spectralOrder);
    window.assign (spectralSize, 0.0f);

    for (int n = 0; n < spectralSize; ++n)
        window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) spectralSize);

    for (auto* values : { &modulatorFifo, &frame, &modulatorSpectrum })
        values->assign (2 * spectralSize, 0.0f);

    for (auto* values : { &envelopeTemp, &frozenEnvelope, &modulatorEnvelope, &carrierEnvelopeSpectral })
        values->assign (spectralSize / 2 + 1, 0.0f);

    for (auto* buffers : { &carrierFifo, &carrierSpectrum, &accumulator, &outFifo })
        for (auto& values : *buffers)
            values.assign (2 * spectralSize, 0.0f);

    for (auto& ring : dryRing)
        ring.assign (2 * spectralSize, 0.0f);

    modulatorRing.assign (2 * spectralSize, 0.0f);

    chorusEffect.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
    chorusEffect.setRate (0.6f);
    chorusEffect.setDepth (0.25f);
    chorusEffect.setCentreDelay (9.0f);
    chorusEffect.setFeedback (0.0f);
    reverbEffect.setSampleRate (sampleRate);

    for (auto* smoothed : { &smoothMix, &smoothOutput, &smoothWidth, &smoothGain })
        smoothed->reset (sampleRate, 0.05);

    designedBands = -1;
    setLatencySamples ((Algorithm) (int) algorithm->load() == Algorithm::spectral ? spectralSize : 0);
    reset();
}

void VocoderProcessor::reset()
{
    synth.reset();

    for (auto& band : bandList)
    {
        for (auto& state : band.modulatorStates)
            state.reset();

        for (auto& side : band.carrierStates)
            for (auto& state : side)
                state.reset();

        band.envelope = band.carrierEnvelope = band.held = 0.0f;
        band.breath = band.breathTarget = 1.0f;
        std::fill (band.trail.begin(), band.trail.end(), 0.0f);
        band.trailWrite = 0;
    }

    for (auto* states : { &lowCutStates, &hissStates, &bodyStates, &thruStates, &breathStates })
        for (auto& state : *states)
            state.reset();

    for (auto& side : colourStates)
        for (auto& state : side)
            state.reset();

    hissEnvelope = bodyEnvelope = voiceEnvelope = unvoicedAmount = 0.0f;

    for (auto* buffers : { &carrierFifo, &carrierSpectrum, &accumulator, &outFifo })
        for (auto& values : *buffers)
            std::fill (values.begin(), values.end(), 0.0f);

    for (auto* values : { &modulatorFifo, &modulatorEnvelope, &frozenEnvelope, &modulatorRing })
        std::fill (values->begin(), values->end(), 0.0f);

    for (auto& ring : dryRing)
        std::fill (ring.begin(), ring.end(), 0.0f);

    rover = spectralSize - spectralSize / 4;
    ringWrite = 0;
    frozenReady = false;
    chorusEffect.reset();
    reverbEffect.reset();

    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setCurrentAndTargetValue (width->load());
    smoothGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (modGain->load()));
}

float VocoderProcessor::noise() noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float) seed * (2.0f / 4294967295.0f) - 1.0f;
}

//==============================================================================
// Le bande

void VocoderProcessor::designBands (int count, Algorithm which)
{
    const auto shift = formant->load() + ((int) size->load() == 0 ? 2.0f : (int) size->load() == 2 ? -2.0f : 0.0f);
    const auto answer = response->load();

    if (count == designedBands && (int) which == designedAlgorithm && std::abs (shift - designedShift) < 0.01f && std::abs (answer - designedResponse) < 0.001f)
        return;

    designedBands = numBands = count;
    designedAlgorithm = (int) which;
    designedShift = shift;
    designedResponse = answer;
    twoStages = which != Algorithm::vintage;

    const auto octaves = std::log2 (highestHz() / lowestHz());
    const auto bandwidth = octaves / (float) count * juce::jmap (answer, 2.0f, 0.6f) * widths[(size_t) which];
    const auto spread = std::pow (2.0f, bandwidth);
    const auto q = std::sqrt (spread) / (spread - 1.0f) * (twoStages ? 0.78f : 1.0f);
    const auto ratio = std::pow (2.0f, shift / 12.0f);

    for (int b = 0; b < count; ++b)
    {
        auto& band = bandList[(size_t) b];
        const auto hz = lowestHz() * std::pow (highestHz() / lowestHz(), ((float) b + 0.5f) / (float) count);
        band.analysis = EqFilters::bandPass (currentSampleRate, hz, q);
        band.synthesis = EqFilters::bandPass (currentSampleRate, juce::jlimit (30.0, currentSampleRate * 0.45, (double) (hz * ratio)), q);
        band.trailLength = std::max (1, (int) ((double) b * 0.006 * currentSampleRate));
        band.trailLength = std::min (band.trailLength, (int) band.trail.size() - 1);
    }

    shownBands.store (count);
}

void VocoderProcessor::processBands (const float* voice, float* carrierLeft, float* carrierRight, int numSamples, Algorithm which) noexcept
{
    const auto sr = (float) currentSampleRate;
    const auto follow = [sr] (float secondsValue) { return 1.0f - std::exp (-1.0f / (std::max (0.00005f, secondsValue) * sr)); };
    const auto slow = which == Algorithm::smooth;
    const auto attackCoefficient = follow (attack->load() / 1000.0f * (slow ? 2.0f : 1.0f));
    const auto releaseCoefficient = follow (release->load() / 1000.0f * (slow ? 1.5f : 1.0f));
    const auto carrierAttack = follow (0.001f), carrierRelease = follow (0.04f);
    const auto threshold = juce::Decibels::decibelsToGain (sens->load());
    const auto whiten = whitening[(size_t) which];
    const auto reference = std::pow (0.1f, 1.0f - whiten);
    const auto robotAmount = std::max (characterOn->load() > 0.5f ? robot->load() : 0.0f, which == Algorithm::robotic ? 1.0f : 0.0f);
    const auto choirAmount = std::max (characterOn->load() > 0.5f ? choir->load() : 0.0f, which == Algorithm::choir ? 0.8f : 0.0f);
    const auto holdPeriod = std::max (1, (int) (sr / 25.0f));
    const auto frozen = freeze->load() > 0.5f;
    const auto creative = which == Algorithm::creative;
    const auto spreadAmount = stereo->load();
    const auto breathStep = follow (0.15f);

    // Stereo: le bande una a sinistra e una a destra (a zero tutte al centro, senza perdere volume)
    for (int b = 0; b < numBands; ++b)
    {
        const auto pan = (b % 2 == 0 ? -1.0f : 1.0f) * spreadAmount;
        bandList[(size_t) b].panLeft = std::sqrt (1.0f - pan);
        bandList[(size_t) b].panRight = std::sqrt (1.0f + pan);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto x = voice[i];
        const auto cl = carrierLeft[i], cr = carrierRight[i];
        auto outLeft = 0.0f, outRight = 0.0f;
        const auto sample = --holdCountdown <= 0;

        if (sample)
            holdCountdown = holdPeriod;

        // Prima: quanto è forte la voce in ogni banda
        for (int b = 0; b < numBands; ++b)
        {
            auto& band = bandList[(size_t) b];
            auto value = band.modulatorStates[0].process (band.analysis, x);

            if (twoStages)
                value = band.modulatorStates[1].process (band.analysis, value);

            if (! frozen)
            {
                const auto size = std::abs (value) * 1.5708f; // il raddrizzato di un seno vale 2/pi del picco
                band.envelope += (size > band.envelope ? attackCoefficient : releaseCoefficient) * (size - band.envelope);
            }

            // Robotic e Robot: la banda si ferma a scatti, 25 volte al secondo, e sale e scende a gradini di 4 dB
            if (sample)
                band.held = juce::Decibels::decibelsToGain (4.0f * std::round (toDb (band.envelope) / 4.0f));

            // Creative: la voce di ogni banda arriva un po' dopo (le alte più tardi)
            if (creative)
            {
                band.trail[(size_t) band.trailWrite] = band.envelope;
                band.trailWrite = (band.trailWrite + 1) % (int) band.trail.size();
            }
        }

        for (int b = 0; b < numBands; ++b)
        {
            auto& band = bandList[(size_t) b];

            // Creative: le bande al contrario (la voce bassa muove il carrier alto)
            auto& source = creative ? bandList[(size_t) (numBands - 1 - b)] : band;
            auto level = creative ? source.trail[(size_t) ((source.trailWrite - 1 - source.trailLength + (int) source.trail.size()) % (int) source.trail.size())]
                                  : source.envelope;
            level += (source.held - level) * robotAmount;

            // Sens: sotto la soglia la banda tace (piano piano)
            if (level < threshold)
                level *= (level / threshold) * (level / threshold);

            // Choir: ogni banda respira per conto suo
            if (choirAmount > 0.0f)
            {
                if (--band.breathLeft <= 0)
                {
                    band.breathLeft = (int) ((0.2f + 0.4f * std::abs (noise())) * sr);
                    band.breathTarget = juce::Decibels::decibelsToGain (5.0f * choirAmount * noise());
                }

                band.breath += breathStep * (band.breathTarget - band.breath);
                level *= band.breath;
            }

            auto left = band.carrierStates[0][0].process (band.synthesis, cl);
            auto right = band.carrierStates[1][0].process (band.synthesis, cr);

            if (twoStages)
            {
                left = band.carrierStates[0][1].process (band.synthesis, left);
                right = band.carrierStates[1][1].process (band.synthesis, right);
            }

            // Il carrier appiattito: la sua banda vale "1", la voce decide quanto
            const auto size = std::max (std::abs (left), std::abs (right)) * 1.5708f;
            band.carrierEnvelope += (size > band.carrierEnvelope ? carrierAttack : carrierRelease) * (size - band.carrierEnvelope);
            const auto gain = level / (std::pow (std::max (band.carrierEnvelope, 1.0e-4f), whiten) * reference);
            outLeft += left * gain * band.panLeft;
            outRight += right * gain * band.panRight;
        }

        carrierLeft[i] = outLeft;
        carrierRight[i] = outRight;
    }

    for (int b = 0; b < maxBands; ++b)
        bandLevels[(size_t) b].store (b < numBands ? juce::jlimit (0.0f, 1.0f, (toDb (bandList[(size_t) b].envelope) + 60.0f) / 60.0f) : 0.0f);
}

//==============================================================================
// Spectral: lo spettro intero

void VocoderProcessor::processSpectral (const float* voice, float* carrierLeft, float* carrierRight, int numSamples) noexcept
{
    const auto hop = spectralSize / 4;

    for (int i = 0; i < numSamples; ++i)
    {
        modulatorFifo[(size_t) rover] = voice[i];
        carrierFifo[0][(size_t) rover] = carrierLeft[i];
        carrierFifo[1][(size_t) rover] = carrierRight[i];
        carrierLeft[i] = outFifo[0][(size_t) (rover % hop)];
        carrierRight[i] = outFifo[1][(size_t) (rover % hop)];

        if (++rover >= spectralSize)
        {
            spectralFrame();

            for (auto* values : { &modulatorFifo, &carrierFifo[0], &carrierFifo[1] })
                std::copy (values->begin() + hop, values->begin() + spectralSize, values->begin());

            rover = spectralSize - hop;
        }
    }
}

void VocoderProcessor::spectralFrame() noexcept
{
    const auto bins = spectralSize / 2 + 1;
    const auto hop = spectralSize / 4;
    const auto scale = (float) hop / (0.375f * (float) spectralSize);
    const auto binHz = (float) currentSampleRate / (float) spectralSize;

    // La voce: le ampiezze, poi il loro inviluppo (la media dei logaritmi su ±140 Hz)
    for (int n = 0; n < spectralSize; ++n)
        modulatorSpectrum[(size_t) n] = modulatorFifo[(size_t) n] * window[(size_t) n];

    std::fill (modulatorSpectrum.begin() + spectralSize, modulatorSpectrum.end(), 0.0f);
    fft->performRealOnlyForwardTransform (modulatorSpectrum.data(), true);

    const auto smoothLogs = [bins] (std::vector<float>& magnitudes, std::vector<float>& temp, int reach)
    {
        for (int k = 0; k < bins; ++k)
            temp[(size_t) k] = std::log (magnitudes[(size_t) k] + 1.0e-9f);

        for (int k = 0; k < bins; ++k)
        {
            auto sum = 0.0f;
            auto count = 0;

            for (int j = std::max (0, k - reach); j <= std::min (bins - 1, k + reach); ++j, ++count)
                sum += temp[(size_t) j];

            magnitudes[(size_t) k] = std::exp (sum / (float) count);
        }
    };

    std::vector<float>& voiceMagnitudes = frame; // memoria di lavoro (le prime bins posizioni)

    for (int k = 0; k < bins; ++k)
    {
        const auto re = modulatorSpectrum[(size_t) (2 * k)], im = modulatorSpectrum[(size_t) (2 * k + 1)];
        voiceMagnitudes[(size_t) k] = std::sqrt (re * re + im * im);
    }

    smoothLogs (voiceMagnitudes, envelopeTemp, std::max (1, juce::roundToInt (140.0f / binHz)));

    // Attack e Release fra una finestra e l'altra; Freeze tiene l'ultimo inviluppo
    const auto frameSeconds = (float) hop / (float) currentSampleRate;
    const auto up = 1.0f - std::exp (-frameSeconds / std::max (0.0005f, attack->load() / 1000.0f));
    const auto down = 1.0f - std::exp (-frameSeconds / std::max (0.005f, release->load() / 1000.0f));
    const auto frozen = freeze->load() > 0.5f;

    if (! frozen || ! frozenReady)
    {
        for (int k = 0; k < bins; ++k)
        {
            const auto target = voiceMagnitudes[(size_t) k];
            auto& value = modulatorEnvelope[(size_t) k];
            value += (target > value ? up : down) * (target - value);
        }

        std::copy (modulatorEnvelope.begin(), modulatorEnvelope.begin() + bins, frozenEnvelope.begin());
        frozenReady = true;
    }

    const auto& shape = frozen ? frozenEnvelope : modulatorEnvelope;

    // Il carrier: lo spettro dei due lati e il suo inviluppo (più largo: le armoniche restano, il colore no)
    for (size_t c = 0; c < 2; ++c)
    {
        auto& s = carrierSpectrum[c];

        for (int n = 0; n < spectralSize; ++n)
            s[(size_t) n] = carrierFifo[c][(size_t) n] * window[(size_t) n];

        std::fill (s.begin() + spectralSize, s.end(), 0.0f);
        fft->performRealOnlyForwardTransform (s.data(), true);
    }

    for (int k = 0; k < bins; ++k)
    {
        const auto l = std::hypot (carrierSpectrum[0][(size_t) (2 * k)], carrierSpectrum[0][(size_t) (2 * k + 1)]);
        const auto r = std::hypot (carrierSpectrum[1][(size_t) (2 * k)], carrierSpectrum[1][(size_t) (2 * k + 1)]);
        carrierEnvelopeSpectral[(size_t) k] = 0.5f * (l + r);
    }

    smoothLogs (carrierEnvelopeSpectral, envelopeTemp, std::max (2, juce::roundToInt (400.0f / binHz)));

    // Ogni bin del carrier: diviso il suo inviluppo, per quello della voce (spostato dal Formant)
    const auto shift = formant->load() + ((int) size->load() == 0 ? 2.0f : (int) size->load() == 2 ? -2.0f : 0.0f);
    const auto ratio = std::pow (2.0f, shift / 12.0f);
    const auto threshold = juce::Decibels::decibelsToGain (sens->load()) * (float) spectralSize * 0.25f;
    const auto lowest = (int) (lowestHz() * 0.7f / binHz);

    for (int k = 0; k < bins; ++k)
    {
        const auto source = (float) k / ratio;
        const auto below = std::min ((int) source, bins - 2);
        const auto t = source - (float) below;
        auto level = source >= (float) (bins - 1) ? 0.0f : shape[(size_t) below] + (shape[(size_t) below + 1] - shape[(size_t) below]) * t;

        if (level < threshold)
            level *= (level / threshold) * (level / threshold);

        const auto gain = k < lowest ? 0.0f : level / std::max (carrierEnvelopeSpectral[(size_t) k], 1.0e-6f);

        for (size_t c = 0; c < 2; ++c)
        {
            carrierSpectrum[c][(size_t) (2 * k)] *= gain;
            carrierSpectrum[c][(size_t) (2 * k + 1)] *= gain;
        }
    }

    for (size_t c = 0; c < 2; ++c)
    {
        fft->performRealOnlyInverseTransform (carrierSpectrum[c].data());

        for (int n = 0; n < spectralSize; ++n)
            accumulator[c][(size_t) n] += carrierSpectrum[c][(size_t) n] * window[(size_t) n] * scale;

        std::copy (accumulator[c].begin(), accumulator[c].begin() + hop, outFifo[c].begin());
        std::copy (accumulator[c].begin() + hop, accumulator[c].begin() + spectralSize, accumulator[c].begin());
        std::fill (accumulator[c].begin() + (spectralSize - hop), accumulator[c].begin() + spectralSize, 0.0f);
    }

    // Per il pannello: l'inviluppo della voce in tante bande quante ne sono scelte
    const auto count = juce::jlimit (8, maxBands, juce::roundToInt (bands->load()));

    for (int b = 0; b < maxBands; ++b)
    {
        if (b >= count)
        {
            bandLevels[(size_t) b].store (0.0f);
            continue;
        }

        const auto hz = lowestHz() * std::pow (highestHz() / lowestHz(), ((float) b + 0.5f) / (float) count);
        const auto k = juce::jlimit (0, bins - 1, juce::roundToInt (hz / binHz));
        const auto level = shape[(size_t) k] / ((float) spectralSize * 0.25f);
        bandLevels[(size_t) b].store (juce::jlimit (0.0f, 1.0f, (toDb (level) + 60.0f) / 60.0f));
    }

    shownBands.store (count);
}

//==============================================================================

void VocoderProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    const auto which = (Algorithm) juce::jlimit (0, numAlgorithms - 1, (int) algorithm->load());
    const auto spectral = which == Algorithm::spectral;
    const auto latency = spectral ? spectralSize : 0;

    if (latency != getLatencySamples())
        setLatencySamples (latency);

    const auto voiceFrom = modulatorSource();
    const auto soundFrom = carrierSource();
    const auto keyHere = sourceKind.load() != (int) Sidechain::Kind::none && buffer.getNumChannels() >= 4;
    receivingKey.store (keyHere && (voiceFrom == Source::key || soundFrom == Source::key));

    if (! spectral)
        designBands (juce::jlimit (8, maxBands, juce::roundToInt (bands->load())), which);

    // I filtri della voce e del colore
    const auto sr = currentSampleRate;
    lowCutFilter = EqFilters::highPass (sr, modLowCut->load(), 0.71);
    hissFilter = EqFilters::highPass (sr, 4500.0, 0.71);
    bodyFilter = EqFilters::bandPass (sr, 700.0, 0.6);
    thruFilter = EqFilters::highPass (sr, std::min (6000.0, sr * 0.4), 0.71);
    breathFilter = EqFilters::bandPass (sr, std::min (5000.0, sr * 0.4), 0.5);
    const auto character = characterOn->load() > 0.5f;
    colours[brightFilter] = character ? EqFilters::highShelf (sr, 3000.0, 9.0 * bright->load(), 0.7) : EqFilters::Coefficients {};
    colours[nasalFilter] = character ? EqFilters::peak (sr, 1100.0, 9.0 * nasal->load(), 2.0) : EqFilters::Coefficients {};
    colours[nasalDip] = character ? EqFilters::peak (sr, 300.0, -6.0 * nasal->load(), 1.0) : EqFilters::Coefficients {};
    colours[vintageFilter] = which == Algorithm::vintage ? EqFilters::lowPass (sr, std::min (9000.0, sr * 0.45), 0.6) : EqFilters::Coefficients {};

    // Il synth
    VocoderSynth::Settings settings;
    settings.wave1 = (VocoderSynth::Wave) (int) wave1->load();
    settings.wave2 = (VocoderSynth::Wave) (int) wave2->load();
    settings.tune2 = tune2->load();
    settings.oscMix = oscMix->load();
    settings.unison = juce::roundToInt (unison->load());
    settings.detune = detune->load();
    settings.cutoff = cutoff->load();
    settings.resonance = resonance->load();
    settings.attack = synthAttack->load();
    settings.decay = synthDecay->load();
    settings.sustain = synthSustain->load();
    settings.release = synthRelease->load();
    settings.mono = voiceMode->load() > 0.5f;
    settings.glide = glide->load() < 0.0015f ? 0.0f : glide->load();
    settings.transpose = pitch->load();
    settings.drone = drone->load() > 0.5f;
    settings.droneNote = juce::roundToInt (droneNote->load());

    // Choir: il synth si moltiplica
    const auto choirAmount = std::max (character ? choir->load() : 0.0f, which == Algorithm::choir ? 0.8f : 0.0f);

    if (choirAmount > 0.3f)
    {
        settings.unison = VocoderSynth::maxUnison;
        settings.detune = std::max (settings.detune, 25.0f * choirAmount);
    }

    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setTargetValue (width->load());
    smoothGain.setTargetValue (juce::Decibels::decibelsToGain (modGain->load()));

    const auto sf = (float) sr;
    const auto hissFollow = 1.0f - std::exp (-1.0f / (0.01f * sf)), voiceFollow = 1.0f - std::exp (-1.0f / (0.02f * sf));
    const auto unvoicedNow = unvoiced->load();
    const auto thruAmount = hfThru->load();
    const auto breathAmount = character ? breath->load() : 0.0f;
    const auto threshold = juce::Decibels::decibelsToGain (sens->load());
    const auto mask = (int) modulatorRing.size() - 1;
    std::array<float, 3> peaks {};

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const auto count = std::min (maxBlock, numSamples - start);
        auto* left = buffer.getWritePointer (0, start);
        auto* right = buffer.getWritePointer (1, start);
        const auto* keyLeft = keyHere ? buffer.getReadPointer (2, start) : nullptr;
        const auto* keyRight = keyHere ? buffer.getReadPointer (3, start) : nullptr;
        auto* carrierLeft = carrierBuffer.getWritePointer (0);
        auto* carrierRight = carrierBuffer.getWritePointer (1);

        dryBuffer.copyFrom (0, 0, left, count);
        dryBuffer.copyFrom (1, 0, right, count);

        // La voce (mono) e il carrier (stereo)
        for (int i = 0; i < count; ++i)
        {
            const auto fromKey = voiceFrom == Source::key;
            const auto raw = fromKey ? (keyLeft != nullptr ? 0.5f * (keyLeft[i] + keyRight[i]) : 0.0f) : 0.5f * (left[i] + right[i]);
            const auto filtered = lowCutStates[1].process (lowCutFilter, lowCutStates[0].process (lowCutFilter, raw * smoothGain.getNextValue()));
            modulatorBuffer[(size_t) i] = filtered;
            peaks[0] = std::max (peaks[0], std::abs (filtered));

            carrierLeft[i] = soundFrom == Source::thisTrack ? left[i] : soundFrom == Source::key && keyLeft != nullptr ? keyLeft[i] : 0.0f;
            carrierRight[i] = soundFrom == Source::thisTrack ? right[i] : soundFrom == Source::key && keyRight != nullptr ? keyRight[i] : 0.0f;
        }

        if (soundFrom == Source::synth)
            synth.render (carrierLeft, carrierRight, count, midiMessages, settings, start);

        // Unvoiced: le S, F, T hanno tanto sopra 4.5 kHz e poco intorno a 700 Hz; lì il carrier diventa rumore
        for (int i = 0; i < count; ++i)
        {
            const auto x = modulatorBuffer[(size_t) i];
            const auto hiss = std::abs (hissStates[0].process (hissFilter, x));
            const auto body = std::abs (bodyStates[0].process (bodyFilter, x));
            hissEnvelope += hissFollow * (hiss - hissEnvelope);
            bodyEnvelope += hissFollow * (body - bodyEnvelope);
            voiceEnvelope += voiceFollow * (std::abs (x) - voiceEnvelope);
            const auto target = voiceEnvelope > threshold ? juce::jlimit (0.0f, 1.0f, (hissEnvelope / (bodyEnvelope + 1.0e-6f) - 0.5f) * 0.8f) : 0.0f;
            unvoicedAmount += hissFollow * (target - unvoicedAmount);

            const auto amount = unvoicedNow * unvoicedAmount;
            peaks[1] = std::max (peaks[1], std::max (std::abs (carrierLeft[i]), std::abs (carrierRight[i])));

            if (amount > 0.001f)
            {
                carrierLeft[i] += (noise() * 0.3f - carrierLeft[i]) * amount;
                carrierRight[i] += (noise() * 0.3f - carrierRight[i]) * amount;
            }
        }

        if (spectral)
            processSpectral (modulatorBuffer.data(), carrierLeft, carrierRight, count);
        else
            processBands (modulatorBuffer.data(), carrierLeft, carrierRight, count, which);

        // Dopo: HF Thru, Character, Vintage; la voce (e il suono pulito) aspettano lo spettro
        for (int i = 0; i < count; ++i)
        {
            modulatorRing[(size_t) ringWrite] = modulatorBuffer[(size_t) i];
            dryRing[0][(size_t) ringWrite] = dryBuffer.getSample (0, i);
            dryRing[1][(size_t) ringWrite] = dryBuffer.getSample (1, i);
            const auto at = (size_t) ((ringWrite - latency) & mask);
            ringWrite = (ringWrite + 1) & mask;
            const auto x = modulatorRing[at];
            const auto thru = thruStates[1].process (thruFilter, thruStates[0].process (thruFilter, x)) * thruAmount;
            const auto air = breathAmount > 0.0f ? breathStates[0].process (breathFilter, noise()) * voiceEnvelope * breathAmount * 2.0f : 0.0f;

            std::array<float, 2> value { carrierLeft[i] + thru + air, carrierRight[i] + thru + air };

            for (size_t c = 0; c < 2; ++c)
            {
                for (auto filter : { brightFilter, nasalFilter, nasalDip, vintageFilter })
                    value[c] = colourStates[c][(size_t) filter].process (colours[(size_t) filter], value[c]);

                if (which == Algorithm::vintage)
                    value[c] = std::tanh (value[c] * 1.5f) / 1.5f;
            }

            carrierLeft[i] = value[0];
            carrierRight[i] = value[1];
            dryBuffer.setSample (0, i, dryRing[0][at]);
            dryBuffer.setSample (1, i, dryRing[1][at]);
        }

        // FX leggeri: Chorus e Reverb
        if (fxOn->load() > 0.5f)
        {
            juce::dsp::AudioBlock<float> block (carrierBuffer.getArrayOfWritePointers(), 2, 0, (size_t) count);

            if (chorus->load() > 0.001f)
            {
                chorusEffect.setMix (0.5f * chorus->load());
                chorusEffect.process (juce::dsp::ProcessContextReplacing<float> (block));
            }

            if (reverb->load() > 0.001f)
            {
                juce::Reverb::Parameters settingsReverb;
                settingsReverb.roomSize = 0.3f + 0.65f * roomSize->load();
                settingsReverb.damping = 0.5f;
                settingsReverb.wetLevel = 0.45f * reverb->load();
                settingsReverb.dryLevel = 1.0f;
                settingsReverb.width = 1.0f;
                reverbEffect.setParameters (settingsReverb);
                reverbEffect.processStereo (carrierLeft, carrierRight, count);
            }
        }

        // Width, Mix (con il suono di prima, allineato), Output
        for (int i = 0; i < count; ++i)
        {
            const auto amount = smoothWidth.getNextValue();
            const auto middle = 0.5f * (carrierLeft[i] + carrierRight[i]);
            const auto side = 0.5f * (carrierLeft[i] - carrierRight[i]) * amount;
            const auto wet = smoothMix.getNextValue();
            const auto gain = smoothOutput.getNextValue();
            left[i] = ((middle + side) * wet + dryBuffer.getSample (0, i) * (1.0f - wet)) * gain;
            right[i] = ((middle - side) * wet + dryBuffer.getSample (1, i) * (1.0f - wet)) * gain;
            peaks[2] = std::max (peaks[2], std::max (std::abs (left[i]), std::abs (right[i])));
        }
    }

    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate));
    modulatorLevel.store (std::max (peaks[0], modulatorLevel.load() * fall));
    carrierLevel.store (std::max (peaks[1], carrierLevel.load() * fall));
    outputLevel.store (std::max (peaks[2], outputLevel.load() * fall));
    unvoicedShown.store (unvoicedAmount);
}

//==============================================================================

Sidechain::Request VocoderProcessor::request() const
{
    if (modulatorSource() != Source::key && carrierSource() != Source::key)
        return {};

    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load(), Sidechain::Tap::postEffects };
}

void VocoderProcessor::setKeySource (Sidechain::Kind kind, int index)
{
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    parameters.state.setProperty (sourceProperty, Sidechain::toText (kind, index), nullptr);
}

std::pair<Sidechain::Kind, int> VocoderProcessor::getKeySource() const
{
    return { (Sidechain::Kind) sourceKind.load(), sourceIndex.load() };
}

void VocoderProcessor::setNotesTrack (int trackId)
{
    notesFrom.store (trackId);
    parameters.state.setProperty (notesProperty, trackId, nullptr);
}

void VocoderProcessor::readState()
{
    const auto [kind, index] = Sidechain::fromText (parameters.state.getProperty (sourceProperty).toString());
    sourceKind.store ((int) kind);
    sourceIndex.store (index);
    notesFrom.store ((int) parameters.state.getProperty (notesProperty, Sidechain::noNotes));
}

void VocoderProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    readState();
}

juce::AudioProcessorEditor* VocoderProcessor::createEditor()
{
    return new VocoderEditor (*this);
}
