// Test del Vocoder: le note di una traccia MIDI arrivano al suo synth (anche nel motore, dalla tendina "Notes from");
// con Drone suona subito la sua nota; il suono segue il colore della voce e il Formant lo sposta; senza voce tace;
// le S si riconoscono; Pitch sposta il synth; gli accordi suonano; il carrier può venire da un altro canale;
// Spectral dichiara il suo ritardo e resta allineato; Freeze tiene il suono; tutti gli algoritmi e i punti di
// partenza suonano senza esplodere; il brano ricorda tutto.

#include "../src/AudioClips.h"
#include "../src/AudioEngine.h"
#include "../src/effects/Effects.h"
#include "../src/effects/VocoderProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    float get (VocoderProcessor& vocoder, const juce::String& id) { return vocoder.parameters.getRawParameterValue (id)->load(); }

    std::unique_ptr<VocoderProcessor> makeVocoder (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto vocoder = std::make_unique<VocoderProcessor>();

        for (const auto& [id, value] : values)
            set (*vocoder, id, value);

        vocoder->prepareToPlay (rate, blockSize);
        return vocoder;
    }

    struct Stereo
    {
        std::vector<float> left, right;
    };

    // input: il suono della traccia (la voce); key: un altro canale (nei canali 2 e 3), se c'è; notes: le note di ogni blocco
    Stereo run (VocoderProcessor& vocoder, double seconds, const std::function<float (int, int)>& input,
                const std::function<float (int, int)>& key = nullptr, const std::vector<int>& chord = {})
    {
        juce::AudioBuffer<float> buffer (key != nullptr ? 4 : 2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        Stereo out;

        for (int start = 0; start < total; start += blockSize)
        {
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                {
                    buffer.setSample (channel, i, input (start + i, channel));

                    if (key != nullptr)
                        buffer.setSample (channel + 2, i, key (start + i, channel));
                }

            midi.clear();

            if (start == 0)
                for (auto note : chord)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 10);

            vocoder.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                out.left.push_back (buffer.getSample (0, i));
                out.right.push_back (buffer.getSample (1, i));
            }
        }

        return out;
    }

    float rmsDb (const std::vector<float>& samples, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += samples[i] * samples[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    float levelAt (const std::vector<float>& samples, double hz, double from, double to)
    {
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));
        const auto w = twoPi * hz / rate;
        double re = 0.0, im = 0.0;

        for (auto i = a; i < b; ++i)
        {
            re += samples[i] * std::cos (w * (double) i);
            im -= samples[i] * std::sin (w * (double) i);
        }

        return (float) (20.0 * std::log10 (std::max (1.0e-12, 2.0 * std::sqrt (re * re + im * im) / (double) (b - a))));
    }

    float bandEnergy (const std::vector<float>& samples, double lowHz, double highHz)
    {
        auto total = 0.0;

        for (auto hz = lowHz; hz <= highHz; hz += 20.0)
            total += std::pow (10.0, levelAt (samples, hz, 1.0, 2.0) / 10.0);

        return (float) (10.0 * std::log10 (total + 1.0e-20));
    }

    float noiseAt (int n)
    {
        auto x = (juce::uint32) (n * 2654435761u + 12345u);
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return (float) x / 4294967295.0f * 2.0f - 1.0f;
    }

    // Una "voce": rumore (così ha tutte le frequenze) che passa per una risonanza a 1 kHz (un formante)
    std::function<float (int, int)> vowel (double hz = 1000.0)
    {
        auto samples = std::make_shared<std::vector<float>> ((size_t) (3.0 * rate));
        double low = 0.0, band = 0.0;
        const auto f = 2.0 * std::sin (juce::MathConstants<double>::pi * hz / rate), damping = 0.12;

        for (size_t n = 0; n < samples->size(); ++n)
        {
            low += f * band;
            const auto high = noiseAt ((int) n) - low - damping * band;
            band += f * high;
            (*samples)[n] = (float) (0.05 * band);
        }

        return [samples] (int n, int) { return (*samples)[(size_t) n % samples->size()]; };
    }

    float silence (int, int) { return 0.0f; }

    float peakOf (const std::vector<float>& samples)
    {
        auto peak = 0.0f;

        for (auto value : samples)
            peak = std::max (peak, std::abs (value));

        return peak;
    }

    double frequencyOf (int note) { return 440.0 * std::pow (2.0, (note - 69) / 12.0); }
}

