#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "TimelineView.h"

// La corsia della struttura, sotto il righello della vista tracce: a sinistra STRUCTURE con lo stile (un clic lo
// cambia), a destra le parti del brano come blocchi colorati. Si trascina il centro di un blocco per spostarlo, un
// bordo per allungarlo o accorciarlo, sempre a battute intere; doppio clic: il loop su quella parte. Tasto destro su
// un blocco: rinominare, cambiare parte, colore, loop, ascoltare da lì, duplicare, eliminare; sulla corsia vuota:
// aggiungere una parte, riempire con un modello dello stile, nascondere. Un clic su un blocco apre i suoi appunti
// (un pannellino che si chiude cliccando fuori): le parti con gli appunti hanno il segno ✎.
class StructureLane final : public juce::Component,
                            public juce::TooltipClient
{
public:
    StructureLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse);

    static constexpr int laneHeight = 24;

    std::function<void()> onLayoutChanged;                           // aperta o chiusa: la vista si ridispone
    std::function<void (double startBeat, double endBeat)> onLoop;   // "Loop this section"
    std::function<void (const juce::String& title, const juce::String& current, std::function<void (juce::String)>)> askForName;
    std::function<double()> getPlayhead;                             // la linea di ascolto (negativa = nessuna)
    std::function<bool()> canEdit;                                   // durante la registrazione: solo guardare

    // Aprirla (la prima volta si sceglie lo stile, ed eventualmente un modello) o chiuderla
    void show();
    void hide();

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    juce::String getTooltip() override;

private:
    enum class Grip { none, move, start, end };

    SongStructure::Structure& structure() { return engine.structure; }
    const SongStructure::Structure& structure() const { return engine.structure; }

    float xForBar (int bar) const;
    int barAt (float x) const;          // la battuta (da 0) sotto x
    juce::Rectangle<float> blockOf (int index) const;
    std::pair<int, Grip> hit (juce::Point<float> position) const;
    bool editable() const { return canEdit == nullptr || canEdit(); }

    juce::PopupMenu styleMenu (bool firstTime);
    juce::PopupMenu partsMenu (std::function<void (const juce::String&)> chosen);
    void showStyleMenu (bool firstTime);
    void showLaneMenu (int bar);
    void showSectionMenu (int index);
    void loopSection (int index);
    void showNotes (int index); // il pannellino degli appunti della parte, attaccato al blocco
    void changed();

    AudioEngine& engine;
    const TimelineView& view;
    const int headerWidth;

    int selected = -1, hovered = -1;
    Grip hoveredGrip = Grip::none, dragGrip = Grip::none;
    int dragIndex = -1, dragStartBar = 0, dragEndBar = 0;
    float dragDownX = 0.0f;
    int clickTicket = 0; // un clic apre gli appunti solo se non diventa un doppio clic

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StructureLane)
};
