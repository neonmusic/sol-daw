#pragma once

#include <juce_core/juce_core.h>

// Quello che la Libreria trova sul disco: brani, file nelle cartelle scelte, plugin.
// Separato dalla grafica così si può testare. Solo lettura: non cambia mai niente sul disco.
namespace LibraryFiles
{
    enum class Kind { folder, audio, midi, song, other };

    Kind kindOf (const juce::File& file);

    // Nelle cartelle si vedono solo cartelle (non nascoste), audio, MIDI e brani
    bool isShown (const juce::File& file);

    // Dentro una cartella: prima le sottocartelle, poi i file, in ordine di nome
    juce::Array<juce::File> childrenOf (const juce::File& folder);

    // I brani .soldaw di una cartella, i più recenti per primi (senza autosave e copie .bak)
    juce::Array<juce::File> songsIn (const juce::File& folder);

    // File il cui nome contiene il testo (maiuscole o minuscole non contano), anche nelle
    // sottocartelle; al massimo maxResults. shouldStop permette di interrompere una ricerca lunga.
    juce::Array<juce::File> search (const juce::Array<juce::File>& folders, const juce::String& text,
                                    int maxResults, const std::function<bool()>& shouldStop = {});

    // --- Plugin ---
    struct Plugin
    {
        juce::String name;
        juce::String format; // "VST3" o "LV2"
        juce::File file;
    };

    // Le cartelle dove Linux tiene di solito i plugin
    juce::Array<juce::File> standardPluginFolders();

    // I plugin VST3 (.vst3) e LV2 (.lv2) nelle cartelle, in ordine di nome; i doppioni
    // (stesso nome e formato in due cartelle) compaiono una volta sola
    std::vector<Plugin> findPlugins (const juce::Array<juce::File>& folders);
}
