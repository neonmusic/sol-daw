#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Le finestre per aprire e salvare, e le finestrelle con le domande: quelle di Sol DAW, non quelle del sistema. La finestra del sistema (su Linux
// zenity) compariva prima in alto a sinistra e poi saltava al centro, con l'animazione di Cinnamon; questa si apre
// dentro la finestra di Sol DAW, già al centro, con i suoi colori e le scritte in italiano.
namespace FileDialogs
{
    // near: il componente da cui la si apre. La finestra sta dentro la sua finestra se c'è spazio (almeno
    // 640 × 520), altrimenti è una finestra a parte, centrata su quella attiva.
    std::unique_ptr<juce::FileChooser> make (const juce::String& title, const juce::File& start,
                                             const juce::String& patterns, juce::Component* near);

    // Una finestrella di domanda (AlertWindow) dentro la finestra di near (o in quella attiva), al centro, invece
    // che come finestra a parte, che su Linux compariva in alto a sinistra e poi saltava al centro. Se la finestra
    // è troppo piccola (Sol Synth aperto a parte) resta a parte, ma come le tendine dei menu: il sistema non la
    // sposta. Le domande fatte con le MessageBoxOptions ci passano da sole
    // (SolLookAndFeel::createAlertWindowForOptions); quelle fatte a mano la chiamano prima di enterModalState.
    void placeInside (juce::Component& alert, juce::Component* near);

   #if SOL_VR
    // Nel visore: si sta aprendo una finestra per i file (Sol DAW VR avvisa se manca l'accesso ai file). Arriva subito
    // dopo, così l'avviso sta sopra la finestra
    inline std::function<void()> onOpening;
   #endif
}
