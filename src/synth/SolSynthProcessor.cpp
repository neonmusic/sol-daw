#include "SolSynthProcessor.h"
#include "SolSynthEditor.h"
#include "../drum/DrumWavetables.h"
#include "../drum/DrumSounds.h"

namespace
{
    juce::NormalisableRange<float> secondsRange (float minimum, float maximum, float centre)
    {
        juce::NormalisableRange<float> range (minimum, maximum);
        range.setSkewForCentre (centre); // più precisione sui tempi brevi
        return range;
    }

    const juce::StringArray waves { "Sine", "Triangle", "Saw", "Square", "Wavetable" };
    const juce::StringArray filterTypes { "Off", "LP 24", "LP 12", "HP", "BP" };

    juce::StringArray divisionNames()
    {
        juce::StringArray names;

        for (const auto& division : DrumSounds::syncDivisions())
            names.add (division.name);

        return names;
    }
}

const juce::StringArray& SolSynthProcessor::targetNames()
{
    static const juce::StringArray names { "Pitch", "OSC 2 pitch", "Cutoff", "Reso", "WT position 1", "WT position 2", "PW", "FM",
                                           "OSC 2 level", "Noise", "Detune", "Volume", "Pan", "Drive", "Fold", "Crush", "Wow" };
    return names;
}

const juce::StringArray& SolSynthProcessor::scaleNames()
{
    static const juce::StringArray names { "Equal", "Just", "Quarter", "19-Tone", "Slendro", "Pelog", "Broken" };
    return names;
}

SolSynthProcessor::SolSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "SolSynth1", createParameterLayout())
{
    volumeParameter = parameters.getRawParameterValue ("volume");
    voiceModeParameter = parameters.getRawParameterValue ("voiceMode");
    DrumWavetables::prepare(); // le tabelle d'onda (una volta sola per tutto Sol DAW)

    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new SolSynthVoice());

    synth.addSound (new SolSynthSound());
}

