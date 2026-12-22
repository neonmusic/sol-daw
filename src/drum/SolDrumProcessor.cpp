#include "SolDrumProcessor.h"
#include "../InstalledLibrary.h"
#include "SolDrumEditor.h"
#include "DrumWavetables.h"

namespace
{
    constexpr auto kitProperty = "kit"; // il nome del kit, nello stato

    // Per ogni pad, nello stato: il percorso del campione ("pad3_sample"), se è stato svuotato ("pad3_empty") e il suono
    // fatto da Sol Drum quando non è quello della 808 ("pad3_sound": "909 Kick")
    juce::Identifier sampleProperty (int pad) { return DrumKit::parameterId (pad, "sample"); }
    juce::Identifier emptyProperty (int pad)  { return DrumKit::parameterId (pad, "empty"); }
    juce::Identifier soundProperty (int pad)  { return DrumKit::parameterId (pad, "sound"); }

    juce::NormalisableRange<float> skewedRange (float minimum, float maximum, float centre)
    {
        juce::NormalisableRange<float> range (minimum, maximum);
        range.setSkewForCentre (centre); // più precisione sui valori piccoli
        return range;
    }

    juce::String decimal (float value, int decimals) { return juce::String (value, decimals); }
    float fromText (const juce::String& text)         { return text.replaceCharacter (',', '.').getFloatValue(); }
}

SolDrumProcessor::SolDrumProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, stateType, createParameterLayout())
{
    for (int i = 0; i < DrumKit::numPads; ++i)
    {
        auto get = [this, i] (const char* name) { return parameters.getRawParameterValue (DrumKit::parameterId (i, name)); };
        pads[(size_t) i] = { get ("level"), get ("pan"), get ("tune"), get ("decay"), get ("character"),
                             get ("cutoff"), get ("mute"), get ("solo"), get ("choke"),
                             get ("cents"), get ("attack"), get ("reverse"), get ("start"), get ("end"), get ("fadeOut"), get ("release") };
    }

    AudioSample::registerFormats (formats);
    DrumWavetables::prepare(); // le tabelle d'onda di ENGINE, una volta sola (il thread audio le legge soltanto)
    publish ({});
    currentSources = publishedSources;

    volumeParameter = parameters.getRawParameterValue ("volume");
    driveParameter = parameters.getRawParameterValue ("drive");
    velocityParameter = parameters.getRawParameterValue ("velocity");

    parameters.state.setProperty (kitProperty, defaultKitName, nullptr);
}

