// Test del ponte verso Sol: i nomi delle note in tutte e due le direzioni, la descrizione del brano
// (tempo, tracce, strumenti, clip con le note, clip aperto, artista, riferimento) e le proposte di Sol
// (quelle buone diventano un clip, quelle storte si aggiustano o si scartano con un perché).

#include "../src/SolBridge.h"
#include "TestCheck.h"

namespace
{
    juce::var json (const char* text) { return juce::JSON::parse (text); }
}

void runSolBridgeTests()
{
    using SolBridge::noteName;
    using SolBridge::pitchOf;

    std::cout << "Sol: i nomi delle note\n";
    {
        check (noteName (60) == "C4" && noteName (61) == "C#4" && noteName (36) == "C2" && noteName (0) == "C-1",
               "60 = C4 (Do centrale), 36 = C2");
        check (pitchOf ("C4") == 60 && pitchOf ("c#4") == 61 && pitchOf ("Db4") == 61 && pitchOf ("A-1") == 9 && pitchOf ("60") == 60,
               "si leggono anche minuscole, bemolle, ottave negative e numeri");
        check (! pitchOf ("H4").has_value() && ! pitchOf ("C").has_value() && ! pitchOf ("C10").has_value() && ! pitchOf ("").has_value(),
               "nomi sbagliati o fuori dal MIDI: niente nota");

        auto roundTrip = true;

        for (int pitch = 0; pitch < 128; ++pitch)
            roundTrip = roundTrip && pitchOf (noteName (pitch)) == pitch;

        check (roundTrip, "ogni nota da 0 a 127 torna uguale dal suo nome");
    }

    std::cout << "Sol: la descrizione del brano\n";
    {
        AudioEngine engine;
        auto& track = engine.getTrack (0);
        track.midi.name = "Pad";

        Clip clip;
        clip.id = newClipId();
        clip.name = "Giro";
        clip.start = 4.0;
        clip.length = 8.0;
        clip.loopLength = 4.0;
        clip.notes = { { 57, 0.0, 2.0, 90 }, { 60, 0.0, 2.0, 80 }, { 64, 2.0, 1.5, 100 } };
        track.midi.setClips ({ clip });

        auto& drums = engine.addTrack();
        drums.midi.name = "Batteria";
        engine.setInstrument (drums.midi.getId(), AudioEngine::InstrumentKind::drum);

        SolBridge::Context context;
        context.artist = "Aphex Twin";
        context.openClipId = clip.id;
        const auto text = SolBridge::describe (engine, context);

        check (text.contains ("Tempo: 120 BPM") && text.contains ("C4 = middle C"), "tempo e come leggere le note");
        check (text.contains ("Reference artist chosen by Francesco: Aphex Twin"), "l'artista di riferimento");
        check (text.contains ("Track 1: \"Pad\" - Sol Synth 1") && text.contains ("Track 2: \"Batteria\" - Sol Drum"), "le tracce con il loro strumento");
        check (text.contains ("clip \"Giro\": from bar 2, 2 bars long; its content")
                   && text.contains ("a loop of 4 beats that repeats") && text.contains ("[open now"),
               "il clip: dove sta, quanto dura, il giro, se è aperto");
        check (text.contains ("    0 2 A3 90\n") && text.contains ("    2 1.5 E4 100\n"), "le note: inizio, durata, nome, velocity");
        check (text.contains ("C2 = Kick") && text.contains ("D2 = Snare"), "i pad della batteria con il loro suono");
        check (text.contains ("A minor") || text.contains ("C major"), "la tonalità stimata dalle note");
        check (text.contains ("Reference track: none") && text.contains ("hasn't played yet"),
               "senza riferimento e senza misure lo dice");
        check (! text.contains ("Aphex Twin\n\n\n"), "niente righe vuote di troppo");

        SolBridge::Listening listening;
        listening.referenceName = "brano.mp3";
        listening.reference = Analysis::Measures {};
        listening.reference->bpm = 127.96;
        listening.reference->key = Analysis::Key { 9, true, 0.2 };
        listening.reference->balance.valid = true;
        listening.reference->balance.bandsDb = { -8.0, -3.0, -9.0, -18.0, -30.0 };
        listening.referenceLufs = -8.2;
        context.listening = listening;
        const auto withReference = SolBridge::describe (engine, context);
        check (withReference.contains ("\"brano.mp3\"") && withReference.contains ("~128 BPM") && withReference.contains ("A minor")
                   && withReference.contains ("Sub -8, Lows -3, Mids -9, Presence -18, Air -30"),
               "il riferimento con le sue misure");
    }

    std::cout << "Sol: l'artista nel brano\n";
    {
        ProjectData project;
        project.solArtist = "Boards of Canada";
        const auto loaded = ProjectFile::fromXml (*ProjectFile::toXml (project));
        check (loaded.has_value() && loaded->solArtist == "Boards of Canada", "l'artista di riferimento si salva nel brano");

        AudioEngine engine;
        engine.applyProject (std::move (project));
        check (engine.solArtist == "Boards of Canada" && engine.captureProject().solArtist == "Boards of Canada",
               "aprendo il brano Sol ritrova l'artista");
    }

    std::cout << "Sol: il suono e l'ascolto delle proposte\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        check (SolBridge::soundFor (engine, AudioEngine::InstrumentKind::drum) == nullptr, "senza batteria nel brano: il kit di base");

        auto& drums = engine.addTrack();
        engine.setInstrument (drums.midi.getId(), AudioEngine::InstrumentKind::drum);
        const auto kit = SolBridge::soundFor (engine, AudioEngine::InstrumentKind::drum);
        check (kit != nullptr && drums.drum.setStateXml (*kit), "con una batteria nel brano: il kit di Francesco");

        Clip clip;
        clip.id = newClipId();
        clip.length = clip.loopLength = 4.0;
        clip.notes = { { 60, 0.0, 2.0, 120 } };
        engine.setSolPreview (AudioEngine::InstrumentKind::synth, nullptr, clip);
        check (engine.hasSolPreview() && engine.getNumTracks() == 2, "l'anteprima non è una traccia del brano");

        juce::AudioBuffer<float> buffer (2, 512);
        auto loud = 0.0f;
        engine.transport.play();

        for (int block = 0; block < 20; ++block)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
            loud = std::max (loud, buffer.getMagnitude (0, 0, 512));
        }

        check (loud > 0.01f, "con Ascolta la proposta suona");
        check (engine.captureProject().tracks.size() == 2, "e nel brano salvato non c'è");

        engine.clearSolPreview();
        engine.transport.stop();

        for (int block = 0; block < 40; ++block)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        engine.transport.play();
        auto after = 0.0f;

        for (int block = 0; block < 20; ++block)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
            after = std::max (after, buffer.getMagnitude (0, 0, 512));
        }

        check (! engine.hasSolPreview() && after < 1.0e-4f, "tolta l'anteprima, non suona più");
        check (SolBridge::instrumentName (AudioEngine::InstrumentKind::drum) == "Sol Drum", "i nomi degli strumenti");
    }

    std::cout << "Sol: le proposte\n";
    {
        juce::String error;
        const auto good = SolBridge::parseProposal (json (R"({
            "titolo": "Basso scuro", "strumento": "synth", "battuta_inizio": 3, "battute": 2,
            "note": [ { "nota": "A1", "inizio": 0, "durata": 1, "velocity": 110 },
                      { "nota": "C2", "inizio": 7.5, "durata": 4 },
                      { "nota": "E2", "inizio": 9, "durata": 1 },
                      { "nota": "G1", "inizio": 2, "durata": 0.5, "velocity": 300 } ]
        })"), error);

        check (good.has_value() && good->title == "Basso scuro" && good->startBar == 3 && good->bars == 2, "titolo, inizio e lunghezza");
        check (good.has_value() && good->notes.size() == 3, "la nota fuori dalle battute si lascia stare");
        check (good.has_value() && good->notes.size() == 3 && juce::exactlyEqual (good->notes[1].length, 0.5)
                   && good->notes[1].velocity == 100 && good->notes[2].velocity == 127,
               "la durata si taglia alla fine, la velocity mancante è 100, quella troppo alta 127");

        if (good.has_value())
        {
            const auto clip = SolBridge::clipOf (*good);
            check (juce::exactlyEqual (clip.start, 8.0) && juce::exactlyEqual (clip.length, 8.0) && juce::exactlyEqual (clip.loopLength, 8.0)
                       && clip.name == "Basso scuro" && clip.notes.size() == 3 && clip.id > 0,
               "diventa un clip dalla battuta 3, lungo 2 battute");
        }

        // I campi in inglese (quelli dello schema di adesso); sopra quelli italiani delle conversazioni di prima
        const auto english = SolBridge::parseProposal (json (R"({
            "title": "Dark bass", "instrument": "drum", "start_bar": 2, "bars": 1,
            "notes": [ { "pitch": "C2", "start": 0, "length": 1, "velocity": 90 } ]
        })"), error);
        check (english.has_value() && english->title == "Dark bass" && english->startBar == 2 && english->bars == 1
                   && english->instrument == AudioEngine::InstrumentKind::drum && english->notes.size() == 1 && english->notes[0].pitch == 36,
               "la proposta con i campi in inglese");

        const auto drums = SolBridge::parseProposal (json (R"({ "titolo": "Ritmo", "strumento": "drum", "battute": 1,
            "note": [ { "nota": "C2", "inizio": 0, "durata": 0.25 } ] })"), error);
        check (drums.has_value() && drums->instrument == AudioEngine::InstrumentKind::drum && drums->startBar == 1,
               "una proposta per Sol Drum, dalla battuta 1 se non dice altro");

        check (! SolBridge::parseProposal (json (R"({ "titolo": "x", "battute": 4, "note": [ { "nota": "H2", "inizio": 0, "durata": 1 } ] })"), error).has_value()
                   && error.contains ("H2"),
               "un nome di nota sbagliato: non vale, e si dice quale");
        check (! SolBridge::parseProposal (json (R"({ "titolo": "x", "battute": 4, "note": [] })"), error).has_value() && error.contains ("has no notes"),
               "senza note non vale");
        check (! SolBridge::parseProposal (json (R"({ "titolo": "x", "battute": 100, "note": [ { "nota": "C4", "inizio": 0, "durata": 1 } ] })"), error).has_value(),
               "troppe battute non vale");
        check (! SolBridge::parseProposal (json (R"({ "titolo": "x", "battute": 1, "note": [ { "nota": "C4", "inizio": 8, "durata": 1 } ] })"), error).has_value()
                   && error.contains ("no note falls"),
               "se tutte le note cadono fuori non vale");
        check (! SolBridge::parseProposal (json ("[1, 2]"), error).has_value(), "una cosa che non è una proposta non vale");

        const auto schema = SolBridge::proposalSchema();
        check (schema.isObject() && schema.getProperty ("required", {}).size() == 4
                   && schema.getProperty ("properties", {}).getProperty ("notes", {}).isObject(),
               "lo schema per Sol si legge");
    }
}
