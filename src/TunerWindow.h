#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"

// L'accordatore: una finestrella che ascolta l'ingresso di una traccia audio e mostra la nota (A, C#...),
// l'ottava, una lancetta da -50 a +50 cent (verde entro 5 cent), i cent e gli Hz. Il La si cambia (430-450 Hz)
// e "Silenzio mentre accordi" zittisce l'ascolto dell'ingresso. Il La e il silenzio si ricordano.
// Resta sopra le altre finestre; la X la chiude e spegne l'accordatore.
class TunerWindow final : public juce::DocumentWindow
{
public:
    TunerWindow (AudioEngine& engine, int trackId, juce::PropertiesFile& settings, juce::Component& placeNear);
    ~TunerWindow() override;

    int getTrackId() const { return trackId; }

    std::function<void()> onCloseRequested; // la X: chi possiede la finestra la elimina

    void closeButtonPressed() override;

private:
    class Panel;

    AudioEngine& engine;
    const int trackId;
    std::unique_ptr<Panel> panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunerWindow)
};
