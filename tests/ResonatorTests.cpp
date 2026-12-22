// Test del Resonator: le corde suonano le note di Root e Chord e durano quanto Decay; le note di una traccia MIDI
// le accordano (anche dalla catena); il corpo suona i modi del suo oggetto, il metallo tiene gli acuti più del legno;
// lo spettro porta il rumore sulle note della scala e Freeze lo tiene; Mix a 0 lascia il suono com'è; una nota
// ferma proprio sulla corda non supera 0 dB; tutti i punti di partenza suonano senza esplodere; il brano ricorda.

#include "../src/effects/EffectChain.h"
#include "../src/effects/Effects.h"
#include "../src/effects/ResonatorProcessor.h"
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

    float get (ResonatorProcessor& resonator, const juce::String& id) { return resonator.parameters.getRawParameterValue (id)->load(); }

    std::unique_ptr<ResonatorProcessor> makeResonator (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto resonator = std::make_unique<ResonatorProcessor>();
        set (*resonator, "mix", 1.0f);
        set (*resonator, "inputCut", 20.0f);

        for (const auto& [id, value] : values)
            set (*resonator, id, value);

        resonator->prepareToPlay (rate, blockSize);
        return resonator;
    }

    // notes: le note che arrivano nel primo blocco
    std::vector<float> run (ResonatorProcessor& resonator, double seconds, const std::function<float (int)>& input, const std::vector<int>& notes = {},
                            std::vector<float>* right = nullptr)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        std::vector<float> out;

        for (int start = 0; start < total; start += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
                for (int channel = 0; channel < 2; ++channel)
                    buffer.setSample (channel, i, input (start + i));

            midi.clear();

            if (start == 0)
                for (auto note : notes)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0);

            resonator.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                out.push_back (buffer.getSample (0, i));

                if (right != nullptr)
                    right->push_back (buffer.getSample (1, i));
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
            // Una finestra di Hann: le frequenze vicine non si sporcano a vicenda
            const auto shape = 0.5 - 0.5 * std::cos (twoPi * (double) (i - a) / (double) (b - a));
            re += shape * samples[i] * std::cos (w * (double) i);
            im -= shape * samples[i] * std::sin (w * (double) i);
        }

        return (float) (20.0 * std::log10 (std::max (1.0e-12, 4.0 * std::sqrt (re * re + im * im) / (double) (b - a))));
    }

    // Un rumore bianco (sempre lo stesso)
    float noiseAt (int n)
    {
        static const std::vector<float> table = []
        {
            std::vector<float> values;
            juce::Random random (1234);

            for (int i = 0; i < (int) rate * 4; ++i)
                values.push_back (random.nextFloat() * 2.0f - 1.0f);

            return values;
        }();

        return table[(size_t) n % table.size()];
    }

    float impulse (int n) { return n == 0 ? 1.0f : 0.0f; }

    float hz (int note) { return 440.0f * std::pow (2.0f, (float) (note - 69) / 12.0f); }

    float peakOf (const std::vector<float>& samples)
    {
        auto peak = 0.0f;

        for (auto x : samples)
            peak = std::isfinite (x) ? std::max (peak, std::abs (x)) : 1000.0f;

        return peak;
    }
}

