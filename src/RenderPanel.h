#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "OfflineRender.h"

// La finestra di Esporta audio e la barra di Converti in audio: dentro la finestra di Sol DAW, al centro.
// Mentre il motore suona di nascosto (su un thread a parte) il resto della finestra è fermo, e Annulla
// cancella i file a metà.
class RenderPanel final : public juce::Component, private juce::Timer
{
public:
    // File → Esporta audio: prima le scelte (tutto il brano o il loop, un file o una traccia per file, formato,
    // frequenza, cartella), poi la barra. songName dà il nome ai file; folder è la cartella proposta.
    static void showExport (juce::Component& near, AudioEngine& engine, juce::ApplicationProperties& settings,
                            const juce::String& songName, const juce::File& folder);

    // Converti in audio: subito la barra. done riceve com'è andata (annullato o errore: con il motivo)
    static void showBounce (juce::Component& near, AudioEngine& engine, const juce::String& title,
                            OfflineRender::Job job, std::function<void (juce::Result)> done);

    ~RenderPanel() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    RenderPanel (AudioEngine& engine, juce::ApplicationProperties* settings, const juce::String& title);

    void timerCallback() override;
    void place (juce::Component& near);
    void start (OfflineRender::Job job);
    void finished (juce::Result result);
    void startExport();
    void showExtension();
    void close();

    AudioEngine& engine;
    juce::ApplicationProperties* settings; // solo per l'esportazione: le scelte dell'ultima volta
    juce::String title, songName;
    juce::File folder, written;            // la cartella scelta; il file (o la cartella) scritto
    juce::File replacing;                  // c'è già: il secondo Esporta lo sostituisce
    std::function<void (juce::Result)> onDone;

    juce::ToggleButton wholeSong { "Whole song" }, loopOnly { "The loop" };
    juce::ToggleButton oneFile { "One file" }, filePerTrack { "One file per track" };
    juce::ToggleButton ditherToggle { "Dither" };
    juce::ComboBox formatBox, rateBox;
    juce::TextEditor nameEditor;
    juce::Label nameLabel, extensionLabel, whatLabel, howLabel, formatLabel, rateLabel, whereLabel, folderLabel, message;
    juce::TextButton changeFolder { "Change..." }, cancelButton { "Cancel" }, goButton { "Export" }, openFolder { "Open the folder" };
    std::unique_ptr<juce::FileChooser> chooser;

    std::shared_ptr<OfflineRender::Progress> progress;
    bool running = false, exporting = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RenderPanel)
};
