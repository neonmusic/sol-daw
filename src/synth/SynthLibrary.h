#pragma once

#include "SynthDesign.h"

// Il cassetto LIBRARY di Sol Synth ENGINE: i tuoi suoni (i preset salvati con Save preset, in
// ~/Musica/Sol DAW/Preset/Sol Synth) e quelli di fabbrica, con le stelline dei preferiti. Le stelline dei tuoi stanno nel
// loro file; quelle dei suoni di fabbrica in un file nascosto nella stessa cartella. Dal disco si toglie solo nel cestino.
namespace SynthLibrary
{
    juce::Array<juce::File> mine();

    bool isFavourite (const juce::File& mine);
    bool setFavourite (const juce::File& mine, bool favourite);
    bool isFavourite (const juce::String& factoryName);
    bool setFavourite (const juce::String& factoryName, bool favourite);

    bool rename (juce::File& mine, const juce::String& newName); // il file cambia nome (e mine con lui)
    juce::File duplicate (const juce::File& mine);                // "Nome 2" accanto (vuoto se non riesce)
    bool remove (const juce::File& mine);                         // nel cestino

    // Un tuo suono sul synth (con il suo nome)
    bool loadMine (SolSynthProcessor& synth, const juce::File& mine);

    const SynthDesign::Preset* factoryPreset (const juce::String& name);

    // Un suono di fabbrica trascinato su una traccia: la Libreria lo riconosce (LibraryPanel::Drag, synthSound)
    juce::var dragDescription (const juce::String& factoryName);
}
