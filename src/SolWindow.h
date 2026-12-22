#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "SolBridge.h"

// La finestra di Sol, il maestro (F2 o Vista → Sol): in alto l'artista di riferimento (si salva nel brano)
// e "Cosa vede Sol" (il testo esatto che Sol DAW manderà ad Anthropic), al centro la chat, sotto la casella
// per scrivere e, quando c'è, la proposta di Sol con Ascolta, Accetta, Rifai e Rifiuta (centrati, come voleva Franco):
// Ascolta la fa suonare su una traccia provvisoria (AudioEngine::setSolPreview), Accetta la mette su una traccia nuova.
// La chat parla davvero con Sol (SolClient): la risposta arriva man mano, "Ferma" la interrompe, la conversazione
// e la spesa si salvano nel brano; "Ricomincia" fa dimenticare a Sol la conversazione. Senza chiave lo dice.
// La finestra si sposta e si allarga; posto e misura si ricordano nelle impostazioni.
class SolWindow final : public juce::DocumentWindow
{
public:
    // acceptProposal mette una proposta di Sol nel brano (traccia nuova) e dà il nome della traccia
    SolWindow (AudioEngine& engine, juce::ApplicationProperties& settings, std::function<SolBridge::Context()> getContext,
               std::function<juce::String (const SolBridge::Proposal&)> acceptProposal);
    ~SolWindow() override;

    void closeButtonPressed() override;
    bool keyPressed (const juce::KeyPress& key) override; // F1: il capitolo di Sol; F2: chiude

private:
    void saveWindowState();

    juce::ApplicationProperties& settings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolWindow)
};
