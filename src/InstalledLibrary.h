#pragma once

#include <juce_core/juce_core.h>

// La libreria che l'installer per la famiglia mette accanto a Sol DAW (15/12): i campioni scaricati e i kit di Sol Drum,
// in <cartella del programma>/library con le stesse sottocartelle di Musica/Sol DAW (Samples/..., Preset/...).
// I kit e i brani ricordano il percorso intero dei campioni ("/home/franco/Musica/Sol DAW/Samples/..."): su un altro
// computer quel percorso non c'è, e si cerca il pezzo dopo "Sol DAW/" nella cartella Sol DAW di chi usa il computer e
// poi nella libreria installata.
namespace InstalledLibrary
{
    juce::File folder(); // <cartella del programma>/library (può non esserci)

    // Il file di un campione salvato: quello del percorso se c'è, se no lo stesso pezzo di "Sol DAW/..." nella cartella
    // Sol DAW di questo utente o nella libreria installata. Vuoto se il percorso è vuoto (o di un altro sistema e non
    // si trova); un percorso intero che non si trova resta com'è (Sol DAW lo segna come mancante)
    juce::File fileFor (const juce::String& savedPath);

    // Al primo avvio dopo l'installazione: i preset della libreria (i kit) nella cartella Preset dell'utente, senza
    // toccare quelli che ci sono già. Quanti ne ha copiati
    int copyPresets();
}