juce::AudioProcessorValueTreeState::ParameterLayout SolSynthProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Int = juce::AudioParameterInt;
    using Bool = juce::AudioParameterBool;
    using Attributes = juce::AudioParameterFloatAttributes;

    // Valori leggibili sotto le manopole: "0.30 s", "70 %", "1.2 kHz", "+7 st"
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
                                                               : juce::String (juce::roundToInt (value)) + " Hz";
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

    auto id = [] (const char* name) { return juce::ParameterID { name, 1 }; };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Sol Synth 1: gli stessi nomi e valori di sempre (OSC 1 e l'inviluppo del volume)
    layout.add (std::make_unique<Choice> (id ("waveform"), "Waveform", waves, 2),
                std::make_unique<Float> (id ("attack"), "Attack", secondsRange (0.001f, 5.0f, 0.5f), 0.01f, seconds),
                std::make_unique<Float> (id ("decay"), "Decay", secondsRange (0.001f, 5.0f, 0.5f), 0.3f, seconds),
                std::make_unique<Float> (id ("sustain"), "Sustain", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent),
                std::make_unique<Float> (id ("release"), "Release", secondsRange (0.001f, 10.0f, 1.0f), 0.4f, seconds),
                std::make_unique<Float> (id ("volume"), "Volume", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, percent));

    // Il motore: "ENGINE" per tutti i synth nuovi; "Sol Synth 1" per i brani salvati prima (setStateXml), che con il
    // suono di allora si calcolano come allora. Non si automatizza e non si vede
    layout.add (std::make_unique<Choice> (id ("engine"), "Engine", juce::StringArray { "Sol Synth 1", "ENGINE" }, 1,
                                          juce::AudioParameterChoiceAttributes().withAutomatable (false)));

    // OSC 1
    layout.add (std::make_unique<Choice> (id ("osc1Table"), "OSC 1 table", DrumWavetables::names(), 0),
                std::make_unique<Float> (id ("osc1Position"), "OSC 1 position", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Int> (id ("osc1Octave"), "OSC 1 octave", -3, 3, 0),
                std::make_unique<Float> (id ("osc1Level"), "OSC 1 level", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                std::make_unique<Int> (id ("unison"), "Unison", 1, SolSynthVoice::maxUnison, 1),
                std::make_unique<Float> (id ("detune"), "Detune", juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, percent));

    // OSC 2
    layout.add (std::make_unique<Float> (id ("osc2Level"), "OSC 2 level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Choice> (id ("osc2Wave"), "OSC 2 wave", waves, 2),
                std::make_unique<Choice> (id ("osc2Table"), "OSC 2 table", DrumWavetables::names(), 0),
                std::make_unique<Float> (id ("osc2Position"), "OSC 2 position", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("osc2Semitones"), "OSC 2 semitones", juce::NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f, semitones),
                std::make_unique<Float> (id ("osc2Cents"), "OSC 2 fine", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 7.0f, cents),
                std::make_unique<Bool> (id ("osc2Sync"), "OSC 2 sync", false),
                std::make_unique<Bool> (id ("osc2Ring"), "OSC 2 ring", false),
                std::make_unique<Float> (id ("fm"), "FM", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("pulseWidth"), "Pulse width", juce::NormalisableRange<float> (0.05f, 0.95f), 0.5f, percent));

    // Sub e rumore
    layout.add (std::make_unique<Float> (id ("sub"), "Sub", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Choice> (id ("subOctave"), "Sub octave", juce::StringArray { "-1 oct", "-2 oct" }, 0),
                std::make_unique<Float> (id ("noise"), "Noise", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("noiseColor"), "Noise color", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPercent));

    // Il filtro e il suo inviluppo
    layout.add (std::make_unique<Choice> (id ("filterType"), "Filter", filterTypes, 0),
                std::make_unique<Float> (id ("cutoff"), "Cutoff", secondsRange (20.0f, 20000.0f, 1000.0f), 4000.0f, hertz),
                std::make_unique<Float> (id ("resonance"), "Resonance", juce::NormalisableRange<float> (0.0f, 1.0f), 0.2f, percent),
                std::make_unique<Float> (id ("filterEnv"), "Filter env", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, signedPercent),
                std::make_unique<Float> (id ("keyTrack"), "Key track", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("filterAttack"), "Filter attack", secondsRange (0.001f, 5.0f, 0.5f), 0.01f, seconds),
                std::make_unique<Float> (id ("filterDecay"), "Filter decay", secondsRange (0.001f, 5.0f, 0.5f), 0.5f, seconds),
                std::make_unique<Float> (id ("filterSustain"), "Filter sustain", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("filterRelease"), "Filter release", secondsRange (0.001f, 10.0f, 1.0f), 0.5f, seconds),
                std::make_unique<Float> (id ("drive"), "Drive", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent));

    // Le voci e l'uscita
    layout.add (std::make_unique<Choice> (id ("voiceMode"), "Voice mode", juce::StringArray { "Poly", "Mono", "Legato" }, 0),
                std::make_unique<Float> (id ("glide"), "Glide", secondsRange (0.0f, 2.0f, 0.2f), 0.0f, seconds),
                std::make_unique<Float> (id ("velocity"), "Velocity", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                std::make_unique<Float> (id ("width"), "Width", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, percent));
    // Le modulazioni: LFO 1 (di solito sul filtro), LFO 2 (il vibrato), MOD ENV
    for (int i = 1; i <= 2; ++i)
    {
        const auto prefix = "lfo" + juce::String (i);
        const auto name = "LFO " + juce::String (i) + " ";
        auto pid = [prefix] (const char* what) { return juce::ParameterID { prefix + what, 1 }; };
        layout.add (std::make_unique<Bool> (pid ("On"), name + "on", false),
                    std::make_unique<Choice> (pid ("Shape"), name + "shape", juce::StringArray { "Sine", "Triangle", "Saw", "Square", "S&H" }, i == 1 ? 0 : 1),
                    std::make_unique<Bool> (pid ("Sync"), name + "sync", i == 1),
                    std::make_unique<Bool> (pid ("Retrig"), name + "retrig", true),
                    std::make_unique<Float> (pid ("Rate"), name + "rate", secondsRange (0.05f, 40.0f, 4.0f), i == 1 ? 2.0f : 5.5f,
                                             Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (value, value < 10.0f ? 1 : 0) + " Hz"; })),
                    std::make_unique<Choice> (pid ("Division"), name + "division", divisionNames(), 4),
                    std::make_unique<Float> (pid ("Delay"), name + "delay", secondsRange (0.0f, 3.0f, 0.5f), i == 1 ? 0.0f : 0.4f, seconds),
                    std::make_unique<Float> (pid ("Amount"), name + "amount", juce::NormalisableRange<float> (-1.0f, 1.0f), i == 1 ? 0.3f : 0.08f, signedPercent),
                    std::make_unique<Choice> (pid ("Target"), name + "target", targetNames(), i == 1 ? 2 : 0));
    }

    layout.add (std::make_unique<Bool> (id ("modEnvOn"), "MOD ENV on", false),
                std::make_unique<Float> (id ("modEnvAttack"), "MOD ENV attack", secondsRange (0.0f, 2.0f, 0.2f), 0.005f, seconds),
                std::make_unique<Float> (id ("modEnvDecay"), "MOD ENV decay", secondsRange (0.005f, 5.0f, 0.6f), 1.0f, seconds),
                std::make_unique<Float> (id ("modEnvAmount"), "MOD ENV amount", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.5f, signedPercent),
                std::make_unique<Choice> (id ("modEnvTarget"), "MOD ENV target", targetNames(), 2));

    // LAB: TUNING, TAPE, FOLD, CRUSH, CHAOS (tutti spenti in un Sol Synth nuovo)
    juce::StringArray noteNames;

    for (int i = 0; i < 12; ++i)
        noteNames.add (juce::MidiMessage::getMidiNoteName (i, true, false, 4));

    const auto bitsText = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (value, 1) + " bit"; })
                                      .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); });
    layout.add (std::make_unique<Bool> (id ("tuningOn"), "TUNING on", false),
                std::make_unique<Choice> (id ("scale"), "Scale", scaleNames(), 0),
                std::make_unique<Choice> (id ("root"), "Root", noteNames, 0),
                std::make_unique<Float> (id ("spread"), "Spread", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("drift"), "Drift", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Bool> (id ("tapeOn"), "TAPE on", false),
                std::make_unique<Float> (id ("wow"), "Wow", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("flutter"), "Flutter", juce::NormalisableRange<float> (0.0f, 1.0f), 0.2f, percent),
                std::make_unique<Float> (id ("age"), "Age", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Bool> (id ("foldOn"), "FOLD on", false),
                std::make_unique<Float> (id ("fold"), "Fold", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Float> (id ("foldShape"), "Fold shape", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Bool> (id ("crushOn"), "CRUSH on", false),
                std::make_unique<Float> (id ("bits"), "Bits", juce::NormalisableRange<float> (1.0f, 16.0f), 8.0f, bitsText),
                std::make_unique<Float> (id ("crushRate"), "Crush rate", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("crushMix"), "Crush mix", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                std::make_unique<Bool> (id ("chaosOn"), "CHAOS on", false),
                std::make_unique<Float> (id ("chaos"), "Chaos", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent),
                std::make_unique<Float> (id ("glitch"), "Glitch", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Bool> (id ("chaosPitch"), "Chaos pitch", true),
                std::make_unique<Bool> (id ("chaosCutoff"), "Chaos cutoff", true),
                std::make_unique<Bool> (id ("chaosWave"), "Chaos wave", false),
                std::make_unique<Bool> (id ("chaosPan"), "Chaos pan", false));

    // FX: CHORUS, DELAY, SPACE (spenti in un Sol Synth nuovo)
    juce::StringArray delayNames;

    for (const auto& division : SynthFx::delayDivisions())
        delayNames.add (division.name);

    const auto milliseconds = Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " ms"; })
                                          .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); });
    layout.add (std::make_unique<Bool> (id ("chorusOn"), "CHORUS on", false),
                std::make_unique<Choice> (id ("chorusMode"), "Chorus mode", juce::StringArray { "I", "II", "I+II", "Wide" }, 0),
                std::make_unique<Float> (id ("chorusRate"), "Chorus rate", secondsRange (0.05f, 8.0f, 1.0f), 0.6f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return juce::String (value, 2) + " Hz"; })),
                std::make_unique<Float> (id ("chorusDepth"), "Chorus depth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Float> (id ("chorusMix"), "Chorus mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, percent),
                std::make_unique<Bool> (id ("delayOn"), "DELAY on", false),
                std::make_unique<Bool> (id ("delaySync"), "Delay sync", true),
                std::make_unique<Choice> (id ("delayDivision"), "Delay time", delayNames, 4),
                std::make_unique<Float> (id ("delayTime"), "Delay ms", secondsRange (10.0f, 2000.0f, 400.0f), 350.0f, milliseconds),
                std::make_unique<Float> (id ("delayFeedback"), "Delay feedback", juce::NormalisableRange<float> (0.0f, 0.95f), 0.4f, percent),
                std::make_unique<Float> (id ("delayTone"), "Delay tone", juce::NormalisableRange<float> (0.0f, 1.0f), 0.6f, percent),
                std::make_unique<Bool> (id ("delayPingPong"), "Delay ping-pong", true),
                std::make_unique<Float> (id ("delayMix"), "Delay mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, percent),
                std::make_unique<Bool> (id ("spaceOn"), "SPACE on", false),
                std::make_unique<Choice> (id ("spaceType"), "Space", juce::StringArray { "Room", "Plate", "Hall" }, 2),
                std::make_unique<Float> (id ("spaceSize"), "Space size", juce::NormalisableRange<float> (0.0f, 1.0f), 0.6f, percent),
                std::make_unique<Float> (id ("spaceDamp"), "Space damp", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, percent),
                std::make_unique<Float> (id ("spaceMix"), "Space mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, percent));

    // ARP e DRILL (spento in un Sol Synth nuovo)
    juce::StringArray rateNames;

    for (const auto& rate : SynthArp::rates())
        rateNames.add (rate.name);

    layout.add (std::make_unique<Bool> (id ("arpOn"), "ARP on", false),
                std::make_unique<Choice> (id ("arpMode"), "Arp mode", SynthArp::modeNames(), 0),
                std::make_unique<Choice> (id ("arpRate"), "Arp rate", rateNames, 3),
                std::make_unique<Int> (id ("arpOctaves"), "Arp octaves", 1, 4, 1),
                std::make_unique<Float> (id ("arpGate"), "Arp gate", juce::NormalisableRange<float> (0.05f, 1.0f), 0.6f, percent),
                std::make_unique<Float> (id ("arpSwing"), "Arp swing", juce::NormalisableRange<float> (0.0f, 0.6f), 0.0f, percent),
                std::make_unique<Bool> (id ("arpHold"), "Arp hold", false),
                std::make_unique<Float> (id ("arpChance"), "Arp chance", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent),
                std::make_unique<Float> (id ("arpRatchet"), "Arp ratchet", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("arpLeap"), "Arp leap", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent),
                std::make_unique<Float> (id ("arpAccent"), "Arp accent", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent));
    return layout;
}

float SolSynthProcessor::value (const char* id) const
{
    return parameters.getRawParameterValue (id)->load();
}

SynthSettings SolSynthProcessor::currentSettings() const
{
    SynthSettings s;
    s.wave1 = (Waveform) juce::roundToInt (value ("waveform"));
    s.table1 = juce::roundToInt (value ("osc1Table"));
    s.position1 = value ("osc1Position");
    s.octave1 = juce::roundToInt (value ("osc1Octave"));
    s.level1 = value ("osc1Level");
    s.unison = juce::roundToInt (value ("unison"));
    s.detune = value ("detune");
    s.level2 = value ("osc2Level");
    s.wave2 = (Waveform) juce::roundToInt (value ("osc2Wave"));
    s.table2 = juce::roundToInt (value ("osc2Table"));
    s.position2 = value ("osc2Position");
    s.semitones2 = value ("osc2Semitones");
    s.cents2 = value ("osc2Cents");
    s.sync = value ("osc2Sync") >= 0.5f;
    s.ring = value ("osc2Ring") >= 0.5f;
    s.fm = value ("fm");
    s.pulseWidth = value ("pulseWidth");
    s.sub = value ("sub");
    s.subOctaves = juce::roundToInt (value ("subOctave")) + 1;
    s.noise = value ("noise");
    s.noiseColor = value ("noiseColor");
    s.filterType = juce::roundToInt (value ("filterType"));
    s.cutoff = value ("cutoff");
    s.resonance = value ("resonance");
    s.filterEnv = value ("filterEnv");
    s.keyTrack = value ("keyTrack");
    s.drive = value ("drive");
    s.ampEnvelope = { value ("attack"), value ("decay"), value ("sustain"), value ("release") };
    s.filterEnvelope = { value ("filterAttack"), value ("filterDecay"), value ("filterSustain"), value ("filterRelease") };
    s.glide = juce::roundToInt (value ("voiceMode")) == 0 ? 0.0f : value ("glide");
    s.velocity = value ("velocity");
    s.width = value ("width");

    for (size_t i = 0; i < s.lfos.size(); ++i)
    {
        const auto prefix = "lfo" + juce::String ((int) i + 1);
        auto get = [this, &prefix] (const char* what) { return parameters.getRawParameterValue (prefix + what)->load(); };
        auto& lfo = s.lfos[i];
        lfo.on = get ("On") >= 0.5f;
        lfo.shape = juce::roundToInt (get ("Shape"));
        lfo.sync = get ("Sync") >= 0.5f;
        lfo.retrig = get ("Retrig") >= 0.5f;
        lfo.rate = get ("Rate");
        const auto& divisions = DrumSounds::syncDivisions();
        lfo.beats = divisions[(size_t) juce::jlimit (0, (int) divisions.size() - 1, juce::roundToInt (get ("Division")))].beats;
        lfo.delay = get ("Delay");
        lfo.amount = get ("Amount");
        lfo.target = (SynthSettings::Target) juce::roundToInt (get ("Target"));
    }

    s.modEnv.on = value ("modEnvOn") >= 0.5f;
    s.modEnv.attack = value ("modEnvAttack");
    s.modEnv.decay = value ("modEnvDecay");
    s.modEnv.amount = value ("modEnvAmount");
    s.modEnv.target = (SynthSettings::Target) juce::roundToInt (value ("modEnvTarget"));
    s.bpm = tempoBpm;
    s.ppq = tempoPpq;
    s.playing = tempoPlaying;
    s.freePhases = freePhases;

    s.tuning = value ("tuningOn") >= 0.5f;
    s.scale = juce::roundToInt (value ("scale"));
    s.root = juce::roundToInt (value ("root"));
    s.spread = value ("spread");
    s.drift = value ("drift");
    s.tape = value ("tapeOn") >= 0.5f;
    s.wow = value ("wow");
    s.flutter = value ("flutter");
    s.tapeTime = tapeTime;
    s.legacy = value ("engine") < 0.5f;
    s.fold = value ("foldOn") >= 0.5f;
    s.foldAmount = value ("fold");
    s.foldShape = value ("foldShape");
    s.crush = value ("crushOn") >= 0.5f;
    s.bits = value ("bits");
    s.crushRate = value ("crushRate");
    s.crushMix = value ("crushMix");
    s.chaos = value ("chaosOn") >= 0.5f;
    s.chaosAmount = value ("chaos");
    s.glitch = value ("glitch");
    s.chaosPitch = value ("chaosPitch") >= 0.5f;
    s.chaosCutoff = value ("chaosCutoff") >= 0.5f;
    s.chaosWave = value ("chaosWave") >= 0.5f;
    s.chaosPan = value ("chaosPan") >= 0.5f;
    return s;
}

ArpSettings SolSynthProcessor::arpSettings() const
{
    ArpSettings s;
    s.on = value ("arpOn") >= 0.5f;
    s.hold = value ("arpHold") >= 0.5f;
    s.mode = juce::roundToInt (value ("arpMode"));
    const auto& rates = SynthArp::rates();
    s.stepBeats = rates[(size_t) juce::jlimit (0, (int) rates.size() - 1, juce::roundToInt (value ("arpRate")))].beats;
    s.octaves = juce::roundToInt (value ("arpOctaves"));
    s.gate = value ("arpGate");
    s.swing = value ("arpSwing");
    s.chance = value ("arpChance");
    s.ratchet = value ("arpRatchet");
    s.leap = value ("arpLeap");
    s.accent = value ("arpAccent");
    return s;
}

SynthFxSettings SolSynthProcessor::fxSettings() const
{
    SynthFxSettings s;
    s.tape = value ("tapeOn") >= 0.5f;
    s.age = value ("age");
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
    s.bpm = tempoBpm;
    return s;
}

void SolSynthProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    fx.prepare (sampleRate);
    preparedRate = sampleRate;
    arpOutput.ensureSize (2048);
    outputGain.reset (sampleRate, 0.02); // 20 ms per evitare scatti quando giri il volume
    outputGain.setCurrentAndTargetValue (volumeParameter->load());
}

void SolSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    // Il tempo del brano, per gli LFO con SYNC
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            if (const auto songBpm = position->getBpm())
                tempoBpm = juce::jlimit (20.0, 999.0, *songBpm);

            if (const auto songPpq = position->getPpqPosition())
                tempoPpq = *songPpq;

            tempoPlaying = position->getIsPlaying();
        }

    const auto settings = currentSettings();

    // Gli LFO liberi vanno avanti anche quando nessuna nota suona
    for (size_t i = 0; i < freePhases.size(); ++i)
    {
        const auto& lfo = settings.lfos[i];
        const auto hz = lfo.sync ? tempoBpm / 60.0 / std::max (0.03125, lfo.beats) : (double) lfo.rate;
        freePhases[i] += hz * buffer.getNumSamples() / std::max (1.0, preparedRate);
        freePhases[i] -= std::floor (freePhases[i]);
    }

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SolSynthVoice*> (synth.getVoice (i)))
            voice->setSettings (settings);

    // Il nastro di TAPE gira sempre (le voci ondeggiano tutte insieme)
    tapeTime += buffer.getNumSamples() / std::max (1.0, preparedRate);

    keyboard.processNextMidiBuffer (midiMessages, 0, buffer.getNumSamples(), true);

    // L'arpeggiatore: dalle note suonate a quelle che suonano le voci (spento, passano come sono)
    arp.process (midiMessages, arpOutput, buffer.getNumSamples(), preparedRate, tempoBpm, tempoPlaying, tempoPpq, arpSettings());
    buffer.clear();
    synth.renderNextBlock (buffer, arpOutput, 0, buffer.getNumSamples());
    fx.process (buffer, fxSettings());

    outputGain.setTargetValue (volumeParameter->load());
    outputGain.applyGain (buffer, buffer.getNumSamples());

    // Il display: le ultime uscite, in mono
    auto write = scopeWrite.load();
    auto loud = false;
    const auto* left = buffer.getReadPointer (0);
    const auto* right = buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0);

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const auto mono = (left[i] + right[i]) * 0.5f;
        scope[(size_t) write] = mono;
        write = (write + 1) % scopeSize;
        loud = loud || std::abs (mono) > 1.0e-4f;
    }

    scopeWrite.store (write);

    if (loud)
        lastSoundTime.store (juce::Time::getMillisecondCounter());
}

