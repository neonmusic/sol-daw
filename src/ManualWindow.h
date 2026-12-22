#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// La finestra del manuale (Aiuto → Manuale, F1): in alto il capitolo (con "Vedi anche" in fondo), in un riquadro che scorre dentro,
// sotto la ricerca e l'indice dei capitoli a gruppi. I capitoli ancora da scrivere sono in grigio.
// Ce n'è una sola aperta: chiedendo un altro capitolo, quella già aperta cambia pagina.
namespace ManualWindow
{
    // Senza capitolo: l'ultimo visto (all'inizio Primi passi)
    void show (juce::Component& parent, const juce::String& chapterId = {});
}
