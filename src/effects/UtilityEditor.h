#pragma once

#include "FxLook.h"
#include "UtilityProcessor.h"

// Il pannello dell'Utility: a sinistra l'immagine dello stereo, violetta con la scia (ogni punto è il suono di un attimo: in verticale
// quello che sta al centro, di lato quello che è solo a sinistra o solo a destra; un suono mono è una riga dritta)
// con i livelli; a destra volume, pan, larghezza, bassi al centro, mono e fase.
class UtilityEditor final : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit UtilityEditor (UtilityProcessor& processorToShow);
    ~UtilityEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;

    UtilityProcessor& utility;
    FxLook::Knob volume, pan, width, bass;
    FxLook::Toggle mono, phaseLeft, phaseRight;
    juce::Rectangle<int> scopeArea, meterArea;
    juce::Image trail; // la scia dei punti, che sbiadisce

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UtilityEditor)
};
