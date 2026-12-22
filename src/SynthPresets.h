#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// I preset degli strumenti: suoni salvati, un file .solpreset ciascuno, in ~/Musica/Sol DAW/Preset/Sol Synth
// e ~/Musica/Sol DAW/Preset/Sol Sampler. Dentro c'è lo stesso stato che il brano salva per ogni traccia
// (il nome dello stato dice di quale strumento è). Un preset del Sampler ricorda il percorso del campione.
namespace SynthPresets
{
    juce::File defaultFolder(); // Sol Synth
    juce::File samplerFolder(); // Sol Sampler
    juce::File drumFolder();    // Sol Drum (i kit)

    // I preset di una cartella, in ordine di nome
    juce::Array<juce::File> list (const juce::File& folder);

    // Le raccolte: le sottocartelle che hanno dei preset (per esempio i kit fatti dai campioni scaricati, divisi per
    // genere), in ordine di nome. Nei menu e nella Libreria sono sottomenu
    juce::Array<juce::File> collections (const juce::File& folder);

    // Il file per un nome (i caratteri non validi nei nomi dei file vengono tolti)
    juce::File fileFor (const juce::File& folder, const juce::String& name);

    // Salva lo stato del synth; sostituisce un preset con lo stesso nome
    bool save (const juce::File& file, const juce::XmlElement& synthState);

    // Lo stato salvato nel preset; nullptr se il file non è un preset valido
    std::unique_ptr<juce::XmlElement> load (const juce::File& file);

    // Mette lo stato nei parametri del synth (se è uno stato del Sol Synth)
    bool apply (juce::AudioProcessorValueTreeState& parameters, const juce::XmlElement& synthState);

    // Chiede il nome e salva lo stato in folder (con un nome già usato chiede se sostituire);
    // avvisa se non riesce a scrivere. Per il pulsante "Salva preset" dei pannelli.
    void saveWithDialog (juce::Component& parent, const juce::File& folder,
                         std::function<std::unique_ptr<juce::XmlElement>()> currentState,
                         std::function<void (const juce::String& name)> onSaved = nullptr); // dopo il salvataggio riuscito

    // Rinomina un preset (il file cambia nome, e preset con lui); false se il nome è già usato o non riesce
    bool rename (juce::File& preset, const juce::String& newName);

    // Un preset nel cestino
    bool remove (const juce::File& preset);

    // Il menu del pulsante "Load preset" dei pannelli: i tuoi preset (la spunta su currentName), un preset da un file,
    // la cartella, e per ogni preset Rinomina e Cancella (con la domanda). chooser è quello del pannello che possiede
    // button: si usa solo finché button esiste. renamed avvisa il pannello se è stato rinominato il preset che suona.
    void showLoadMenu (juce::Component& button, const juce::File& folder, const juce::String& currentName,
                       std::unique_ptr<juce::FileChooser>& chooser,
                       std::function<void (const juce::File&)> load,
                       std::function<void (const juce::String& oldName, const juce::String& newName)> renamed = nullptr);

    // Chiamata dopo ogni salvataggio, così la Libreria mostra il preset nuovo
    extern std::function<void()> onPresetsChanged;
}
