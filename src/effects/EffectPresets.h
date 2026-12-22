#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// I preset degli effetti: quelli di fabbrica (scritti qui, nel codice di ogni effetto) e quelli salvati da Franco, un
// file .solpreset ciascuno in ~/Musica/Sol DAW/Preset/Effects/<nome dell'effetto>. Un preset porta solo le manopole e
// i pulsanti: le cose del brano (per esempio da quale traccia ascolta il sidechain) restano come sono. Il nome
// dell'ultimo preset scelto si salva nel brano, con l'effetto.
namespace EffectPresets
{
    // Un preset di fabbrica: i valori (in unità vere: dB, ms...) dei parametri che cambia; gli altri tornano al valore
    // di partenza
    struct Factory
    {
        juce::String name;
        juce::String description; // una riga per il menu
        std::vector<std::pair<juce::String, float>> values;
    };

    juce::File folderFor (const juce::String& effectName);

    // keep: i parametri che un preset non tocca (per esempio la tonalità del brano)
    void apply (juce::AudioProcessorValueTreeState& parameters, const Factory& preset, const juce::StringArray& keep = {});
    bool apply (juce::AudioProcessorValueTreeState& parameters, const juce::XmlElement& savedState, // i PARAM salvati
                const juce::StringArray& keep = {});

    juce::String currentName (const juce::AudioProcessorValueTreeState& parameters); // vuoto: nessuno
    void setCurrentName (juce::AudioProcessorValueTreeState& parameters, const juce::String& name);

    // Il menu del pulsante dei preset: quelli di fabbrica, i miei, "Save preset..." e "Open the presets folder".
    // changed: dopo che un preset è stato messo o salvato (per ridisegnare il pannello)
    void showMenu (juce::Component& button, juce::AudioProcessorValueTreeState& parameters, const juce::String& effectName,
                   const std::vector<Factory>& factory, std::function<void()> changed, const juce::StringArray& keep = {});
}
