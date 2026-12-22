#include "SolSamplerProcessor.h"
#include "../InstalledLibrary.h"
#include "SolSamplerEditor.h"
#include "../TrackerGrid.h"

namespace
{
    constexpr auto sampleProperty = "sample"; // il percorso del campione, nello stato
    constexpr auto slicesProperty = "slices"; // le fette, nello stato: "0 0.25 0.5"
    constexpr int slicesMode = 2;              // il terzo modo, Fette

    juce::NormalisableRange<float> skewedRange (float minimum, float maximum, float centre)
    {
        juce::NormalisableRange<float> range (minimum, maximum);
        range.setSkewForCentre (centre); // più precisione sui valori piccoli
        return range;
    }

    juce::String withSign (int value)
    {
        return (value > 0 ? "+" : "") + juce::String (value);
    }
}

SolSamplerProcessor::SolSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, stateType, createParameterLayout())
{
    AudioSample::registerFormats (formats);

    modeParameter      = parameters.getRawParameterValue ("mode");
    loopParameter      = parameters.getRawParameterValue ("loop");
    reverseParameter   = parameters.getRawParameterValue ("reverse");
    rootParameter      = parameters.getRawParameterValue ("root");
    startParameter     = parameters.getRawParameterValue ("start");
    endParameter       = parameters.getRawParameterValue ("end");
    loopStartParameter = parameters.getRawParameterValue ("loopStart");
    loopEndParameter   = parameters.getRawParameterValue ("loopEnd");
    volumeParameter    = parameters.getRawParameterValue ("volume");
    semitonesParameter = parameters.getRawParameterValue ("semitones");
    centsParameter     = parameters.getRawParameterValue ("cents");
    attackParameter    = parameters.getRawParameterValue ("attack");
    decayParameter     = parameters.getRawParameterValue ("decay");
    sustainParameter   = parameters.getRawParameterValue ("sustain");
    releaseParameter   = parameters.getRawParameterValue ("release");
    cutoffParameter    = parameters.getRawParameterValue ("cutoff");
    resonanceParameter = parameters.getRawParameterValue ("resonance");
    velocityParameter  = parameters.getRawParameterValue ("velocity");
    sliceByParameter   = parameters.getRawParameterValue ("sliceBy");
    sensitivityParameter = parameters.getRawParameterValue ("sensitivity");
    sliceToEndParameter = parameters.getRawParameterValue ("sliceToEnd");

    publishedSlices = std::make_shared<const Slices::List> (Slices::List { 0.0f });
    keptSlices.push_back (publishedSlices);

    for (auto& voicePosition : voicePositions)
        voicePosition.store (-1.0f);

    for (int i = 0; i < numVoices; ++i)
    {
        auto* voice = new SolSamplerVoice();
        voice->setChannelStates (&synth.channelStates);
        synth.addVoice (voice);
    }

    synth.addSound (new SolSamplerSound());
}