juce::AudioProcessorValueTreeState::ParameterLayout SolDrumProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;

    // Valori leggibili sotto le manopole: "-3,0 dB", "20L", "+2,0", "300 ms", "70 %", "18 kHz"
    const auto decibels = Attributes().withStringFromValueFunction ([] (float value, int)
                                      { return value <= -59.9f ? juce::String ("-inf dB") : decimal (value, 1) + " dB"; })
                                      .withValueFromStringFunction ([] (const juce::String& text) { return fromText (text); });
    const auto panText = Attributes().withStringFromValueFunction ([] (float value, int)
                                     {
                                         const auto amount = juce::roundToInt (std::abs (value) * 50.0f);
                                         return amount == 0 ? juce::String ("C") : juce::String (amount) + (value < 0.0f ? "L" : "R");
                                     });
    const auto semitones = Attributes().withStringFromValueFunction ([] (float value, int)
                                       { return (value > 0.05f ? "+" : "") + decimal (value, 1); })
                                       .withValueFromStringFunction ([] (const juce::String& text) { return fromText (text); });
    const auto seconds = Attributes().withStringFromValueFunction ([] (float value, int)
                                     {
                                         return value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms" : decimal (value, 2) + " s";
                                     })
                                     .withValueFromStringFunction ([] (const juce::String& text)
                                     {
                                         return text.containsIgnoreCase ("ms") ? fromText (text) / 1000.0f : fromText (text);
                                     });
    const auto percent = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; })
                                     .withValueFromStringFunction ([] (const juce::String& text) { return fromText (text) / 100.0f; });
    const auto cents = Attributes().withStringFromValueFunction ([] (float value, int)
                                   {
                                       const auto rounded = juce::roundToInt (value);
                                       return (rounded > 0 ? "+" : "") + juce::String (rounded);
                                   });
    const auto hertz = Attributes().withStringFromValueFunction ([] (float value, int)
                                   {
                                       return value >= 1000.0f ? decimal (value / 1000.0f, value >= 10000.0f ? 0 : 1) + " kHz"
                                                               : juce::String (juce::roundToInt (value)) + " Hz";
                                   })
                                   .withValueFromStringFunction ([] (const juce::String& text)
                                   {
                                       return text.containsIgnoreCase ("k") ? fromText (text) * 1000.0f : fromText (text);
                                   });

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (int i = 0; i < DrumKit::numPads; ++i)
    {
        const auto& pad = DrumKit::pad (i);
        const auto prefix = juce::String (i + 1) + " " + pad.name + ": ";
        auto id = [i] (const char* name) { return juce::ParameterID { DrumKit::parameterId (i, name), 1 }; };

        layout.add (std::make_unique<Float> (id ("level"), prefix + "Level", skewedRange (-60.0f, 6.0f, -12.0f), 0.0f, decibels),
                    std::make_unique<Float> (id ("pan"), prefix + "Pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, panText),
                    std::make_unique<Float> (id ("tune"), prefix + "Tune", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, semitones),
                    std::make_unique<Float> (id ("decay"), prefix + "Decay", skewedRange (0.01f, DrumKit::maxDecaySeconds, 0.4f), pad.decaySeconds, seconds),
                    std::make_unique<Float> (id ("character"), prefix + (*pad.character != 0 ? pad.character : "Character"),
                                             juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                    std::make_unique<Float> (id ("cutoff"), prefix + "Cutoff", skewedRange (20.0f, 20000.0f, 1000.0f), 20000.0f, hertz),
                    std::make_unique<juce::AudioParameterBool> (id ("mute"), prefix + "Mute", false),
                    std::make_unique<juce::AudioParameterBool> (id ("solo"), prefix + "Solo", false),
                    std::make_unique<juce::AudioParameterChoice> (id ("choke"), prefix + "Choke group",
                                                                  juce::StringArray { "None", "1", "2", "3", "4" }, pad.chokeGroup),
                    std::make_unique<Float> (id ("cents"), prefix + "Cent", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, cents),
                    std::make_unique<Float> (id ("attack"), prefix + "Fade in", skewedRange (0.0f, 1.0f, 0.05f), 0.0f, seconds),
                    std::make_unique<juce::AudioParameterBool> (id ("reverse"), prefix + "Reverse", false),
                    std::make_unique<Float> (id ("start"), prefix + "Start", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                    std::make_unique<Float> (id ("end"), prefix + "End", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                    std::make_unique<Float> (id ("fadeOut"), prefix + "Fade out", skewedRange (0.0f, DrumKit::maxFadeOutSeconds, 0.1f), 0.0f, seconds),
                    std::make_unique<Float> (id ("release"), prefix + "Release", skewedRange (0.005f, DrumKit::maxReleaseSeconds, 0.3f),
                                             DrumKit::maxReleaseSeconds, juce::AudioParameterFloatAttributes()
                                                 .withStringFromValueFunction ([] (float value, int)
                                                 {
                                                     return value >= DrumKit::maxReleaseSeconds - 0.01f ? juce::String ("One shot")
                                                          : value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms"
                                                                         : juce::String (value, 2) + " s";
                                                 })));
    }

    layout.add (std::make_unique<Float> (juce::ParameterID { "volume", 1 }, "Volume", skewedRange (-60.0f, 6.0f, -12.0f), 0.0f, decibels),
                std::make_unique<Float> (juce::ParameterID { "drive", 1 }, "Drive", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (juce::ParameterID { "velocity", 1 }, juce::String::fromUTF8 ("Vel \xe2\x86\x92 livello"),
                                         juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent));
    return layout;
}

void SolDrumProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    preparedRate = sampleRate;
    spaceSends.setSize (2 * DrumKit::numPads, std::max (512, maximumExpectedSamplesPerBlock));

    // I buffer del reverse (B nel Tracker) si preparano qui, mai sul thread audio
    for (auto& buffer : reverseBuffers)
        buffer.assign ((size_t) (reverseSeconds * sampleRate), 0.0f);

    reverseScratch.assign ((size_t) (reverseSeconds * sampleRate), 0.0f);
    reverseSlotVoice.fill (-1);

    // Gli Space dei pad alla nuova frequenza (l'audio qui è fermo)
    for (const auto& space : getSources()->spaces)
        if (space != nullptr)
            space->prepare (sampleRate);

    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volumeParameter->load(), -59.9f));
}

void SolDrumProcessor::reset()
{
    for (auto& voice : voices)
        voice.stop();
}

std::array<const DrumSounds::Sound*, DrumKit::numPads> SolDrumProcessor::PadSources::defaultSounds()
{
    std::array<const DrumSounds::Sound*, DrumKit::numPads> sounds {};

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
        sounds[(size_t) pad] = &DrumSounds::defaultFor (pad);

    return sounds;
}

DrumKit::Sound SolDrumProcessor::soundOf (int pad, const PadSources& sources)
{
    const auto index = (size_t) pad;

    if (sources.files[index] != juce::File())
        return sources.samples[index] != nullptr ? DrumKit::Sound::sample : DrumKit::Sound::none;

    if (sources.emptied[index])
        return DrumKit::Sound::none;

    return sources.custom[index] != nullptr ? DrumKit::Sound::synth : sources.builtIn[index]->classic;
}

DrumSettings SolDrumProcessor::settingsFor (int pad, float velocity) const
{
    return settingsFor (pad, velocity, *getSources());
}

DrumSettings SolDrumProcessor::settingsFor (int pad, float velocity, const PadSources& sources) const
{
    pad = juce::jlimit (0, DrumKit::numPads - 1, pad);
    const auto& p = pads[(size_t) pad];
    const auto velocityAmount = velocityParameter->load();

    DrumSettings settings;
    settings.sound = soundOf (pad, sources);
    settings.tuneSemitones = p.tune->load();
    settings.attackSeconds = p.attack->load();
    settings.decaySeconds = p.decay->load();
    settings.releaseSeconds = p.release->load() >= DrumKit::maxReleaseSeconds - 0.01f ? -1.0f : p.release->load();
    settings.character = p.character->load();
    settings.cutoff = p.cutoff->load();
    settings.pan = p.pan->load();
    settings.bpm = currentBpm;
    settings.gain = juce::Decibels::decibelsToGain (p.level->load(), -59.9f) * (1.0f - velocityAmount * (1.0f - velocity));

    // La voce copia la ricetta quando parte: dopo, il suono di ENGINE può cambiare (o sparire) senza problemi
    if (settings.sound == DrumKit::Sound::synth)
        settings.recipe = sources.custom[(size_t) pad] != nullptr ? &sources.custom[(size_t) pad]->recipe : &sources.builtIn[(size_t) pad]->recipe;

    // Inizio, Fine e Fade out: per i campioni e anche per i suoni fatti dal codice
    settings.start = p.start->load();
    settings.end = p.end->load();
    settings.fadeOutSeconds = p.fadeOut->load();

    if (settings.sound == DrumKit::Sound::sample)
    {
        settings.sample = sources.samples[(size_t) pad];
        settings.tuneSemitones += p.cents->load() / 100.0f;
        settings.reverse = p.reverse->load() >= 0.5f;
    }

    return settings;
}

bool SolDrumProcessor::isPadSilent (int pad) const
{
    if (pads[(size_t) pad].mute->load() >= 0.5f)
        return true;

    const auto anySolo = std::any_of (pads.begin(), pads.end(), [] (const PadParameters& p) { return p.solo->load() >= 0.5f; });
    return anySolo && pads[(size_t) pad].solo->load() < 0.5f;
}

void SolDrumProcessor::audition (int pad)
{
    if (juce::isPositiveAndBelow (pad, DrumKit::numPads))
        pendingAuditions[(size_t) pad].store (true);
}

// Un colpo: zittisce i pad dello stesso gruppo di chiusura, poi prende una voce libera (o la più vecchia)
void SolDrumProcessor::trigger (int pad, float velocity, int channel)
{
    if (soundOf (pad, *currentSources) == DrumKit::Sound::none || isPadSilent (pad))
        return;

    const auto group = juce::roundToInt (pads[(size_t) pad].choke->load());

    if (group > 0)
        for (auto& voice : voices)
            if (voice.isActive() && juce::roundToInt (pads[(size_t) voice.getPad()].choke->load()) == group)
                voice.choke();

    auto* chosen = &voices[nextVoice];

    for (auto& voice : voices)
    {
        if (! voice.isActive())
        {
            chosen = &voice;
            break;
        }
    }

    nextVoice = (nextVoice + 1) % voices.size();
    nextSeed = nextSeed * 1664525u + 1013904223u;

    const auto index = (size_t) (chosen - voices.data());
    auto settings = settingsFor (pad, velocity, *currentSources);
    const auto* fx = NoteChannel::isFxChannel (channel) ? &channelStates[(size_t) channel] : nullptr;

    // Gli effetti del colpo (Tracker): altezza di partenza, da dove parte, pan, filtro, al contrario
    if (fx != nullptr)
    {
        settings.tuneSemitones += (float) fx->bend;
        settings.start += (settings.end - settings.start) * fx->offset;

        if (fx->panned)
            settings.pan = fx->pan;

        if (fx->tone < 1.0f)
            settings.cutoff = std::min (settings.cutoff, NoteChannel::cutoffFor (fx->tone));

        if (fx->reverse && settings.sound == DrumKit::Sound::sample)
            settings.reverse = ! settings.reverse;
    }

    // Al contrario un suono fatto dal codice: prima si calcola tutto il colpo, poi si legge dalla fine
    if (fx != nullptr && fx->reverse && settings.sound != DrumKit::Sound::sample && ! reverseScratch.empty())
    {
        const auto slot = (size_t) nextReverseSlot;
        nextReverseSlot = (nextReverseSlot + 1) % reverseSlots;

        // Il buffer era di un colpo che suona ancora: quello si ferma (succede solo con tanti reverse insieme)
        if (const auto previous = reverseSlotVoice[slot]; previous >= 0 && (size_t) previous != index)
            voices[(size_t) previous].stop();

        auto mono = settings;
        mono.pan = 0.0f;
        mono.gain = 1.0f;
        reverseRenderer.start (mono, pad, currentSampleRate, nextSeed);

        auto& buffer = reverseBuffers[slot];
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        std::fill (reverseScratch.begin(), reverseScratch.end(), 0.0f);
        const auto maximum = (int) buffer.size();
        auto length = 0;

        for (; length < maximum && reverseRenderer.isActive(); length += 256)
            reverseRenderer.render (buffer.data() + length, reverseScratch.data() + length, std::min (256, maximum - length));

        chosen->startReversed (settings, pad, currentSampleRate, buffer.data(), std::min (length, maximum));
        reverseSlotVoice[slot] = (int) index;
    }
    else
    {
        chosen->start (settings, pad, currentSampleRate, nextSeed);
    }

    if (fx != nullptr)
        chosen->setCrush (fx->crush);

    voiceVelocity[index] = std::max (1.0f / 127.0f, velocity);
    voiceChannel[index] = channel;
    voiceBendStart[index] = fx != nullptr ? (float) fx->bend : 0.0f;
    ++hitCounts[(size_t) pad];

    // Lo Space del pad prende il tipo e la grandezza del colpo
    if (auto& space = currentSources->spaces[(size_t) pad]; space != nullptr && chosen->getSpace() != DrumSpace::Kind::off)
        space->configure (chosen->getSpace(), chosen->getSpaceSize());
}

void SolDrumProcessor::renderVoices (juce::AudioBuffer<float>& buffer, int start, int numSamples)
{
    if (numSamples <= 0)
        return;

    auto* left = buffer.getWritePointer (0, start);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, start) : left;

    const auto sends = spaceSends.getNumSamples() >= start + numSamples;

    for (auto& voice : voices)
    {
        if (! voice.isActive())
            continue;

        // Muto o fuori dal solo: si zittisce subito, anche a metà colpo
        if (isPadSilent (voice.getPad()))
        {
            voice.stop();
        }
        else if (const auto channel = 2 * voice.getPad(); sends && currentSources->spaces[(size_t) voice.getPad()] != nullptr)
        {
            voice.render (left, right, numSamples, spaceSends.getWritePointer (channel, start), spaceSends.getWritePointer (channel + 1, start));
        }
        else
        {
            voice.render (left, right, numSamples);
        }
    }
}

void SolDrumProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    // I campioni dei pad, se sono cambiati (i colpi già partiti finiscono con il campione di prima)
    if (auto latest = std::atomic_load (&publishedSources); latest != currentSources)
        currentSources = std::move (latest);

    // Il tempo del brano, per le modulazioni con SYNC
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto songBpm = position->getBpm())
                currentBpm = juce::jlimit (20.0, 999.0, *songBpm);

    // Quello che i colpi mandano agli Space, da zero (un blocco più lungo del previsto: niente Space, mai memoria nuova qui)
    const auto numSamples = buffer.getNumSamples();

    if (spaceSends.getNumSamples() >= numSamples)
        for (int pad = 0; pad < DrumKit::numPads; ++pad)
            if (currentSources->spaces[(size_t) pad] != nullptr)
                for (int channel = 2 * pad; channel < 2 * pad + 2; ++channel)
                    juce::FloatVectorOperations::clear (spaceSends.getWritePointer (channel), numSamples);

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
        if (pendingAuditions[(size_t) pad].exchange (false))
            trigger (pad, 1.0f);

    // Ogni colpo parte al campione giusto dentro il blocco
    auto rendered = 0;

    for (const auto metadata : midiMessages)
    {
        const auto message = metadata.getMessage();

        const auto isEffect = message.isAftertouch() || message.isPitchWheel() || message.isController();

        if (! message.isNoteOn() && ! message.isNoteOff() && ! isEffect)
            continue;

        // Tutto al campione giusto: prima si suona fin qui
        const auto position = juce::jlimit (0, buffer.getNumSamples(), metadata.samplePosition);
        renderVoices (buffer, rendered, position - rendered);
        rendered = position;
        const auto channel = message.getChannel();

        // Gli effetti dei colpi del Tracker (canali 2-16): i controlli si ricordano, la rotella sposta l'altezza
        if (NoteChannel::read (channelStates, message))
        {
            if (message.isPitchWheel())
                for (size_t v = 0; v < voices.size(); ++v)
                    if (voices[v].isActive() && voiceChannel[v] == channel)
                        voices[v].setBend ((float) channelStates[(size_t) channel].bend - voiceBendStart[v]);

            continue;
        }

        // V e Q nel Tracker: il volume dei colpi di quel pad (sul loro canale) scivola, o si accende e si spegne
        if (message.isAftertouch())
        {
            if (const auto pad = DrumKit::padForNote (message.getNoteNumber()); pad >= 0)
                for (size_t v = 0; v < voices.size(); ++v)
                    if (voices[v].isActive() && voices[v].getPad() == pad && voiceChannel[v] == channel)
                        voices[v].setPressure ((float) message.getAfterTouchValue() / 127.0f / voiceVelocity[v]);

            continue;
        }

        if (isEffect)
            continue;

        const auto pad = DrumKit::padForNote (message.getNoteNumber());

        if (pad < 0)
            continue;

        if (message.isNoteOn())
        {
            trigger (pad, message.getFloatVelocity(), channel);
            continue;
        }

        // Lasciato il tasto: i colpi di quel pad sfumano in Release (con "One shot" non succede niente)
        for (auto& voice : voices)
            if (voice.isActive() && voice.getPad() == pad)
                voice.release();
    }

    renderVoices (buffer, rendered, buffer.getNumSamples() - rendered);

    // Gli Space dei pad: quelli che hanno ricevuto qualcosa o hanno ancora la coda
    if (spaceSends.getNumSamples() >= numSamples && buffer.getNumChannels() > 1)
    {
        for (int pad = 0; pad < DrumKit::numPads; ++pad)
        {
            auto* space = currentSources->spaces[(size_t) pad].get();

            if (space == nullptr)
                continue;

            const auto* sendLeft = spaceSends.getReadPointer (2 * pad);
            const auto* sendRight = spaceSends.getReadPointer (2 * pad + 1);
            const auto hasInput = ! juce::FloatVectorOperations::findMinAndMax (sendLeft, numSamples).isEmpty()
                                  || ! juce::FloatVectorOperations::findMinAndMax (sendRight, numSamples).isEmpty();

            if (hasInput || space->isAwake())
                space->process (sendLeft, sendRight, buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples, hasInput);
        }
    }

    // Drive: saturazione morbida, che resta allo stesso volume massimo
    if (const auto drive = driveParameter->load(); drive > 0.001f)
    {
        const auto amount = 1.0f + drive * 9.0f;
        const auto normalise = 1.0f / std::tanh (amount);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            auto* samples = buffer.getWritePointer (channel);

            for (int i = 0; i < buffer.getNumSamples(); ++i)
                samples[i] = std::tanh (samples[i] * amount) * normalise;
        }
    }

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (volumeParameter->load(), -59.9f));
    outputGain.applyGain (buffer, buffer.getNumSamples());
}

