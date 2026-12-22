// Test della registrazione: NoteRecorder da solo, poi il motore audio con una tastiera simulata.

#include <juce_events/juce_events.h>
#include "../src/AudioEngine.h"
#include "../src/NoteRecorder.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr long long samplesPerBeat = 24000; // a 120 BPM
    constexpr long long countIn = (long long) AudioEngine::countInBeats * samplesPerBeat;

    struct KeyEvent { long long sample; juce::MidiMessage message; };

    KeyEvent keyDown (long long sample, int pitch) { return { sample, juce::MidiMessage::noteOn (1, pitch, (juce::uint8) 90) }; }
    KeyEvent keyUp (long long sample, int pitch)   { return { sample, juce::MidiMessage::noteOff (1, pitch) }; }

    // Fa suonare il motore blocco per blocco, come la scheda audio, con i tasti al campione giusto.
    // Dopo ogni blocco fa quello che fa la finestra 30 volte al secondo.
    struct Player
    {
        Player (AudioEngine& engineToPlay, std::vector<KeyEvent> keysToPlay)
            : engine (engineToPlay), keys (std::move (keysToPlay)) {}

        AudioEngine& engine;
        std::vector<KeyEvent> keys;
        long long now = 0;
        bool heardSound = false;
        juce::AudioBuffer<float> buffer { 2, blockSize };
        juce::MidiBuffer midi;

        void runUntil (long long sample)
        {
            while (now < sample)
            {
                midi.clear();

                for (const auto& key : keys)
                    if (key.sample >= now && key.sample < now + blockSize)
                        midi.addEvent (key.message, (int) (key.sample - now));

                engine.renderBlock (juce::AudioSourceChannelInfo (buffer), midi);
                engine.updateRecording();
                heardSound = heardSound || buffer.getMagnitude (0, 0, blockSize) > 0.0f;
                now += blockSize;
            }
        }
    };

    // Le note della prima traccia come si sentono: sulla timeline, fuori dai clip
    NoteList trackNotes (AudioEngine& engine)
    {
        return MidiTrack::notesOnTimeline (engine.getTrack (0).midi.getClips());
    }

    const MidiNote* findNote (const NoteList& notes, int pitch)
    {
        for (const auto& note : notes)
            if (note.pitch == pitch)
                return &note;

        return nullptr;
    }

    bool near (double a, double b, double tolerance = 1.0e-6) { return std::abs (a - b) <= tolerance; }

    void prepare (AudioEngine& engine, bool loop, double loopBeats = 16.0)
    {
        engine.prepareToPlay (blockSize, sampleRate);
        engine.transport.setBpm (120.0);
        engine.transport.setLoop (loop, loopBeats);
        engine.metronome.setEnabled (false);
    }

    //==============================================================================

    void testRecorderPedal()
    {
        std::cout << "Registrazione: pedale del sustain\n";

        NoteRecorder recorder;
        recorder.start ({}, 0.0);
        recorder.noteOn (60, 100, 0.0);
        recorder.sustainPedal (true, 0.5);
        recorder.noteOff (60, 1.0);
        recorder.sustainPedal (false, 2.0);

        recorder.noteOn (62, 100, 3.0);
        recorder.sustainPedal (true, 3.1);
        recorder.noteOff (62, 3.5);
        recorder.noteOn (62, 100, 4.0);
        recorder.noteOff (62, 4.5);

        recorder.noteOn (64, 100, 7.0);
        recorder.noteOff (64, 7.0);

        const auto notes = recorder.finish (6.0);
        const auto* held = findNote (notes, 60);
        check (held != nullptr && near (held->length, 2.0), "il pedale allunga la nota finche' lo alzi");

        int count62 = 0;
        auto ok62 = true;

        for (const auto& note : notes)
        {
            if (note.pitch == 62)
            {
                ++count62;
                ok62 = ok62 && (near (note.start, 3.0) ? near (note.length, 1.0) : near (note.start, 4.0) && near (note.length, 2.0));
            }
        }

        check (count62 == 2 && ok62, "ripetendo una nota col pedale la precedente si chiude");

        const auto* tiny = findNote (notes, 64);
        check (tiny != nullptr && near (tiny->length, NoteRecorder::minimumLength), "una nota brevissima ha comunque una durata minima");

        // Loop dalla battuta 3 alla 5 (battiti 8-16): il tempo continuo torna dentro il loop
        NoteRecorder looped;
        looped.start ({}, 8.0, 16.0);
        looped.noteOn (60, 100, 9.0);   // primo giro
        looped.noteOff (60, 10.0);
        looped.noteOn (62, 100, 18.0);  // secondo giro: battito 10
        looped.noteOff (62, 30.0);      // tenuta oltre la fine: si ferma a 16
        const auto loopedNotes = looped.finish (32.0);
        const auto* first = findNote (loopedNotes, 60);
        const auto* second = findNote (loopedNotes, 62);
        check (first != nullptr && near (first->start, 9.0) && second != nullptr && near (second->start, 10.0) && near (second->end(), 16.0),
               "con il loop che non parte da 1 le note tornano dentro il loop");
    }

    void testCountIn()
    {
        std::cout << "Registrazione: conteggio di 2 battute\n";

        AudioEngine engine;
        prepare (engine, false);

        Player player { engine, {
            keyDown (100000, 64), keyUp (110000, 64),                               // durante il conteggio
            keyDown (countIn - 2400, 62), keyUp (countIn + 12000, 62),              // appena prima dell'inizio
            keyDown (countIn + samplesPerBeat, 60), keyUp (countIn + 36000, 60),    // battito 1 - 1,5
            keyDown (countIn + 2 * samplesPerBeat, 65)                              // tenuta fino allo Stop
        } };

        engine.startRecording (true);
        player.runUntil (blockSize);
        check (player.heardSound, "durante il conteggio il metronomo suona anche se e' spento");

        player.runUntil (countIn + 30000);
        check (findNote (trackNotes (engine), 60) != nullptr, "le note compaiono mentre suoni");

        player.runUntil (516 * blockSize); // fino al battito 3,008
        engine.stopRecording();
        engine.transport.stop();

        const auto notes = trackNotes (engine);
        const auto* early = findNote (notes, 62);
        const auto* onBeat = findNote (notes, 60);
        const auto* held = findNote (notes, 65);

        check (notes.size() == 3 && findNote (notes, 64) == nullptr, "le note suonate durante il conteggio non vengono registrate");
        check (early != nullptr && near (early->start, 0.0) && near (early->length, 0.5, 1.0e-3),
               "una nota suonata un attimo prima dell'inizio va all'inizio");
        check (onBeat != nullptr && near (onBeat->start, 1.0) && near (onBeat->length, 0.5),
               "una nota suonata sul battito 1 finisce sul battito 1");
        check (held != nullptr && near (held->start, 2.0) && near (held->length, 1.008, 0.001),
               "una nota ancora premuta si chiude allo Stop");
        check (std::all_of (notes.begin(), notes.end(), [] (const MidiNote& n) { return n.selected; }),
               "le note registrate restano selezionate");

        const auto& clips = engine.getTrack (0).midi.getClips();
        check (clips.size() == 1 && juce::exactlyEqual (clips[0].start, 0.0) && juce::exactlyEqual (clips[0].length, 4.0),
               "le note registrate fuori dai clip finiscono in un clip nuovo, a battute intere");

        engine.history.undo();
        check (engine.getTrack (0).midi.getClips().empty(), "un solo Annulla toglie tutta la registrazione, clip compreso");
    }

    void testLoopOverdub()
    {
        std::cout << "Registrazione: a strati nel loop\n";

        AudioEngine engine;
        prepare (engine, true, 4.0);
        Clip drawn; // un clip di una battuta, gia' disegnato: il loop ci registra dentro
        drawn.id = newClipId();
        drawn.notes = { { 50, 0.0, 1.0, 100, true } };
        engine.getTrack (0).midi.setClips ({ drawn });

        Player player { engine, {
            keyDown (samplesPerBeat, 60), keyUp (36000, 60),           // primo giro, battito 1
            keyDown (84000, 72), keyUp (108000, 72),                   // dal battito 3,5 oltre la fine del loop
            keyDown (5 * samplesPerBeat, 67), keyUp (126000, 67)       // secondo giro, battito 5 = 1
        } };

        engine.startRecording (false);
        player.runUntil (313 * blockSize);
        engine.stopRecording();
        engine.transport.stop();

        const auto notes = trackNotes (engine);
        const auto* existing = findNote (notes, 50);
        const auto* secondPass = findNote (notes, 67);
        const auto* acrossEnd = findNote (notes, 72);

        check (notes.size() == 4 && existing != nullptr && ! existing->selected,
               "le note di prima restano, non selezionate");
        // Il loop riparte con l'errore di un campione: va bene un margine di mezzo millisecondo
        check (secondPass != nullptr && near (secondPass->start, 1.0, 1.0e-3) && near (secondPass->length, 0.25),
               "al secondo giro la nota si aggiunge dentro il loop");
        check (acrossEnd != nullptr && near (acrossEnd->start, 3.5) && near (acrossEnd->length, 0.5),
               "una nota tenuta oltre la fine del loop si ferma alla fine");
    }

    void testLatencyAndPunchIn()
    {
        std::cout << "Registrazione: ritardo della scheda e partenza mentre suona\n";

        {
            AudioEngine engine;
            prepare (engine, false);
            engine.setRecordingLatency (2400); // 0,1 battiti

            Player player { engine, { keyDown (samplesPerBeat, 60), keyUp (36000, 60) } };
            engine.startRecording (false);
            player.runUntil (48000);
            engine.stopRecording();

            const auto notes = trackNotes (engine);
            const auto* note = findNote (notes, 60);
            check (note != nullptr && near (note->start, 0.9) && near (note->length, 0.5),
                   "il ritardo della scheda audio viene tolto");
        }

        {
            AudioEngine engine;
            prepare (engine, false);
            engine.transport.play();

            Player player { engine, { keyDown (3 * samplesPerBeat, 60), keyUp (84000, 60) } };
            player.runUntil (96 * blockSize); // battito 2,048

            engine.startRecording (true);
            engine.previewNote (engine.getTrack (0).midi.getId(), 70, true);
            engine.previewNote (engine.getTrack (0).midi.getId(), 70, false);
            player.runUntil (200 * blockSize);
            engine.stopRecording();

            const auto notes = trackNotes (engine);
            const auto* note = findNote (notes, 60);
            check (note != nullptr && near (note->start, 3.0), "mentre suona, la registrazione parte subito senza conteggio");
            check (findNote (notes, 70) == nullptr, "le note di prova del piano roll non vengono registrate");
        }
    }
}

void runRecordingTests()
{
    // Sol Synth 1 usa un timer: serve il gestore dei messaggi, anche senza finestra
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    testRecorderPedal();
    testCountIn();
    testLoopOverdub();
    testLatencyAndPunchIn();
}
