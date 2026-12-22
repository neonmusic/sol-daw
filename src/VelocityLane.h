#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "MidiTrack.h"
#include "OpenClip.h"
#include "TimelineView.h"

// Striscia della velocity sotto il piano roll: una stanghetta per nota, alta quanto la
// forza della nota. Trascinando in su o in giù cambia la velocity (con più note
// selezionate cambiano tutte della stessa quantità).
class VelocityLane final : public juce::Component
{
public:
    VelocityLane (OpenClip& clipToEdit, const TimelineView& viewToFollow);

    std::function<void()> onNotesChanged; // per ridisegnare i colori delle note
    std::function<double()> getPlayhead;  // la posizione da indicare (negativa = nessuna)

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;

private:
    int noteIndexAt (float x) const;
    int yToVelocity (float y) const;
    juce::Rectangle<float> usableArea() const;

    OpenClip& clip;
    const TimelineView& view;

    NoteList dragOriginal;    // le note com'erano all'inizio del trascinamento
    int dragIndex = -1;       // la nota sotto il mouse all'inizio
    bool dragChanged = false; // il primo cambiamento apre un passo di annullamento

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VelocityLane)
};