juce::AudioProcessorEditor* SolDrumProcessor::createEditor()
{
    return new SolDrumEditor (*this);
}

//==============================================================================
// Il kit

juce::String SolDrumProcessor::getKitName() const
{
    const auto name = parameters.state.getProperty (kitProperty).toString();
    return name.isNotEmpty() && name != "808 Classica" ? name : juce::String (defaultKitName); // (il nome di prima dell'inglese)
}

void SolDrumProcessor::setKitName (const juce::String& name)
{
    parameters.state.setProperty (kitProperty, name, nullptr);
}

//==============================================================================
// I campioni sui pad (thread della finestra)

void SolDrumProcessor::publish (PadSources sources)
{
    // Gli Space: quelli che ci sono già restano (anche con la coda che suona); un pad che ne usa uno per la prima volta
    // ne ha uno nuovo, già pronto
    const auto previous = getSources();

    for (size_t pad = 0; pad < (size_t) DrumKit::numPads; ++pad)
    {
        if (sources.spaces[pad] == nullptr && previous != nullptr)
            sources.spaces[pad] = previous->spaces[pad];

        if (sources.spaces[pad] == nullptr && sources.custom[pad] != nullptr && sources.custom[pad]->recipe.space != DrumSpace::Kind::off)
        {
            auto space = std::make_shared<DrumSpace>();
            space->prepare (preparedRate.load());
            sources.spaces[pad] = std::move (space);
        }
    }

    keptSources.erase (std::remove_if (keptSources.begin(), keptSources.end(), [] (const auto& s) { return s.use_count() == 1; }),
                       keptSources.end());

    for (const auto& sample : sources.samples)
        if (sample != nullptr && std::find (keptSamples.begin(), keptSamples.end(), sample) == keptSamples.end())
            keptSamples.push_back (sample);

    auto shared = std::make_shared<const PadSources> (std::move (sources));
    keptSources.push_back (shared);
    std::atomic_store (&publishedSources, std::move (shared));

    // Un campione che nessuno tiene più (né i pad né una voce che suona) si libera qui
    keptSamples.erase (std::remove_if (keptSamples.begin(), keptSamples.end(), [] (const auto& s) { return s.use_count() == 1; }),
                       keptSamples.end());
}