bool SolSynthProcessor::copyScope (float* destination, int count) const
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
// Mono e Legato: una voce sola. I tasti tenuti si ricordano: lasciato l'ultimo, torna quello di prima

void SolSynthProcessor::Engine::noteOn (int midiChannel, int midiNoteNumber, float velocity)
{
    const auto modeNow = currentMode();

    // Ogni nota ha il suo numero: Drift e CHAOS pescano diverso a ogni nota (e uguale se il brano si risuona da capo)
    ++noteSerial;

    for (int i = 0; i < getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SolSynthVoice*> (getVoice (i)))
            voice->setNoteSeed (noteSerial);

    if (modeNow == 0)
    {
        juce::Synthesiser::noteOn (midiChannel, midiNoteNumber, velocity);
        return;
    }

    auto* voice = dynamic_cast<SolSynthVoice*> (getVoice (0));
    auto* sound = getSound (0).get();

    if (voice == nullptr || sound == nullptr)
        return;

    // Le voci rimaste dal Poly finiscono piano
    for (int i = 1; i < getNumVoices(); ++i)
        if (getVoice (i)->isVoiceActive())
            getVoice (i)->stopNote (0.0f, true);

    const auto sounding = ! held.isEmpty() && voice->isVoiceActive();
    held.removeAllInstancesOf (midiNoteNumber);
    held.add (midiNoteNumber);
    lastVelocity = velocity;

    // Legato: con un tasto già giù la nota cambia senza ripartire (e scivola, con il Glide)
    if (sounding && modeNow == 2)
    {
        voice->glideTo (midiNoteNumber);
        return;
    }

    if (voice->isVoiceActive())
        voice->setGlideFrom (voice->getCurrentNote());

    startVoice (voice, sound, midiChannel, midiNoteNumber, velocity);
}

