#pragma once

#include <functional>
#include "MidiTrack.h"

// Annulla/Ripeti per tutto il brano, in ordine: ogni passo ricorda i clip (e l'automazione) di una o più
// tracce com'erano prima di una modifica (più tracce: un clip spostato da una traccia
// all'altra). Solo thread della finestra.
class EditHistory
{
public:
    static constexpr size_t maxSteps = 100;

    // Come ritrovare una traccia dal suo numero (lo imposta il motore audio)
    std::function<MidiTrack* (int trackId)> findTrack;

    // Da chiamare subito prima di ogni modifica annullabile ai clip o alle note.
    // I cambi di sola selezione non la chiamano, quindi non occupano passi.
    void beginEdit (const MidiTrack& track);

    struct TrackClips
    {
        int trackId;
        ClipList clips;
        std::optional<AutomationList> automation; // anche l'automazione, se il passo la riguarda
    };

    // Un passo già fatto: i clip delle tracce toccate com'erano prima
    void addStep (std::vector<TrackClips> before);

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo();
    void redo();
    void clear();

    // Una traccia eliminata: i suoi passi non servono più
    void forgetTrack (int trackId);

private:
    using Step = std::vector<TrackClips>;

    void move (std::vector<Step>& from, std::vector<Step>& to);

    std::vector<Step> undoStack, redoStack;
};