void SolDrumProcessor::setPadParameter (int pad, const char* name, float value)
{
    auto* parameter = parameters.getParameter (DrumKit::parameterId (pad, name));
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    parameter->endChangeGesture();
}

// Le manopole del pad come appena creato. Per un campione: suona tutto, senza sfumare; per un suono di Sol Drum, il
// suo Decay. Livello, Pan, Taglio, chiusura, muto e solo restano come li avevi messi.
void SolDrumProcessor::resetPadParameters (int pad, bool forSample)
{
    for (const auto* name : { "tune", "character", "cents", "attack", "reverse", "start", "end", "fadeOut", "release" })
    {
        auto* parameter = parameters.getParameter (DrumKit::parameterId (pad, name));
        setPadParameter (pad, name, parameter->convertFrom0to1 (parameter->getDefaultValue()));
    }

    setPadParameter (pad, "decay", forSample ? DrumKit::maxDecaySeconds : getPadBuiltIn (pad).decaySeconds);
}

const DrumSounds::Sound& SolDrumProcessor::getPadBuiltIn (int pad) const
{
    return *getSources()->builtIn[(size_t) juce::jlimit (0, DrumKit::numPads - 1, pad)];
}

void SolDrumProcessor::setPadSound (int pad, const DrumSounds::Sound& sound)
{
    if (! juce::isPositiveAndBelow (pad, DrumKit::numPads))
        return;

    auto sources = *getSources();
    sources.samples[(size_t) pad] = nullptr;
    sources.files[(size_t) pad] = juce::File();
    sources.emptied[(size_t) pad] = false;
    sources.custom[(size_t) pad] = nullptr;
    sources.builtIn[(size_t) pad] = &sound;
    publish (std::move (sources));
    resetPadParameters (pad, false);
    setPadParameter (pad, "choke", (float) sound.chokeGroup);
}