void SolSynthProcessor::Engine::noteOff (int midiChannel, int midiNoteNumber, float velocity, bool allowTailOff)
{
    if (currentMode() == 0 || ! held.contains (midiNoteNumber))
    {
        held.removeAllInstancesOf (midiNoteNumber);
        juce::Synthesiser::noteOff (midiChannel, midiNoteNumber, velocity, allowTailOff);
        return;
    }

    auto* voice = dynamic_cast<SolSynthVoice*> (getVoice (0));
    const auto wasLast = held.getLast() == midiNoteNumber;
    held.removeAllInstancesOf (midiNoteNumber);

    if (voice == nullptr || ! wasLast)
        return;

    // Nessun tasto: la nota si chiude; se no torna quello tenuto prima
    if (held.isEmpty())
    {
        voice->stopNote (velocity, allowTailOff);
        return;
    }

    const auto previous = held.getLast();

    if (currentMode() == 2)
    {
        voice->glideTo (previous);
        return;
    }

    voice->setGlideFrom (voice->getCurrentNote());
    startVoice (voice, getSound (0).get(), midiChannel, previous, lastVelocity);
}

//==============================================================================

juce::AudioProcessorEditor* SolSynthProcessor::createEditor()
{
    return new SolSynthEditor (*this);
}

void SolSynthProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SolSynthProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        setStateXml (*xml);
}

bool SolSynthProcessor::setStateXml (const juce::XmlElement& state)
{
    if (! state.hasTagName (parameters.state.getType().toString()))
        return false;

    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    parameters.replaceState (juce::ValueTree::fromXml (state));

    // Uno stato di prima del motore nuovo: le note come allora
    if (state.getChildByAttribute ("id", "engine") == nullptr)
        if (auto* engine = parameters.getParameter ("engine"))
            engine->setValueNotifyingHost (0.0f);

    return true;
}
