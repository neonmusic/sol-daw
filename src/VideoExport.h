#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"

// Export video with the mix: il video originale, non ricompresso (identico), con il mix di Sol DAW al posto del suo
// audio. Prima il motore suona di nascosto il brano dall'inizio alla fine del video in un WAV (dall'inizio, così le
// note tenute e le code ci sono), poi FFmpeg mette insieme il video e il pezzo del WAV che va con lui. Si esporta quello
// che si sente: la traccia guida (l'audio del video) c'è se è accesa, a meno di toglierla con la casella.
namespace VideoExport
{
    struct Settings
    {
        juce::File output;
        bool uncompressedAudio = false; // PCM 24 bit (mov, mkv) invece di AAC 320 kbps
        bool leaveOutGuide = false;     // la traccia guida non entra nel mix (all'inizio entra, se si sente)
        bool smoothSlowMotion = false;  // nei pezzi rallentati FFmpeg inventa i fotogrammi in mezzo (molto più lento)
    };

    struct Progress
    {
        std::atomic<float> done { 0.0f };
        std::atomic<bool> cancelled { false };
    };

    // Il tratto del brano che va con il video, in battiti
    juce::Range<double> beatsOf (const AudioEngine& engine);

    // Le tracce guida che si sentono: le zittisce e dice quali erano (per rimetterle). Thread della finestra
    std::vector<int> muteGuides (AudioEngine& engine);
    void unmute (AudioEngine& engine, const std::vector<int>& trackIds);

    // Fa tutto: il mix e poi FFmpeg. Si chiama da un thread a parte; errore (con il motivo) se non riesce o si annulla
    juce::Result run (AudioEngine& engine, const Settings& settings, Progress& progress);
}

// La finestra: il nome, l'audio (AAC o non compresso), la traccia guida dentro o fuori, dove; poi la barra
class VideoExportPanel final : public juce::Component, private juce::Timer
{
public:
    static void show (juce::Component& near, AudioEngine& engine, juce::ApplicationProperties& settings,
                      const juce::String& songName, const juce::File& folder);

    ~VideoExportPanel() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    VideoExportPanel (AudioEngine& engine, juce::ApplicationProperties& settings);

    void timerCallback() override { repaint(); }
    void showExtension();
    void startExport();
    void finished (juce::Result result);
    void close();

    AudioEngine& engine;
    juce::ApplicationProperties& settings;
    std::shared_ptr<VideoExport::Progress> progress = std::make_shared<VideoExport::Progress>();
    std::vector<int> mutedGuides;
    bool running = false;
    juce::File folder, written, replacing;

    juce::TextEditor nameEditor;
    juce::ToggleButton aac { "AAC 320 kbps (everywhere)" }, pcm { "Uncompressed (PCM, .mov)" };
    juce::ToggleButton leaveOutGuide { "Leave out the video's own audio (the guide track)" };
    juce::ToggleButton smooth { "Smooth slow motion (invents the in-between frames, much slower)" };
    bool hasSlowMotion = false; // la riga "Slow motion" c'è solo se un pezzo è rallentato
    juce::Label nameLabel, extensionLabel, audioLabel, guideLabel, slowLabel, whereLabel, folderLabel, message, videoLabel;
    juce::TextButton changeFolder { "Change..." }, cancelButton { "Cancel" }, goButton { "Export" }, openFolder { "Open the folder" };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VideoExportPanel)
};
