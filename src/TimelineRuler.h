#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "TimelineView.h"
#include "Transport.h"

// Righello delle battute: numeri, una zona colorata (il loop, oppure il tratto del clip)
// e triangolo arancione che indica dove incollare a trasporto fermo (si sposta cliccando).
// Le battute sono numerate dalla posizione 0 della vista: nella vista tracce è l'inizio
// del brano, nel piano roll l'inizio del clip.
class TimelineRuler final : public juce::Component,
                            public juce::SettableTooltipClient
{
public:
    TimelineRuler (const TimelineView& viewToFollow, const Transport& transportToFollow);

    double getMarker() const { return marker; }
    void setMarker (double beat);
    void setMarkerVisible (bool shouldBeVisible) { markerVisible = shouldBeVisible; repaint(); }

    std::function<juce::Range<double>()> getRegion; // la zona colorata (vuota = nessuna)
    std::function<double()> getPlayhead;            // la posizione da indicare (negativa = nessuna)
    std::function<double()> getCue;                 // da dove parte Play: un triangolino violetto (se impostata)

    // Se impostata e non vuota: il timecode di quel battito, scritto piccolo accanto al numero della battuta (dove c'è posto)
    std::function<juce::String (double beat)> timecodeAt;

    // Se impostata, un clic sul righello dice dove (in battiti): la linea di ascolto va lì; popup: tasto destro
    std::function<void (double beat, bool popup, bool shift)> onClicked;

    // Se impostate, la fine (e l'inizio) della zona colorata si trascinano col mouse
    std::function<void()> onRegionEndDragStarted;
    std::function<void (double beat)> onRegionEndDragged;
    std::function<void (double beat)> onRegionStartDragged;

    // Se impostata, trascinando sul righello (non sui bordi): su e giù lo zoom (giù più vicino, su più lontano),
    // destra e sinistra si scorre, come in Ableton. I pixel mossi dall'ultima volta e dove è stato preso il righello
    std::function<void (float down, float right, float anchorX)> onDragView;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;

    // La linea bianca della posizione, uguale in tutte le parti della linea del tempo
    static void paintPlayhead (juce::Graphics& g, const TimelineView& view, double position,
                               juce::Rectangle<int> area);

private:
    const TimelineView& view;
    const Transport& transport;
    enum class Edge { none, start, end };
    Edge edgeNear (float x) const; // il bordo della zona colorata sotto il mouse, se si può trascinare

    double marker = 0.0;
    juce::Point<float> lastDrag;
    float dragAnchor = 0.0f;
    bool markerVisible = true;
    Edge draggingEdge = Edge::none;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimelineRuler)
};