juce::AudioProcessorValueTreeState::ParameterLayout SolSamplerProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Int = juce::AudioParameterInt;
    using Attributes = juce::AudioParameterFloatAttributes;

    // Valori leggibili sotto le manopole: "0,30 s", "70 %", "-3,0 dB", "18 kHz"
    auto decimal = [] (float value, int decimals) { return juce::String (value, decimals); };
    auto fromText = [] (const juce::String& text) { return text.replaceCharacter (',', '.').getFloatValue(); };

    const auto seconds = Attributes().withStringFromValueFunction ([decimal] (float value, int)
                                     {
                                         return value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms"
                                                             : decimal (value, 2) + " s";
                                     })
                                     .withValueFromStringFunction ([fromText] (const juce::String& text)
                                     {
                                         return text.containsIgnoreCase ("ms") ? fromText (text) / 1000.0f : fromText (text);
                                     });
    const auto percent = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; })
                                     .withValueFromStringFunction ([fromText] (const juce::String& text) { return fromText (text) / 100.0f; });
    const auto decibels = Attributes().withStringFromValueFunction ([decimal] (float value, int)
                                      {
                                          return value <= -59.9f ? juce::String ("-inf dB") : decimal (value, 1) + " dB";
                                      })
                                      .withValueFromStringFunction ([fromText] (const juce::String& text) { return fromText (text); });
    const auto hertz = Attributes().withStringFromValueFunction ([decimal] (float value, int)
                                   {
                                       return value >= 1000.0f ? decimal (value / 1000.0f, value >= 10000.0f ? 0 : 1) + " kHz"
                                                               : juce::String (juce::roundToInt (value)) + " Hz";
                                   })
                                   .withValueFromStringFunction ([fromText] (const juce::String& text)
                                   {
                                       return text.containsIgnoreCase ("k") ? fromText (text) * 1000.0f : fromText (text);
                                   });
    const auto position = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; });

    auto signedInt = juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int value, int) { return withSign (value); });

    return {
        std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "mode", 1 }, "Mode", juce::StringArray { "Classic", "One shot", "Slices" }, 0),
        std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "loop", 1 }, "Loop", false),
        std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "reverse", 1 }, "Reverse", false),
        std::make_unique<Int> (juce::ParameterID { "root", 1 }, "Root note", 0, 127, 60,
                               juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int value, int) { return TrackerGrid::noteName (value); })),
        std::make_unique<Float> (juce::ParameterID { "start", 1 }, "Start", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, position),
        std::make_unique<Float> (juce::ParameterID { "end", 1 }, "End", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, position),
        std::make_unique<Float> (juce::ParameterID { "loopStart", 1 }, "Loop start", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, position),
        std::make_unique<Float> (juce::ParameterID { "loopEnd", 1 }, "Loop end", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, position),
        std::make_unique<Float> (juce::ParameterID { "volume", 1 }, "Volume", skewedRange (-60.0f, 6.0f, -12.0f), 0.0f, decibels),
        std::make_unique<Int> (juce::ParameterID { "semitones", 1 }, "Semitones", -24, 24, 0, signedInt),
        std::make_unique<Int> (juce::ParameterID { "cents", 1 }, "Cents", -100, 100, 0, signedInt),
        std::make_unique<Float> (juce::ParameterID { "attack", 1 }, "Attack", skewedRange (0.001f, 5.0f, 0.3f), 0.001f, seconds),
        std::make_unique<Float> (juce::ParameterID { "decay", 1 }, "Decay", skewedRange (0.001f, 5.0f, 0.5f), 0.3f, seconds),
        std::make_unique<Float> (juce::ParameterID { "sustain", 1 }, "Sustain", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Float> (juce::ParameterID { "release", 1 }, "Release", skewedRange (0.001f, 10.0f, 0.5f), 0.05f, seconds),
        std::make_unique<Float> (juce::ParameterID { "cutoff", 1 }, "Cutoff", skewedRange (20.0f, 20000.0f, 1000.0f), 20000.0f, hertz),
        std::make_unique<Float> (juce::ParameterID { "resonance", 1 }, "Resonance", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Float> (juce::ParameterID { "velocity", 1 }, juce::String::fromUTF8 ("Vel \xe2\x86\x92 vol"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.6f, percent),
        std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "sliceBy", 1 }, "Split", juce::StringArray { "By hits", "4", "8", "16", "32" }, 0),
        std::make_unique<Float> (juce::ParameterID { "sensitivity", 1 }, "Sensitivity", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "sliceToEnd", 1 }, "To the end", false)
    };
}

void SolSamplerProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    outputGain.reset (sampleRate, 0.02); // 20 ms per evitare scatti quando giri il volume
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volumeParameter->load(), -59.9f));
}

void SolSamplerProcessor::reset()
{
    synth.allNotesOff (0, false);
}

void SolSamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    // Un campione nuovo: le note del campione di prima si fermano
    if (auto latest = std::atomic_load (&published); latest != current)
    {
        synth.allNotesOff (0, false);
        current = std::move (latest);
    }

    if (auto latestSlices = std::atomic_load (&publishedSlices); latestSlices != currentSlices)
        currentSlices = std::move (latestSlices);

    SamplerSettings settings;
    settings.sample = current.get();
    const auto mode = juce::roundToInt (modeParameter->load());
    settings.oneShot = mode == 1;
    settings.slices = mode == slicesMode ? currentSlices.get() : nullptr;
    settings.sliceToEnd = sliceToEndParameter->load() >= 0.5f;
    settings.loop = loopParameter->load() >= 0.5f;
    settings.reverse = reverseParameter->load() >= 0.5f;
    settings.rootNote = (int) rootParameter->load();
    settings.tuneSemitones = semitonesParameter->load() + centsParameter->load() / 100.0;
    settings.start = startParameter->load();
    settings.end = endParameter->load();
    settings.loopStart = loopStartParameter->load();
    settings.loopEnd = loopEndParameter->load();
    settings.envelope = { attackParameter->load(), decayParameter->load(), sustainParameter->load(), releaseParameter->load() };
    settings.cutoff = cutoffParameter->load();
    settings.resonance = resonanceParameter->load();
    settings.velocityAmount = velocityParameter->load();

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SolSamplerVoice*> (synth.getVoice (i)))
            voice->setSettings (settings);

    buffer.clear();
    synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (volumeParameter->load(), -59.9f));
    outputGain.applyGain (buffer, buffer.getNumSamples());

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SolSamplerVoice*> (synth.getVoice (i)))
            voicePositions[(size_t) i].store (voice->getPosition());
}