std::shared_ptr<const DrumSounds::Custom> SolDrumProcessor::getPadCustom (int pad) const
{
    return getSources()->custom[(size_t) juce::jlimit (0, DrumKit::numPads - 1, pad)];
}

void SolDrumProcessor::setPadCustom (int pad, DrumSounds::Custom sound, bool asNew)
{
    if (! juce::isPositiveAndBelow (pad, DrumKit::numPads))
        return;

    const auto decay = sound.decaySeconds, choke = (float) sound.chokeGroup;
    auto sources = *getSources();
    sources.samples[(size_t) pad] = nullptr;
    sources.files[(size_t) pad] = juce::File();
    sources.emptied[(size_t) pad] = false;
    sources.custom[(size_t) pad] = std::make_shared<const DrumSounds::Custom> (std::move (sound));
    publish (std::move (sources));

    if (asNew)
    {
        resetPadParameters (pad, false);
        setPadParameter (pad, "decay", decay);
        setPadParameter (pad, "choke", choke);
    }
}

juce::String SolDrumProcessor::getPadCharacterName (int pad) const
{
    if (const auto custom = getPadCustom (pad))
        return custom->character;

    return getPadBuiltIn (pad).character;
}

juce::String SolDrumProcessor::getPadOrigin (int pad) const
{
    return getPadCustom (pad) != nullptr ? juce::String ("ENGINE sound") : juce::String (getPadBuiltIn (pad).machine) + " sound";
}

