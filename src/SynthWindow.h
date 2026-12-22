#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "ZoomHost.h"

// Finestra a parte con il pannello del synth di una traccia: si sposta e si chiude con la X.
// Resta sopra le altre finestre, così non si perde dietro Sol DAW.
class SynthWindow final : public juce::DocumentWindow
{
public:
    SynthWindow (const juce::String& trackName, juce::AudioProcessor& synth, juce::Component& placeNear);
    ~SynthWindow() override;

    std::function<void()> onCloseRequested; // la X: chi possiede la finestra la elimina

    void closeButtonPressed() override;
    bool keyPressed (const juce::KeyPress& key) override; // F1: il capitolo di questo strumento nel manuale

private:
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<ZoomHost> zoom; // solo per i pannelli di Sol: i plugin di altri hanno la loro misura

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthWindow)
};
