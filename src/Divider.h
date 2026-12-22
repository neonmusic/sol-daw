#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Barra tra due parti della finestra: trascinandola si sposta il confine.
// Orizzontale (su e giù) oppure verticale (destra e sinistra). Doppio clic: torna alla misura iniziale.
class Divider final : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    explicit Divider (bool isVertical = false);

    std::function<void()> onDragStarted;
    std::function<void (int distance)> onDragged; // quanto si è spostato il mouse dall'inizio (giù o a destra)
    std::function<void()> onDragEnded;
    std::function<void()> onDoubleClicked;

    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

private:
    const bool vertical;
    bool highlighted = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Divider)
};