void SolDrumProcessor::loadReadyKit (const DrumSounds::Kit& kit)
{
    // Tutto come nuovo (anche Volume, Drive e Vel → livello), poi i suoni del kit con il loro Decay e la chiusura
    for (auto* parameter : getParameters())
        parameter->setValueNotifyingHost (parameter->getDefaultValue());

    PadSources sources;

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
        if (const auto* sound = DrumSounds::find (kit.sounds[(size_t) pad]))
            sources.builtIn[(size_t) pad] = sound;

    publish (std::move (sources));

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
    {
        setPadParameter (pad, "decay", getPadBuiltIn (pad).decaySeconds);
        setPadParameter (pad, "choke", (float) getPadBuiltIn (pad).chokeGroup);
    }

    setKitName (kit.name);
}

bool SolDrumProcessor::loadPadSample (int pad, const juce::File& file, juce::String* error)
{
    if (! juce::isPositiveAndBelow (pad, DrumKit::numPads))
        return false;

    auto sample = AudioSample::load (file, formats, error);

    if (sample == nullptr)
        return false;

    auto sources = *getSources();
    sources.samples[(size_t) pad] = std::move (sample);
    sources.files[(size_t) pad] = file;
    sources.emptied[(size_t) pad] = false;
    sources.custom[(size_t) pad] = nullptr;
    publish (std::move (sources));
    resetPadParameters (pad, true);
    return true;
}

void SolDrumProcessor::clearPad (int pad)
{
    if (! juce::isPositiveAndBelow (pad, DrumKit::numPads))
        return;

    auto sources = *getSources();
    sources.samples[(size_t) pad] = nullptr;
    sources.files[(size_t) pad] = juce::File();
    sources.emptied[(size_t) pad] = true;
    sources.custom[(size_t) pad] = nullptr;
    publish (std::move (sources));
    resetPadParameters (pad, false);
}

void SolDrumProcessor::restorePad (int pad)
{
    if (! juce::isPositiveAndBelow (pad, DrumKit::numPads))
        return;

    auto sources = *getSources();
    sources.samples[(size_t) pad] = nullptr;
    sources.files[(size_t) pad] = juce::File();
    sources.emptied[(size_t) pad] = false;
    sources.custom[(size_t) pad] = nullptr;
    publish (std::move (sources));
    resetPadParameters (pad, false);
}

DrumKit::Sound SolDrumProcessor::getPadSound (int pad) const
{
    return juce::isPositiveAndBelow (pad, DrumKit::numPads) ? soundOf (pad, *getSources()) : DrumKit::Sound::none;
}

std::shared_ptr<const AudioSample> SolDrumProcessor::getPadSample (int pad) const
{
    return juce::isPositiveAndBelow (pad, DrumKit::numPads) ? getSources()->samples[(size_t) pad] : nullptr;
}

juce::File SolDrumProcessor::getPadSampleFile (int pad) const
{
    return juce::isPositiveAndBelow (pad, DrumKit::numPads) ? getSources()->files[(size_t) pad] : juce::File();
}

bool SolDrumProcessor::isPadSampleMissing (int pad) const
{
    return getPadSampleFile (pad) != juce::File() && getPadSample (pad) == nullptr;
}

bool SolDrumProcessor::hasOwnSound (int pad) const
{
    const auto sources = getSources();
    return juce::isPositiveAndBelow (pad, DrumKit::numPads)
           && (sources->files[(size_t) pad] != juce::File() || sources->emptied[(size_t) pad] || sources->custom[(size_t) pad] != nullptr);
}

juce::StringArray SolDrumProcessor::getMissingSamples() const
{
    juce::StringArray missing;

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
        if (isPadSampleMissing (pad))
            missing.add ("pad " + juce::String (pad + 1) + ": " + getPadSampleFile (pad).getFullPathName());

    return missing;
}

juce::String SolDrumProcessor::getPadName (int pad) const
{
    const auto sources = getSources();
    pad = juce::jlimit (0, DrumKit::numPads - 1, pad);

    if (const auto file = sources->files[(size_t) pad]; file != juce::File())
        return file.getFileNameWithoutExtension();

    if (soundOf (pad, *sources) == DrumKit::Sound::none)
        return "Empty";

    return sources->custom[(size_t) pad] != nullptr ? sources->custom[(size_t) pad]->name : juce::String (sources->builtIn[(size_t) pad]->name);
}

