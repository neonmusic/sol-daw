#pragma once

#include "EditHistory.h"

// Il clip aperto nel piano roll: quale traccia, quale clip. Il piano roll legge e
// modifica le sue note da qui; Annulla/Ripeti valgono per tutto il brano.
// Se il clip non esiste più (cancellato, oppure tolto da un Annulla) è come chiuso.
class OpenClip
{
public:
    explicit OpenClip (EditHistory& historyToUse);

    void open (int trackId, int clipId);
    void close();

    MidiTrack* getTrack() const;
    const Clip* getClip() const;
    bool isOpen() const { return getClip() != nullptr; }
    int getClipId() const { return clipId; }

    // Le note nel tempo del clip; vuote se non c'è un clip aperto
    const NoteList& getNotes() const;
    void setNotes (NoteList notes);
    void beginEdit(); // prima di ogni modifica annullabile

    // Cambia la lunghezza del giro (vedi ClipEditing::setLoopLength)
    void setLoopLength (double loopLength);

    // Il clip si apre nel Tracker invece che nel piano roll (non è una modifica annullabile)
    void setShowInTracker (bool shouldShowInTracker);

    // Muto o solo di una colonna del Tracker: acceso/spento (non è una modifica annullabile).
    // Le note restano fissate nelle colonne dove si vedono con questo passo.
    void toggleColumn (int column, bool solo, double step);

    bool canUndo() const { return history.canUndo(); }
    bool canRedo() const { return history.canRedo(); }
    void undo();
    void redo();

    std::function<void()> onNotesChanged; // per ridisegnare le altre viste

private:
    EditHistory& history;
    int trackId = -1;
    int clipId = -1;
};