void runResonatorTests()
{
    std::cout << "\nResonator\n";

    {
        auto created = Effects::create ("resonator");
        check (dynamic_cast<ResonatorProcessor*> (created.get()) != nullptr && Effects::nameOf ("resonator") == "Resonator" && created->getLatencySamples() == 0
                   && created->acceptsMidi(),
               "Si crea, nessun ritardo, accetta le note");
    }

    {
        // Unison su A2 (220 Hz): un colpo fa suonare la nota, non le vicine
        auto resonator = makeResonator ({ { "chord", 0 }, { "root", 57.0f }, { "pluck", 0.0f }, { "bright", 1.0f } });
        const auto out = run (*resonator, 1.2, impulse);
        const auto note = levelAt (out, 220.0, 0.1, 1.1), beside = std::max (levelAt (out, 200.0, 0.1, 1.1), levelAt (out, 242.0, 0.1, 1.1));
        check (note - beside > 20.0f && resonator->getStringNote (0) == 57,
               "Strings: un colpo suona A2 (" + juce::String (note - beside, 1) + " dB sopra le frequenze vicine)");
    }

    {
        // Fifths su C2: C2, G2, C3, G3, D4
        auto resonator = makeResonator ({ { "root", 48.0f }, { "pluck", 0.0f } });
        const auto out = run (*resonator, 1.2, impulse);
        auto lowest = 1000.0f, highestOff = -1000.0f;

        for (auto note : { 48, 55, 60, 67, 74 })
            lowest = std::min (lowest, levelAt (out, hz (note), 0.1, 1.1));

        for (auto note : { 51, 58, 63, 70, 77 })
            highestOff = std::max (highestOff, levelAt (out, hz (note), 0.1, 1.1));

        check (lowest - highestOff > 10.0f, "Strings Fifths: suonano C2, G2, C3, G3 e D4 (la più debole " + juce::String (lowest - highestOff, 1)
                                                + " dB sopra le note che non ci sono)");
    }

    {
        // Decay 1 s: in mezzo secondo la corda scende di circa 30 dB
        auto resonator = makeResonator ({ { "chord", 0 }, { "root", 57.0f }, { "decay", 1.0f }, { "bright", 1.0f }, { "pluck", 0.0f } });
        const auto out = run (*resonator, 1.0, impulse);
        const auto drop = rmsDb (out, 0.05, 0.15) - rmsDb (out, 0.55, 0.65);
        check (drop > 22.0f && drop < 38.0f, "Strings: Decay 1 s, in mezzo secondo scende di " + juce::String (drop, 1) + " dB (circa 30)");
    }

    {
        // Le note da una traccia MIDI: una nota sola diventa la Root
        auto resonator = makeResonator ({ { "chord", 0 }, { "root", 48.0f }, { "pluck", 0.0f } });
        resonator->setNotesTrack (Sidechain::thisTrackNotes);
        const auto out = run (*resonator, 1.0, impulse, { 64 });
        const auto note = levelAt (out, hz (64), 0.1, 0.9), old = levelAt (out, hz (48), 0.1, 0.9);
        check (resonator->getStringNote (0) == 64 && resonator->isPlayingNotes() && note - old > 20.0f,
               "Strings: la nota suonata (E3) accorda le corde al posto di Root");
    }

    {
        // Più note tenute: ogni corda prende una nota
        auto resonator = makeResonator();
        resonator->setNotesTrack (Sidechain::thisTrackNotes);
        run (*resonator, 0.1, impulse, { 60, 64, 67 });
        check (resonator->getStringNote (0) == 60 && resonator->getStringNote (1) == 64 && resonator->getStringNote (2) == 67
                   && resonator->getStringNote (3) == 72 && resonator->getStringNote (4) == 76,
               "Strings: un accordo di tre note va sulle corde (e le ultime due un'ottava sopra)");
    }

    {
        // La catena passa al Resonator le note di un'altra traccia
        struct Notes final : public Sidechain::NotesSource
        {
            juce::MidiBuffer buffer;
            const juce::MidiBuffer* notesOf (int trackId) const override { return trackId == 3 ? &buffer : nullptr; }
        } notes;

        notes.buffer.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
        EffectChain chain;
        chain.prepare (rate, blockSize);
        auto* resonator = dynamic_cast<ResonatorProcessor*> (chain.add ("resonator")->processor.get());
        resonator->setNotesTrack (3);
        juce::AudioBuffer<float> buffer (2, blockSize);
        buffer.clear();
        juce::MidiBuffer noMidi;
        chain.process (buffer, noMidi, nullptr, &notes, nullptr);
        check (resonator->getStringNote (0) == 62, "Dalla catena: le note di un'altra traccia accordano le corde");
    }

    {
        // Body: una corda (String) su A2 suona 220 e 440 Hz, non 330
        auto resonator = makeResonator ({ { "mode", 1 }, { "object", 2 }, { "tune", 57.0f }, { "material", 1.0f }, { "hit", 0.3f } });
        const auto out = run (*resonator, 1.0, impulse);
        const auto first = levelAt (out, 220.0, 0.05, 0.9), second = levelAt (out, 440.0, 0.05, 0.9), between = levelAt (out, 330.0, 0.05, 0.9);
        check (first - between > 20.0f && second - between > 15.0f && resonator->getBodyNote() == 57, "Body String: i modi 220 e 440 Hz, niente in mezzo");
    }

    {
        // Body Beam su C3: il secondo modo è 2.756 volte il primo
        auto resonator = makeResonator ({ { "mode", 1 }, { "object", 0 }, { "tune", 60.0f }, { "material", 1.0f }, { "hit", 0.2f } });
        const auto out = run (*resonator, 1.0, impulse);
        const auto mode2 = levelAt (out, hz (60) * 2.7565, 0.05, 0.9), harmonic = levelAt (out, hz (60) * 2.0, 0.05, 0.9);
        check (mode2 - harmonic > 15.0f, "Body Beam: il secondo modo a 2.76 volte, non all'ottava (" + juce::String (mode2 - harmonic, 1) + " dB)");
    }

    {
        // Material: il metallo tiene gli acuti, il legno no
        const auto highAfter = [] (float material)
        {
            auto resonator = makeResonator ({ { "mode", 1 }, { "object", 2 }, { "tune", 57.0f }, { "material", material }, { "bodyDecay", 2.0f } });
            const auto out = run (*resonator, 0.8, impulse);
            return levelAt (out, 220.0 * 9.0, 0.3, 0.7);
        };

        const auto difference = highAfter (1.0f) - highAfter (0.0f);
        check (difference > 15.0f, "Body Material: dopo 0.3 s il metallo ha " + juce::String (difference, 1) + " dB di acuti in più del legno");
    }

    {
        // Spectral: il rumore va sulle note dell'accordo di Do (C, E, G), non sulle altre
        auto resonator = makeResonator ({ { "mode", 2 }, { "scale", 6 }, { "key", 0.0f }, { "focus", 1.0f }, { "blur", 0.0f }, { "shimmer", 0.0f } });
        const auto out = run (*resonator, 2.0, [] (int n) { return 0.3f * noiseAt (n); });
        auto on = 0.0f, off = 0.0f;

        for (auto note : { 72, 76, 79 })
            on += levelAt (out, hz (note), 1.0, 2.0) / 3.0f;

        for (auto note : { 74, 78, 81 })
            off += levelAt (out, hz (note), 1.0, 2.0) / 3.0f;

        check (on - off > 15.0f && resonator->isNoteAllowed (76) && ! resonator->isNoteAllowed (74),
               "Spectral: il rumore va su C, E, G (" + juce::String (on - off, 1) + " dB sopra D, F#, A)");
    }

    {
        // Spectral: le note di una traccia diventano la scala
        auto resonator = makeResonator ({ { "mode", 2 } });
        resonator->setNotesTrack (Sidechain::thisTrackNotes);
        run (*resonator, 0.1, [] (int n) { return 0.3f * noiseAt (n); }, { 62, 66 });
        check (resonator->isNoteAllowed (62 + 24) && resonator->isNoteAllowed (66 - 12) && ! resonator->isNoteAllowed (60),
               "Spectral: le note suonate (D, F#) in tutte le ottave");
    }

    {
        // Freeze: finito il suono le note restano; senza, scendono
        const auto tail = [] (bool frozen)
        {
            auto resonator = makeResonator ({ { "mode", 2 }, { "spectralDecay", 0.3f } });
            auto out = run (*resonator, 1.0, [] (int n) { return 0.3f * noiseAt (n); });

            if (frozen)
                set (*resonator, "freeze", 1.0f);

            const auto after = run (*resonator, 1.0, [] (int) { return 0.0f; });
            return rmsDb (after, 0.6, 0.9) - rmsDb (out, 0.6, 0.9);
        };

        const auto held = tail (true), let = tail (false);
        check (held > -3.0f && let < -30.0f, "Spectral Freeze: le note restano (" + juce::String (held, 1) + " dB), senza scendono ("
                                                + juce::String (let, 1) + " dB)");
    }

    {
        // Mix 0: il suono resta com'è
        auto resonator = makeResonator ({ { "mix", 0.0f } });
        const auto out = run (*resonator, 0.5, [] (int n) { return 0.5f * noiseAt (n); });
        auto worst = 0.0f;

        for (size_t n = 0; n < out.size(); ++n)
            worst = std::max (worst, std::abs (out[n] - 0.5f * noiseAt ((int) n)));

        check (worst < 1.0e-6f, "Mix 0: il suono passa uguale");
    }

    {
        // Una nota ferma proprio sulla corda, Decay 20 s: si piega, non supera 0 dB
        auto resonator = makeResonator ({ { "chord", 0 }, { "root", 57.0f }, { "decay", 20.0f }, { "pluck", 0.0f } });
        const auto out = run (*resonator, 3.0, [] (int n) { return 0.7f * (float) std::sin (twoPi * 220.0 * n / rate); });
        check (peakOf (out) <= 1.0f, "Una nota ferma sulla corda: il picco resta " + juce::String (juce::Decibels::gainToDecibels (peakOf (out)), 1) + " dB");
    }

    {
        // Tutti i punti di partenza: con il rumore il livello resta vicino a quello che entra, niente esplosioni
        auto worstLow = 100.0f, worstHigh = -100.0f, peak = 0.0f;
        juce::String quiet, loud;

        for (const auto& point : ResonatorProcessor::startingPoints())
        {
            ResonatorProcessor resonator;
            resonator.applyStartingPoint (point);
            set (resonator, "mix", 1.0f);
            resonator.prepareToPlay (rate, blockSize);
            std::vector<float> right;
            const auto out = run (resonator, 2.0, [] (int n) { return 0.25f * noiseAt (n); }, {}, &right);
            const auto change = 0.5f * (rmsDb (out, 0.5, 2.0) + rmsDb (right, 0.5, 2.0)) - juce::Decibels::gainToDecibels (0.25f / std::sqrt (3.0f));
            peak = std::max ({ peak, peakOf (out), peakOf (right) });

            if (change < worstLow) { worstLow = change; quiet = point.name; }
            if (change > worstHigh) { worstHigh = change; loud = point.name; }
        }

        check (worstLow > -12.0f && worstHigh < 3.0f && peak <= 1.0f,
               "I " + juce::String ((int) ResonatorProcessor::startingPoints().size()) + " punti di partenza: da " + juce::String (worstLow, 1) + " dB (" + quiet
                   + ") a " + juce::String (worstHigh, 1) + " dB (" + loud + "), picco " + juce::String (peak, 2));
    }

    {
        auto first = makeResonator ({ { "mode", 1 }, { "object", 3 }, { "tune", 40.0f } });
        first->setNotesTrack (9);
        juce::MemoryBlock state;
        first->getStateInformation (state);
        ResonatorProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) get (second, "mode") == 1 && (int) get (second, "object") == 3 && (int) get (second, "tune") == 40 && second.notesTrack() == 9,
               "Il brano ricorda il modo, l'oggetto, la nota e la traccia delle note");
    }
}
