#pragma once

#include <juce_core/juce_core.h>

// I brani aperti o salvati per ultimi, per File → Apri recenti: il più recente per primo, senza doppioni,
// al massimo maxProjects. Nelle impostazioni stanno come testo (un percorso per riga).
namespace RecentProjects
{
    constexpr int maxProjects = 10;

    // L'elenco salvato con file in cima
    juce::String add (const juce::String& saved, const juce::File& file);

    // I brani dell'elenco che esistono ancora, in ordine
    juce::Array<juce::File> existing (const juce::String& saved);
}
