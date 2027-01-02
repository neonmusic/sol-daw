#pragma once

#include "Automation.h"

// Le manopole del controller sul banco di Sol DAW VR: 8 per pagina, seguono la traccia selezionata. Prima le pagine
// scelte dello strumento (Filter, Envelope), poi il resto dello strumento, i plugin e gli effetti a gruppi di 8, e per
// ultimo il mixer della traccia. I valori vanno da 0 a 1 e si leggono e si muovono come l'automazione
// (Automation::read / apply / text con Automation::of): se la corsia sta scrivendo, girare la manopola la scrive.
namespace ControllerPages
{
    constexpr int knobsPerPage = 8;

    struct Page
    {
        juce::String name;                        // "Filter", "Sol Synth 2/5", "Reverb", "Mixer"
        std::vector<Automation::Parameter> knobs; // al massimo 8
    };

    std::vector<Page> pagesOf (AudioEngine& engine, AudioEngine::Track& track);
}