void runVocoderTests()
{
    std::cout << "\nVocoder\n";

    {
        auto created = Effects::create ("vocoder");
        auto spectral = makeVocoder ({ { "algorithm", 5 } });
        check (dynamic_cast<VocoderProcessor*> (created.get()) != nullptr && Effects::nameOf ("vocoder") == "Vocoder" && created->getLatencySamples() == 0
                   && spectral->getLatencySamples() == VocoderProcessor::spectralSize,
               "Si crea; nessun ritardo, Spectral " + juce::String (VocoderProcessor::spectralSize) + " campioni");
    }

    {
        // Una catena di effetti passa al Vocoder le note della traccia che chiede (o della sua)
        struct Notes final : public Sidechain::NotesSource
        {
            juce::MidiBuffer buffer;
            const juce::MidiBuffer* notesOf (int trackId) const override { return trackId == 7 ? &buffer : nullptr; }
        } notes;

        notes.buffer.addEvent (juce::MidiMessage::noteOn (1, 64, 0.8f), 0);
        juce::MidiBuffer own;
        own.addEvent (juce::MidiMessage::noteOn (1, 52, 0.8f), 0);

        EffectChain chain;
        chain.prepare (rate, blockSize);
        auto* vocoder = dynamic_cast<VocoderProcessor*> (chain.add ("vocoder")->processor.get());
        juce::AudioBuffer<float> buffer (2, blockSize);
        buffer.clear();
        juce::MidiBuffer noMidi;

        vocoder->setNotesTrack (7);
        chain.process (buffer, noMidi, nullptr, &notes, &own);
        const auto fromOther = vocoder->getSynth().isHeld (64) && ! vocoder->getSynth().isHeld (52);
        vocoder->setNotesTrack (Sidechain::thisTrackNotes);
        chain.process (buffer, noMidi, nullptr, &notes, &own);
        check (fromOther && vocoder->getSynth().isHeld (52) && notes.buffer.getNumEvents() == 1, "La catena passa le note di un'altra traccia o della propria");
    }

    {
        // Nel motore: il Vocoder su una traccia audio suona le note di una traccia MIDI (muta: il suo strumento tace)
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        auto& keys = engine.getTrack (0);
        Clip clip;
        clip.id = newClipId();
        clip.length = 16.0;
        clip.notes = { MidiNote { 57, 0.0, 8.0, 100 } };
        keys.midi.setClips ({ clip });
        keys.channel.setMuted (true);

        auto& voice = engine.addTrack (true);
        juce::AudioBuffer<float> audio (2, (int) rate * 3);
        const auto sound = vowel();

        for (int c = 0; c < 2; ++c)
            for (int n = 0; n < audio.getNumSamples(); ++n)
                audio.setSample (c, n, sound (n, c));

        auto audioClip = AudioClips::makeClip (AudioSample::fromBuffer (juce::File ("/prova/voce.wav"), std::move (audio), rate), 0.0, 120.0);
        audioClip.followTempo = false;
        voice.midi.setClips ({ audioClip });
        auto* vocoder = dynamic_cast<VocoderProcessor*> (voice.effects.add ("vocoder")->processor.get());
        set (*vocoder, "drone", 0.0f);
        vocoder->setNotesTrack (keys.midi.getId());

        const auto choices = engine.noteChoices (vocoder);
        const auto listed = std::any_of (choices.begin(), choices.end(), [&keys] (const auto& choice) { return choice.index == keys.midi.getId(); });
        auto* onKeys = keys.effects.add ("vocoder")->processor.get();
        const auto own = engine.noteChoices (onKeys);
        const auto thisTrack = std::any_of (own.begin(), own.end(), [] (const auto& choice) { return choice.index == Sidechain::thisTrackNotes; });
        keys.effects.clear();

        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> out;
        engine.transport.play (0.0);

        for (int i = 0; i < 94; ++i)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

            for (int s = 0; s < blockSize; ++s)
                out.push_back (buffer.getSample (0, s));
        }

        // La voce ha il formante a 1 kHz: lì le armoniche della nota (880 e 1100 Hz), non in mezzo (990)
        const auto note = std::max (levelAt (out, frequencyOf (57) * 4.0, 0.5, 1.9), levelAt (out, frequencyOf (57) * 5.0, 0.5, 1.9));
        const auto beside = levelAt (out, frequencyOf (57) * 4.5, 0.5, 1.9);
        check (listed && thisTrack && vocoder->getSynth().isHeld (57) && note > beside + 15.0f && note > -50.0f,
               "Nel motore: il Vocoder suona le note della traccia MIDI scelta (" + juce::String (note - beside, 1) + " dB sopra il resto)");
    }

    {
        // Drone: senza note suona subito la sua nota, seguendo la voce; senza voce tace
        auto vocoder = makeVocoder();
        const auto out = run (*vocoder, 2.0, vowel());
        const auto c3 = levelAt (out.left, frequencyOf (48) * 8.0, 1.0, 2.0), beside = levelAt (out.left, frequencyOf (48) * 7.5, 1.0, 2.0);
        const auto level = rmsDb (out.left, 1.0, 2.0) - rmsDb (run (*makeVocoder ({ { "mix", 0.0f } }), 2.0, vowel()).left, 1.0, 2.0);

        auto quiet = makeVocoder();
        const auto silent = rmsDb (run (*quiet, 1.0, silence).left, 0.5, 1.0);
        check (c3 > beside + 15.0f && std::abs (level) < 8.0f && silent < -90.0f,
               "Drone: la nota (C3) c'è, il volume segue la voce (" + juce::String (level, 1) + " dB), senza voce silenzio");
    }

    {
        // Il colore della voce: il formante a 1 kHz resta a 1 kHz; con Formant +12 sale verso 2 kHz
        const auto tilt = [] (float shift, int which)
        {
            auto vocoder = makeVocoder ({ { "formant", shift }, { "algorithm", (float) which }, { "hfThru", 0.0f }, { "bright", 0.0f }, { "breath", 0.0f },
                                          { "unvoiced", 0.0f }, { "wave1", 4.0f }, { "oscMix", 0.0f } });
            const auto out = run (*vocoder, 2.0, vowel()).left;
            return bandEnergy (out, 1700.0, 2300.0) - bandEnergy (out, 800.0, 1200.0);
        };

        const auto classic = tilt (0.0f, 0), classicUp = tilt (12.0f, 0), spectral = tilt (0.0f, 5), spectralUp = tilt (12.0f, 5);
        check (classic < -6.0f && classicUp > classic + 10.0f && spectral < -6.0f && spectralUp > spectral + 10.0f,
               "Il colore della voce e il Formant (Classic " + juce::String (classic, 1) + " -> " + juce::String (classicUp, 1) + " dB, Spectral "
                   + juce::String (spectral, 1) + " -> " + juce::String (spectralUp, 1) + ")");
    }

    {
        // Le S: rumore solo sopra 5 kHz è riconosciuto
        auto vocoder = makeVocoder();
        auto hiss = std::make_shared<std::array<double, 4>>();
        run (*vocoder, 1.0, [hiss] (int n, int channel)
        {
            if (channel == 1)
                return (float) (*hiss)[3];

            // Un passa-alto a 5 kHz (due poli)
            const auto x = (double) noiseAt (n) * 0.2;
            const auto k = std::exp (-twoPi * 5000.0 / rate);
            (*hiss)[0] = k * ((*hiss)[0] + x - (*hiss)[1]);
            (*hiss)[1] = x;
            (*hiss)[2] = k * ((*hiss)[2] + (*hiss)[0] - (*hiss)[3]);
            (*hiss)[3] = (*hiss)[0];
            return (float) (*hiss)[2];
        });
        check (vocoder->getUnvoiced() > 0.5f, "Unvoiced: le S si riconoscono (" + juce::String (vocoder->getUnvoiced(), 2) + ")");
    }

    {
        // Pitch sposta il synth; gli accordi suonano tutti
        auto up = makeVocoder ({ { "pitch", 12.0f }, { "unison", 1.0f }, { "oscMix", 0.0f } });
        const auto out = run (*up, 2.0, vowel()).left;
        check (levelAt (out, frequencyOf (60), 1.0, 2.0) > levelAt (out, frequencyOf (48), 1.0, 2.0) + 15.0f, "Pitch +12: il synth un'ottava su");

        auto chord = makeVocoder ({ { "drone", 0.0f }, { "unison", 1.0f }, { "oscMix", 0.0f } });
        const auto played = run (*chord, 2.0, vowel(), nullptr, { 60, 64, 67 }).left;
        const auto weakest = std::min ({ levelAt (played, frequencyOf (60), 1.0, 2.0), levelAt (played, frequencyOf (64), 1.0, 2.0), levelAt (played, frequencyOf (67), 1.0, 2.0) });
        check (weakest > levelAt (played, frequencyOf (62), 1.0, 2.0) + 12.0f && chord->getSynth().isHeld (64), "Poly: un accordo di tre note suona tutto");
    }

    {
        // Il carrier da un altro canale: la voce dà le parole a quel suono (qui un La a 330 Hz)
        auto vocoder = makeVocoder ({ { "carrier", 2.0f } });
        vocoder->setKeySource (Sidechain::Kind::track, 3);
        const auto out = run (*vocoder, 2.0, vowel(), [] (int n, int) { return 0.3f * (float) std::sin (twoPi * 330.0 * n / rate); }).left;
        check (vocoder->isReceivingKey() && levelAt (out, 330.0, 1.0, 2.0) > levelAt (out, 300.0, 1.0, 2.0) + 15.0f && vocoder->request().index == 3,
               "Carrier da Key: la voce dà le parole a un altro canale");
    }

    {
        // Spectral: con Mix a 0 il suono identico, in ritardo quanto dichiarato
        auto vocoder = makeVocoder ({ { "algorithm", 5.0f }, { "mix", 0.0f } });
        const auto input = vowel();
        const auto out = run (*vocoder, 1.0, input);
        const auto latency = (size_t) vocoder->getLatencySamples();
        auto worst = 0.0f;

        for (size_t i = latency; i < out.left.size(); ++i)
            worst = std::max (worst, std::abs (out.left[i] - input ((int) (i - latency), 0)));

        check (worst < 1.0e-6f, "Spectral: il suono pulito resta allineato al ritardo");
    }

    {
        // Freeze: la voce si ferma, il suono resta
        auto vocoder = makeVocoder();
        const auto sound = vowel();
        run (*vocoder, 1.0, sound);
        set (*vocoder, "freeze", 1.0f);
        const auto held = rmsDb (run (*vocoder, 1.0, silence).left, 0.3, 1.0);
        check (held > -40.0f, "Freeze: senza voce il suono resta (" + juce::String (held, 1) + " dB)");
    }

    {
        // Tutti gli algoritmi suonano, a un volume vicino alla voce; Robotic e Creative sono diversi da Classic (su una
        // voce che parla: sillabe, 4 al secondo)
        auto worst = 0.0f;
        std::vector<std::vector<float>> outputs;
        const auto steady = vowel();
        const auto speaking = [&steady] (int n, int c)
        {
            const auto syllable = 0.5f + 0.5f * (float) std::sin (twoPi * 4.0 * n / rate);
            return steady (n, c) * syllable * syllable * 2.0f;
        };
        const auto reference = rmsDb (run (*makeVocoder ({ { "mix", 0.0f } }), 2.0, speaking).left, 1.0, 2.0);

        for (int which = 0; which < VocoderProcessor::numAlgorithms; ++which)
        {
            auto vocoder = makeVocoder ({ { "algorithm", (float) which } });
            outputs.push_back (run (*vocoder, 2.0, speaking).left);
            worst = std::max (worst, std::abs (rmsDb (outputs.back(), 1.0, 2.0) - reference));
        }

        const auto differs = [&outputs] (int a, int b)
        {
            std::vector<float> difference;

            for (size_t i = 0; i < outputs[(size_t) a].size(); ++i)
                difference.push_back (outputs[(size_t) a][i] - outputs[(size_t) b][i]);

            return rmsDb (difference, 1.0, 2.0) - rmsDb (outputs[(size_t) a], 1.0, 2.0);
        };

        check (worst < 10.0f && differs (3, 0) > -10.0f && differs (6, 0) > -10.0f,
               "I sette algoritmi suonano (al massimo " + juce::String (worst, 1) + " dB dalla voce) e sono diversi");
    }

    {
        // I punti di partenza: niente esplode
        auto worst = 0.0f;
        auto finite = true;

        const auto loud = vowel();

        for (const auto& point : VocoderProcessor::startingPoints())
        {
            auto vocoder = makeVocoder();
            vocoder->applyStartingPoint (point);
            const auto out = run (*vocoder, 1.5, [&loud] (int n, int c) { return 4.0f * loud (n, c); });

            for (auto value : out.left)
                finite = finite && std::isfinite (value);

            worst = std::max (worst, peakOf (out.left));
        }

        check (VocoderProcessor::startingPoints().size() == 11 && finite && worst < 8.0f,
               "11 punti di partenza: niente esplode (picco " + juce::String (worst, 2) + ")");
    }

    {
        // Il brano ricorda tutto, anche da dove vengono le note e il canale del Key
        auto first = makeVocoder ({ { "algorithm", 4.0f }, { "bands", 28.0f }, { "carrier", 2.0f }, { "formant", -3.0f }, { "voiceMode", 1.0f } });
        first->setNotesTrack (12);
        first->setKeySource (Sidechain::Kind::group, 1);
        juce::MemoryBlock state;
        first->getStateInformation (state);
        VocoderProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) get (second, "algorithm") == 4 && (int) get (second, "bands") == 28 && second.notesTrack() == 12
                   && second.getKeySource() == std::make_pair (Sidechain::Kind::group, 1) && std::abs (get (second, "formant") + 3.0f) < 0.01f,
               "Il brano ricorda algoritmo, bande, la traccia delle note e il canale del Key");
    }
}