// Per un campione: le prime tre lettere o cifre del nome del file ("kick_01.wav" → "KIC")
juce::String SolDrumProcessor::getPadShortName (int pad) const
{
    const auto sources = getSources();
    pad = juce::jlimit (0, DrumKit::numPads - 1, pad);

    if (const auto file = sources->files[(size_t) pad]; file != juce::File())
    {
        juce::String letters;

        for (auto character : file.getFileNameWithoutExtension())
            if (juce::CharacterFunctions::isLetterOrDigit (character) && letters.length() < 3)
                letters << juce::String::charToString (character);

        return letters.toUpperCase().paddedRight (' ', 3);
    }

    if (soundOf (pad, *sources) == DrumKit::Sound::none)
        return "---";

    return sources->custom[(size_t) pad] != nullptr ? sources->custom[(size_t) pad]->shortName.paddedRight (' ', 3).substring (0, 3)
                                                    : juce::String (sources->builtIn[(size_t) pad]->shortName);
}

//==============================================================================
// Stato

std::unique_ptr<juce::XmlElement> SolDrumProcessor::getStateXml()
{
    auto state = parameters.copyState();
    const auto sources = getSources();

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
    {
        state.removeProperty (sampleProperty (pad), nullptr);
        state.removeProperty (emptyProperty (pad), nullptr);
        state.removeProperty (soundProperty (pad), nullptr);

        if (const auto* sound = sources->builtIn[(size_t) pad]; sound != &DrumSounds::defaultFor (pad))
            state.setProperty (soundProperty (pad), juce::String (sound->id), nullptr);

        if (const auto file = sources->files[(size_t) pad]; file != juce::File())
            state.setProperty (sampleProperty (pad), file.getFullPathName(), nullptr);
        else if (sources->emptied[(size_t) pad])
            state.setProperty (emptyProperty (pad), true, nullptr);
    }

    // I suoni di ENGINE, interi, uno per pad
    auto xml = state.createXml();
    xml->deleteAllChildElementsWithTagName ("SolDrumSound");

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
    {
        if (const auto& custom = sources->custom[(size_t) pad])
        {
            auto element = DrumSounds::toXml (*custom);
            element->setAttribute ("pad", pad);
            xml->addChildElement (element.release());
        }
    }

    return xml;
}

bool SolDrumProcessor::setStateXml (const juce::XmlElement& state)
{
    if (! state.hasTagName (stateType))
        return false;

    parameters.replaceState (juce::ValueTree::fromXml (state));

    // I campioni del kit; uno che non c'è più resta segnato (isPadSampleMissing) e il pad tace
    PadSources sources;

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
    {
        if (const auto* sound = DrumSounds::find (state.getStringAttribute (soundProperty (pad))))
            sources.builtIn[(size_t) pad] = sound;

        // Su un altro computer il campione si cerca anche nella cartella Sol DAW di chi lo usa (InstalledLibrary)
        const auto file = InstalledLibrary::fileFor (state.getStringAttribute (sampleProperty (pad)));

        if (file != juce::File())
        {
            sources.files[(size_t) pad] = file;
            sources.samples[(size_t) pad] = AudioSample::load (sources.files[(size_t) pad], formats);
        }
        else
        {
            sources.emptied[(size_t) pad] = state.getBoolAttribute (emptyProperty (pad));
        }
    }

    for (auto* element : state.getChildWithTagNameIterator ("SolDrumSound"))
        if (const auto pad = element->getIntAttribute ("pad", -1); juce::isPositiveAndBelow (pad, DrumKit::numPads))
            if (auto custom = DrumSounds::fromXml (*element); custom.has_value() && sources.files[(size_t) pad] == juce::File())
                sources.custom[(size_t) pad] = std::make_shared<const DrumSounds::Custom> (std::move (*custom));

    publish (std::move (sources));
    return true;
}

bool SolDrumProcessor::isAtDefaults() const
{
    if (getKitName() != defaultKitName)
        return false;

    for (int pad = 0; pad < DrumKit::numPads; ++pad)
        if (hasOwnSound (pad) || &getPadBuiltIn (pad) != &DrumSounds::defaultFor (pad))
            return false;

    for (auto* parameter : getParameters())
        if (std::abs (parameter->getValue() - parameter->getDefaultValue()) > 1.0e-4f)
            return false;

    return true;
}

void SolDrumProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = getStateXml())
        copyXmlToBinary (*xml, destData);
}

void SolDrumProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        setStateXml (*xml);
}
