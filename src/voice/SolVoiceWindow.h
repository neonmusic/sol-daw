#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../SamplePreview.h"
#include "SolSing.h"

class SolSingPanel;

// La finestra Sol Voice: scrivi la frase, scegli PIPER (voci naturali) o ESPEAK (voci robotiche), la voce, Speed,
// Pitch, Expression (Monotone con ESPEAK), Pauses e il COLOR. ▶ PREVIEW la fa sentire (con il COLOR), ↻ AGAIN la rifà
// (con Piper esce ogni volta un po' diversa), SAVE TO LIBRARY la salva in Library ▸ Sol Voice, PUT ON TRACK la mette
// sulla traccia. Sotto, le ultime frasi: un clic e tornano. Resta aperta mentre lavori; le scelte si ricordano.
// La scheda SING (SolSingPanel): una melodia e il testo cantati da OpenUtau (CHiAKi), poi sulla traccia "Sol Sing".
class SolVoiceWindow final : public juce::DocumentWindow
{
public:
    SolVoiceWindow (SamplePreview& preview, juce::PropertiesFile& settings, juce::Component& placeNear);
    ~SolVoiceWindow() override;

    // Dove va la prossima frase, scritto nella finestra ("Track 3 at bar 5.2")
    void setTarget (const juce::String& description);

    // PUT ON TRACK: il WAV appena salvato, la frase e il COLOR (gli effetti da mettere sulla traccia)
    std::function<void (const juce::File& file, const juce::String& phrase, int colour)> onPutOnTrack;
    std::function<void()> onSaved;          // un file nuovo nella cartella Sol Voice (la Libreria si aggiorna)
    std::function<void()> onCloseRequested; // la X: chi possiede la finestra la elimina

    // SING: le clip MIDI del brano e il WAV cantato da mettere sulla traccia
    std::function<std::vector<SolSing::Melody>()> listMelodies;
    std::function<void (const juce::File& wav, const SolSing::Melody& melody)> onSung;

    void showPage (bool sing); // SPEAK o SING

    void closeButtonPressed() override;

private:
    class Panel;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<SolSingPanel> singPanel;
    juce::PropertiesFile& settings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolVoiceWindow)
};
