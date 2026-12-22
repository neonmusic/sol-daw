// Test dei preset del Sol Synth (salva, elenca, ricarica) e dei file MIDI che diventano clip.
// I file vanno in una cartella temporanea, cancellata alla fine.

#include "../src/MidiImport.h"
#include "../src/MidiExport.h"
#include "../src/SynthPresets.h"
#include "../src/synth/SolSynthProcessor.h"
#include "TestCheck.h"

namespace
{
    bool near (double a, double b)
    {
        return std::abs (a - b) < 1.0e-9;
    }

    float attackOf (SolSynthProcessor& synth)
    {
        return synth.parameters.getParameter ("attack")->getValue();
    }

    void addNote (juce::MidiMessageSequence& sequence, int pitch, int velocity, double startTick, double endTick)
    {
        sequence.addEvent (juce::MidiMessage::noteOn (1, pitch, (juce::uint8) velocity), startTick);
        sequence.addEvent (juce::MidiMessage::noteOff (1, pitch), endTick);
    }
}

void runPresetMidiTests()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("SolDawPreset", "", false);

    std::cout << "Preset del Sol Synth\n";
    {
        SolSynthProcessor synth;
        synth.parameters.getParameter ("attack")->setValueNotifyingHost (0.8f);
        const auto savedAttack = attackOf (synth);

        const auto file = SynthPresets::fileFor (folder, "Basso: acido/1");
        check (file.getFileName() == "Basso acido1.solpreset", "il nome del preset diventa un nome di file valido");

        const auto state = synth.parameters.copyState().createXml();
        check (state != nullptr && SynthPresets::save (file, *state), "il preset viene salvato (e la cartella creata)");

        SynthPresets::save (SynthPresets::fileFor (folder, "Archi 10"), *state);
        SynthPresets::save (SynthPresets::fileFor (folder, "Archi 2"), *state);
        folder.getChildFile ("appunti.txt").replaceWithText ("prova");

        juce::StringArray names;

        for (const auto& preset : SynthPresets::list (folder))
            names.add (preset.getFileNameWithoutExtension());

        check (names.joinIntoString ("|") == "Archi 2|Archi 10|Basso acido1", "i preset sono in ordine di nome, solo i .solpreset");

        synth.parameters.getParameter ("attack")->setValueNotifyingHost (0.1f);
        const auto loaded = SynthPresets::load (file);
        check (loaded != nullptr && SynthPresets::apply (synth.parameters, *loaded)
                 && std::abs (attackOf (synth) - savedAttack) < 1.0e-4f,
               "caricando il preset il synth torna com'era");

        check (SynthPresets::load (folder.getChildFile ("appunti.txt")) == nullptr, "un file che non è un preset viene rifiutato");
        check (! SynthPresets::apply (synth.parameters, juce::XmlElement ("AltroSynth")), "lo stato di un altro strumento viene rifiutato");

        // Le raccolte: le sottocartelle con dei preset (non quelle con altro, come Sounds di Sol Drum)
        SynthPresets::save (SynthPresets::fileFor (folder.getChildFile ("Techno"), "Kit 2"), *state);
        SynthPresets::save (SynthPresets::fileFor (folder.getChildFile ("House"), "Kit 1"), *state);
        folder.getChildFile ("Sounds").createDirectory();
        folder.getChildFile ("Sounds").getChildFile ("kick.soldrumsound").replaceWithText ("prova");
        const auto collections = SynthPresets::collections (folder);
        check (collections.size() == 2 && collections[0].getFileName() == "House" && collections[1].getFileName() == "Techno"
                   && SynthPresets::list (folder).size() == 3,
               "le raccolte di preset: le sottocartelle con dei preset, in ordine; i preset sopra restano a parte");
    }

    std::cout << "File MIDI in un clip\n";
    {
        juce::MidiFile midiFile;
        midiFile.setTicksPerQuarterNote (480);

        juce::MidiMessageSequence drums, bass;
        addNote (drums, 36, 120, 0.0, 240.0);     // battito 0, mezzo battito
        addNote (drums, 38, 90, 960.0, 1200.0);   // battito 2
        addNote (bass, 40, 100, 480.0, 2400.0);   // battito 1, fino al 5
        midiFile.addTrack (drums);
        midiFile.addTrack (bass);

        const auto notes = MidiImport::notesFrom (midiFile);
        check (notes.size() == 3 && notes[0].pitch == 36 && near (notes[0].length, 0.5) && notes[0].velocity == 120
                 && notes[1].pitch == 40 && near (notes[1].start, 1.0) && near (notes[1].end(), 5.0)
                 && notes[2].pitch == 38 && near (notes[2].start, 2.0),
               "le note di tutte le tracce del file, in battiti e in ordine di tempo");

        const auto clip = MidiImport::makeClip (notes, "Groove", 8.0);
        check (clip.name == "Groove" && near (clip.start, 8.0) && near (clip.length, 8.0) && near (clip.loopLength, 8.0)
                 && clip.notes.size() == 3,
               "il clip dura battute intere: una nota che finisce al battito 5 fa 2 battute");

        check (near (MidiImport::makeClip ({}, "Vuoto", 0.0).length, 4.0), "un clip senza note dura una battuta");

        folder.createDirectory();
        const auto file = folder.getChildFile ("groove.mid");
        {
            juce::FileOutputStream stream (file);
            midiFile.writeTo (stream);
        }

        const auto read = MidiImport::readNotes (file);
        check (read.has_value() && read->size() == 3, "il file MIDI scritto su disco si rilegge");
        check (! MidiImport::readNotes (folder.getChildFile ("appunti.txt")).has_value(), "un file che non è MIDI viene rifiutato");

        // Il tempo scritto nel file: per chiedere se portare il brano a quel tempo
        check (! MidiImport::readTempo (file).has_value(), "un file senza tempo non dice il tempo");

        juce::MidiMessageSequence tempo;
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60.0e6 / 166.0)), 0.0);
        midiFile.addTrack (tempo);
        const auto fast = folder.getChildFile ("veloce.mid");
        {
            juce::FileOutputStream stream (fast);
            midiFile.writeTo (stream);
        }

        const auto bpm = MidiImport::readTempo (fast);
        check (bpm.has_value() && std::abs (*bpm - 166.0) < 0.01, "il tempo scritto nel file (166 BPM)");
    }

    std::cout << "File MIDI con i cambi di tempo (Export MIDI e Import)\n";
    {
        // 120 fino al battito 8, poi salta a 140 e scende in rampa fino a 100 al battito 16
        const TempoMap song ({ { 0.0, 120.0, false }, { 8.0, 140.0, false }, { 16.0, 100.0, true } });
        const MidiExport::Part part { "Lead", { { 60, 0.0, 1.0, 100 }, { 62, 4.0, 1.0, 90 }, { 64, 12.0, 1.0, 80 }, { 65, 20.0, 1.0, 70 } }, 1 };
        const auto exported = MidiExport::make ({ part }, song, 0.0, 24.0);
        folder.createDirectory();
        const auto file = folder.getChildFile ("tempo.mid");
        check (MidiExport::write (exported, file) && exported.getNumTracks() == 2, "Export MIDI: il file con la traccia del tempo e la parte");

        const auto notes = MidiImport::readNotes (file);
        check (notes.has_value() && notes->size() == 4 && near ((*notes)[2].start, 12.0) && (*notes)[2].velocity == 80 && near ((*notes)[3].end(), 21.0),
               "le note tornano negli stessi battiti, con la loro forza");

        const auto changes = MidiImport::readTempoChanges (file);
        const TempoMap back (changes);
        auto worst = 0.0;

        for (const auto beat : { 4.0, 8.0, 10.0, 12.0, 16.0, 20.0 })
            worst = std::max (worst, std::abs (back.secondsAt (beat) - song.secondsAt (beat)));

        check (changes.size() == 3 && ! changes[1].ramp && near (changes[1].beat, 8.0) && std::abs (changes[1].bpm - 140.0) < 0.1
                   && changes[2].ramp && near (changes[2].beat, 16.0) && std::abs (changes[2].bpm - 100.0) < 0.1
                   && worst < 0.001,
               "i cambi di tempo tornano: il salto resta un salto, gli scalini della rampa tornano una rampa (al massimo "
                   + juce::String (worst * 1000.0, 2) + " ms di differenza)");

        const auto clipFile = MidiExport::make ({ part }, song, 4.0, 13.0);
        const auto clipNotes = MidiImport::notesFrom (clipFile);
        check (clipNotes.size() == 2 && near (clipNotes[0].start, 0.0) && near (clipNotes[1].start, 8.0)
                   && std::abs (*MidiImport::tempoOf (clipFile) - 120.0) < 0.01,
               "un clip solo: dal suo inizio, con il tempo che c'è lì");

        const auto placed = MidiImport::placedTempo (TempoMap (120.0), { { 0.0, 90.0, false }, { 4.0, 100.0, true } }, 8.0);
        const auto& points = placed.getPoints();
        check (points.size() == 3 && near (points[0].bpm, 120.0) && near (points[1].beat, 8.0) && near (points[1].bpm, 90.0) && ! points[1].ramp
                   && near (points[2].beat, 12.0) && points[2].ramp,
               "i cambi del file messi nel brano dal battito dove lo lasci; prima il tempo resta com'era");
    }

    folder.deleteRecursively();
}