std::array<float, SolSamplerProcessor::numVoices> SolSamplerProcessor::getVoicePositions() const
{
    std::array<float, numVoices> positions {};

    for (size_t i = 0; i < positions.size(); ++i)
        positions[i] = voicePositions[i].load();

    return positions;
}

juce::AudioProcessorEditor* SolSamplerProcessor::createEditor()
{
    return new SolSamplerEditor (*this);
}

//==============================================================================
// Campione e stato

void SolSamplerProcessor::setSample (std::shared_ptr<const AudioSample> sample, const juce::File& file)
{
    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (const auto& s) { return s.use_count() == 1; }), kept.end());

    if (sample != nullptr)
        kept.push_back (sample);

    std::atomic_store (&published, std::move (sample));
    sampleFile = file;
}

void SolSamplerProcessor::resetRegion()
{
    for (const auto* id : { "start", "end", "loopStart", "loopEnd" })
    {
        auto* parameter = parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->getDefaultValue());
    }
}

bool SolSamplerProcessor::loadSample (const juce::File& file, juce::String* error)
{
    auto sample = AudioSample::load (file, formats, error);

    if (sample == nullptr)
        return false;

    setSample (std::move (sample), file);
    resetRegion();
    divideSlices();
    return true;
}

void SolSamplerProcessor::setSlices (Slices::List slices)
{
    keptSlices.erase (std::remove_if (keptSlices.begin(), keptSlices.end(), [] (const auto& s) { return s.use_count() == 1; }),
                      keptSlices.end());

    auto tidied = std::make_shared<const Slices::List> (Slices::tidy (std::move (slices)));
    keptSlices.push_back (tidied);
    std::atomic_store (&publishedSlices, std::move (tidied));
}

void SolSamplerProcessor::divideSlices()
{
    const auto sample = getSample();
    const auto by = juce::roundToInt (sliceByParameter->load());

    if (by > 0)
        setSlices (Slices::equal (2 << by)); // 4, 8, 16, 32
    else if (sample != nullptr)
        setSlices (Slices::fromOnsets (*sample, sensitivityParameter->load()));
    else
        setSlices ({ 0.0f });
}

std::unique_ptr<juce::XmlElement> SolSamplerProcessor::getStateXml()
{
    auto state = parameters.copyState();
    state.setProperty (sampleProperty, sampleFile.getFullPathName(), nullptr);
    state.setProperty (slicesProperty, Slices::toText (getSlices()), nullptr);
    return state.createXml();
}

bool SolSamplerProcessor::setStateXml (const juce::XmlElement& state)
{
    if (! state.hasTagName (stateType))
        return false;

    parameters.replaceState (juce::ValueTree::fromXml (state));

    // Su un altro computer il campione si cerca anche nella cartella Sol DAW di chi lo usa (InstalledLibrary)
    const auto file = InstalledLibrary::fileFor (state.getStringAttribute (sampleProperty));

    if (file == juce::File())
        setSample (nullptr, {});
    else // inizio, fine e giro restano quelli salvati; un file che manca resta segnato (isSampleMissing)
        setSample (AudioSample::load (file, formats), file);

    // Le fette salvate (anche quelle spostate a mano); uno stato di prima delle fette le rifà
    if (state.hasAttribute (slicesProperty))
        setSlices (Slices::fromText (state.getStringAttribute (slicesProperty)));
    else
        divideSlices();

    return true;
}

bool SolSamplerProcessor::isAtDefaults() const
{
    if (sampleFile != juce::File())
        return false;

    for (auto* parameter : getParameters())
        if (std::abs (parameter->getValue() - parameter->getDefaultValue()) > 1.0e-4f)
            return false;

    return true;
}

void SolSamplerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = getStateXml())
        copyXmlToBinary (*xml, destData);
}

void SolSamplerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        setStateXml (*xml);
}
