// Test delle operazioni sulle note (selezione, copia/incolla, duplica, trasponi,
// quantizza) e di Annulla/Ripeti della traccia.

#include "../src/EditHistory.h"
#include "../src/NoteEditing.h"
#include "TestCheck.h"

namespace
{
    MidiNote note (int pitch, double start, double length, bool selected)
    {
        MidiNote n;
        n.pitch = pitch;
        n.start = start;
        n.length = length;
        n.selected = selected;
        return n;
    }

    int countSelected (const NoteList& notes)
    {
        return (int) std::count_if (notes.begin(), notes.end(), [] (const MidiNote& n) { return n.selected; });
    }
}

void runNoteEditingTests()
{
    std::cout << "Modifica note: spostare e trasporre\n";
    {
        NoteList notes { note (60, 1.0, 1.0, true), note (64, 2.0, 1.0, true), note (67, 0.0, 1.0, false) };

        NoteEditing::shiftSelected (notes, -5.0);
        check (juce::exactlyEqual (notes[0].start, 0.0) && juce::exactlyEqual (notes[1].start, 1.0)
                 && juce::exactlyEqual (notes[2].start, 0.0),
               "spostando troppo a sinistra la selezione si ferma al battito 0 senza deformarsi");

        NoteEditing::transposeSelected (notes, 100);
        check (notes[0].pitch == 123 && notes[1].pitch == 127 && notes[2].pitch == 67,
               "trasponendo troppo in alto la selezione si ferma a 127 tenendo l'intervallo");
    }

    std::cout << "Modifica note: copia, incolla, duplica\n";
    {
        NoteList notes { note (60, 4.0, 0.5, true), note (62, 5.0, 0.5, true), note (64, 0.0, 1.0, false) };

        const auto clipboard = NoteEditing::copySelected (notes);
        check (clipboard.size() == 2 && juce::exactlyEqual (clipboard[0].start, 0.0)
                 && juce::exactlyEqual (clipboard[1].start, 1.0),
               "la copia tiene le distanze tra le note, a partire da 0");

        NoteEditing::paste (notes, clipboard, 8.0);
        check (notes.size() == 5 && juce::exactlyEqual (notes[3].start, 8.0) && juce::exactlyEqual (notes[4].start, 9.0),
               "incolla al battito 8");
        check (countSelected (notes) == 2 && notes[3].selected && notes[4].selected,
               "dopo Incolla sono selezionate solo le note incollate");

        NoteEditing::duplicateSelected (notes, 1.0);
        check (notes.size() == 7 && juce::exactlyEqual (notes[5].start, 10.0) && juce::exactlyEqual (notes[6].start, 11.0),
               "Duplica mette la copia subito dopo (2 battiti di selezione)");

        NoteList single { note (60, 0.0, 0.25, true) };
        NoteEditing::duplicateSelected (single, 1.0);
        check (single.size() == 2 && juce::exactlyEqual (single[1].start, 1.0),
               "Duplica arrotonda la lunghezza alla griglia (1/16 con griglia 1/4 -> 1 battito)");
    }

    std::cout << "Modifica note: cancella e quantizza\n";
    {
        NoteList notes { note (60, 0.1, 1.0, true), note (62, 1.9, 1.0, true), note (64, 3.3, 1.0, false) };

        NoteEditing::quantizeSelected (notes, 0.5);
        check (juce::exactlyEqual (notes[0].start, 0.0) && juce::exactlyEqual (notes[1].start, 2.0)
                 && juce::exactlyEqual (notes[2].start, 3.3),
               "Quantizza sposta solo le note selezionate sulla griglia piu' vicina");

        NoteEditing::removeSelected (notes);
        check (notes.size() == 1 && notes[0].pitch == 64, "Cancella toglie solo le note selezionate");
    }

    std::cout << "Annulla e Ripeti\n";
    {
        MidiTrack track (1);
        EditHistory history;
        history.findTrack = [&track] (int id) { return id == 1 ? &track : nullptr; };

        // La traccia con un clip che contiene queste note
        auto setNotes = [&track] (NoteList notes)
        {
            Clip clip;
            clip.id = 7;
            clip.notes = std::move (notes);
            track.setClips ({ clip });
        };

        auto noteCount = [&track] { return track.getClips().empty() ? 0 : (int) track.getClips()[0].notes.size(); };

        check (! history.canUndo(), "all'inizio non c'e' niente da annullare");

        history.beginEdit (track);
        setNotes ({ note (60, 0.0, 1.0, false) });
        history.beginEdit (track);
        setNotes ({ note (60, 0.0, 1.0, false), note (64, 1.0, 1.0, false) });

        history.undo();
        check (noteCount() == 1, "Annulla torna a 1 nota");
        check (track.getSnapshot()->size() == 1, "anche il thread audio vede 1 nota");

        history.undo();
        check (track.getClips().empty() && ! history.canUndo(), "secondo Annulla: traccia vuota");

        history.redo();
        history.redo();
        check (noteCount() == 2 && ! history.canRedo(), "due Ripeti: di nuovo 2 note");

        history.undo();
        history.beginEdit (track);
        setNotes ({});
        check (! history.canRedo(), "una modifica nuova cancella i passi da ripetere");

        for (int i = 0; i < 150; ++i)
        {
            history.beginEdit (track);
            setNotes ({ note (60, (double) i, 1.0, false) });
        }

        auto steps = 0;

        while (history.canUndo())
        {
            history.undo();
            ++steps;
        }

        check (steps == (int) EditHistory::maxSteps, "si possono annullare al massimo 100 passi");

        // Un passo che tocca due tracce (un clip spostato dall'una all'altra) si annulla in una volta
        MidiTrack other (2);
        history.findTrack = [&track, &other] (int id) { return id == 1 ? &track : id == 2 ? &other : nullptr; };
        setNotes ({ note (60, 0.0, 1.0, false) });
        history.addStep ({ { 1, track.getClips(), std::nullopt }, { 2, other.getClips(), std::nullopt } });
        auto moved = track.getClips();
        track.setClips ({});
        other.setClips (moved);
        history.undo();
        check (track.getClips().size() == 1 && other.getClips().empty(), "un clip spostato tra due tracce torna indietro con un Annulla");

        history.beginEdit (track);
        history.forgetTrack (1);
        history.forgetTrack (2);
        check (! history.canUndo() && ! history.canRedo(), "eliminata una traccia, i suoi passi spariscono");
    }
}
