#pragma once

#include "MidiTrack.h"

// Operazioni sulle note selezionate, separate dalla grafica così si possono testare.
// Un passo di griglia uguale a 0 significa "griglia libera".
namespace NoteEditing
{
    bool hasSelection (const NoteList& notes);
    void selectAll (NoteList& notes, bool shouldBeSelected);
    void removeSelected (NoteList& notes);

    // Spostano tutta la selezione insieme; se una nota uscirebbe dai limiti
    // (sotto il battito 0, fuori da 0-127) lo spostamento viene ridotto per tutte.
    void shiftSelected (NoteList& notes, double beats);
    void transposeSelected (NoteList& notes, int semitones);

    // Copia la selezione con gli inizi relativi alla prima nota
    NoteList copySelected (const NoteList& notes);

    // Incolla a partire da atBeat; le note incollate restano selezionate, le altre no
    void paste (NoteList& notes, const NoteList& clipboard, double atBeat);

    // Ripete la selezione subito dopo sé stessa (lunghezza arrotondata alla griglia)
    void duplicateSelected (NoteList& notes, double gridStep);

    // Porta l'inizio delle note selezionate sulla griglia più vicina
    void quantizeSelected (NoteList& notes, double gridStep);
}
