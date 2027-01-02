#pragma once

#include "VideoMonitor.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include "ArrangementView.h"
#include "AudioToMidi.h"
#include "AudioEngine.h"
#include "DetailPanel.h"
#include "Divider.h"
#include "LibraryPanel.h"
#include "Manual.h"
#include "SolLogo.h"
#include "MidiExport.h"
#include "OpenClip.h"
#include "PianoRoll.h"
#include "PluginLibrary.h"
#include "ProjectManager.h"
#include "SettingsWindow.h"
#include "SolWindow.h"
#include "SynthWindow.h"
#include "TunerWindow.h"
#include "TimeStretch.h"
#include "IntroOverlay.h"

#if SOL_PERSONAL_VOICE
 #include "voice/SolVoiceWindow.h"
#endif

// Finestra principale: barra dei menu (File, Modifica, Vista, Impostazioni, Aiuto), barra del trasporto (Play/Stop, Rec, BPM, metronomo,
// conteggio, loop, posizione), Libreria a sinistra, vista delle tracce,
// pannello Dettaglio (piano roll, tracker, synth) e ultima nota ricevuta. I synth si aprono in finestre a parte.
// Il suono lo fa AudioEngine, i brani li gestisce ProjectManager.
class MainComponent final : public juce::AudioAppComponent,
                            public juce::DragAndDropContainer, // dalla Libreria alle tracce
                            public juce::MenuBarModel,
                            private juce::MidiInputCallback,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit MainComponent (bool forPicture = false); // per una foto (--screenshot): niente introduzione né recupero

   #if SOL_VR
    // Sol DAW VR: la tastiera nello spazio entra come una tastiera MIDI collegata (da qualsiasi thread)
    void receiveMidi (const juce::MidiMessage& message) { handleIncomingMidiMessage (nullptr, message); }

    // Il Quest mette in pausa l'app (menu, visore tolto) e può chiuderla senza chiedere: vedi ProjectManager
    void pausedBySystem()  { projects.pausedBySystem(); }
    void resumedBySystem() { projects.resumedBySystem(); }

    // Nel visore non si apre Settings → MIDI ogni volta: ogni tastiera collegata (USB o Bluetooth) suona subito
    void enableNewMidiInputs();
    juce::MidiDeviceListConnection midiDevicesChanged;

    // Settings → Bluetooth MIDI keyboard: la prima volta serve il permesso, che chiede Sol DAW VR (askForBluetoothPermission);
    // la risposta torna in bluetoothPermissionAnswered
    void connectBluetoothKeyboard();
    void bluetoothPermissionAnswered (bool granted);
    std::function<void()> askForBluetoothPermission;

    // L'accesso ai file del visore (brani, campioni, audio): Sol DAW VR dice se c'è, all'avvio e ogni volta che l'app
    // riprende. Se manca, un avviso con Allow (askForFilesPermission: il Quest apre la sua pagina) dopo l'avvio,
    // aprendo una finestra per i file e da Settings → File access
    void filesAccessChanged (bool allowed);
    void showFilesNotice();
    std::function<void()> askForFilesPermission;
    bool filesAllowed = true, filesNoticeOpen = false, startupDone = false;

    // Le manopole del controller sul banco del visore (ControllerPages): la pagina che mostrano per la traccia
    // selezionata, girarne una (value da 0 a 1), passare alla pagina dopo (+1) o prima (-1). Ogni traccia ricorda la sua
    struct DeskKnob { juce::String name, text; float value = 0.0f; };
    struct DeskPage { juce::String track, page; int index = 0, count = 0; std::vector<DeskKnob> knobs; };
    DeskPage deskPage();
    void turnDeskKnob (int knob, float value);
    void changeDeskPage (int direction);
    std::map<int, juce::String> deskPageOfTrack;
   #endif
    ~MainComponent() override;

    void openSong (const juce::File& song) { projects.openProjectFile (song); }
    void setArrangementHeight (int height) { arrangementHeight = height; resized(); } // senza ricordarlo (per la foto)
    SolSynthProcessor* chooseTrackNamed (const juce::String& name); // per la foto: la sceglie, pagina Instrument; il suo synth
    void playForRecording (double fromBeat) { engine.transport.setCue (fromBeat); if (! engine.transport.isPlaying()) togglePlayStop(); } // per il video (--record)
    void showDetailPage (const juce::String& name); // notes, tracker, instrument, mixer, effects, sequencer, plugins...
    void putAetherOnMaster (int program);           // per il video (--record): Aether sul Master, con quel preset (0 = com'è)
    AudioEngine::Track* trackNamed (const juce::String& name);       // per il video: la traccia con quel nome
    juce::Rectangle<int> toggleMuteForRecording (const juce::String& name); // per il video: muta/riaccende; dov'è la M
    juce::Rectangle<int> trackNameArea (const juce::String& name);          // per il video: dov'è il nome della traccia
    void recordOutputTo (const juce::File& wav);    // per il video: quello che esce dalle casse va anche in un WAV

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;
    void releaseResources() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void mouseDown (const juce::MouseEvent& event) override; // anche i clic dentro tracce e piano roll
    void paintOverChildren (juce::Graphics& g) override;

    // Chiesta dalla finestra in chiusura: domanda se salvare, poi chiama quit
    void requestQuit (std::function<void()> quit);

    // La barra dei menu
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected (int, int) override {} // ogni voce ha la sua azione

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void timerCallback() override;

    void togglePlayStop();
    void toggleRecording();
    void updateTransportButtons();
    void openSettings (std::optional<SettingsWindow::Page> page = {});
    void applyGeneralSettings (const AppSettings::General& general);
    void playIntro (bool thenRestore);  // l'introduzione (all'avvio e da Help, Play the intro)
    void restoreAtStartup();            // dopo l'introduzione: recupero dopo un crash o l'ultimo brano, la scheda audio mancante
    void importMidi();
    void importVideo();
    void exportAudio();            // File → Esporta audio
    void masterInAetherApp();      // File → Master in the Aether app: il mix senza Aether, poi l'app Aether con quel file
    void exportMidi();             // File → Export MIDI: tutte le tracce MIDI, con i cambi di tempo
    void exportClipMidi (int trackId, int clipId);
    void saveMidi (const juce::String& title, const juce::String& name, std::vector<MidiExport::Part> parts, double fromBeat, double toBeat);
    void bounceTrack (int trackId); // tasto destro su una traccia MIDI → Converti in audio
    // keepOriginal: la stampa è una traccia a sé e quella di partenza continua a suonare (il Print del Drill);
    // muteOriginal: con keepOriginal, quella di partenza si zittisce ma resta com'è (il RENDER di Sol Morph)
    void printTrack (int trackId, bool loopOnly, const juce::String& suffix, const juce::String& title, bool keepOriginal = false,
                     bool muteOriginal = false);
    void setUpDrillPrint(); // anche il RENDER di Sol Morph
    void trackToMidi (int trackId, AudioToMidi::Kind kind); // tasto destro su una traccia audio → Trasforma in MIDI
    juce::PopupMenu makeFileMenu();
    juce::PopupMenu makeEditMenu();
    juce::PopupMenu makeViewMenu();
    void showDetailPage (DetailPanel::Page page);
    Manual::Place manualPlace(); // per F1: dove sei adesso
    void toggleSol();            // F2: la finestra di Sol
    juce::String acceptSolProposal (const SolBridge::Proposal& proposal); // Accetta: traccia nuova con le note di Sol

    // Un file audio su una traccia (trackIndex, -1 = traccia nuova) al battito beat: "Cosa faccio con...?"
    // Sol Sampler, oppure Converti in MIDI (Batteria; Melodia e Armonia arrivano). Il file si ascolta in sottofondo.
    void askWhatToDoWithAudio (const juce::File& file, int trackIndex, double beat);
    void putAudioClip (const juce::File& file, int trackIndex, double beat);
    void convertToMidi (AudioToMidi::Kind kind, const std::shared_ptr<const AudioSample>& sample, double bpm, int trackIndex, double beat);

    // Menu Modifica: va al piano roll se è la vista attiva, alla vista tracce, oppure solo Annulla e Ripeti
    bool canEdit (EditCommand command);
    void edit (EditCommand command);
    void undoOrRedo (bool redo); // per tutto il brano
    void refreshControls(); // dopo aver caricato un brano
    void selectionChanged(); // traccia scelta o clip aperto cambiati
    void openSynthWindow (int trackId);
    void choosePluginInstrument (int trackId, const juce::PluginDescription& description); // un synth degli altri suona la traccia
    void closeSynthWindow (int trackId);
    void setDetailOpen (bool shouldBeOpen);
    void setLibraryOpen (bool shouldBeOpen);
    // Preset, campione o strumento dalla Libreria su una traccia (isNewTrack: appena creata per lui)
    void putOnTrack (const LibraryPanel::Drag& item, int trackId, bool isNewTrack);
    // Mette lo strumento sulla traccia e poi fa "then"; se ne sostituisce uno già usato, prima chiede
    void withInstrument (int trackId, AudioEngine::InstrumentKind kind, bool isNewTrack, std::function<void (AudioEngine::Track&)> then);
    void setInstrument (int trackId, AudioEngine::InstrumentKind kind);
    void showInstrumentMenu (int trackId);
    void showInputMenu (int trackId);
    void switchOnInputs (int left, int right);
    void openTuner (int trackId); // -1: la traccia audio scelta, o la prima
    void placeRecordedAudio();
    void warnAboutMissingSamples();
    void createSliceClip (SolSamplerProcessor& sampler);
    void showWarning (const juce::String& title, const juce::String& message);
    void showClipPage(); // Note o Tracker, come preferisce il clip aperto (Audio per un clip audio)
    bool audioPageShown() const; // la prima pagina del pannello in basso è Audio (la traccia scelta è audio)
    bool trackerHasKeys() const;
    void updateLoop();

   #if SOL_PERSONAL_VOICE
    // Sol Voice (solo per Franco): la finestra, e dove va la prossima frase (la traccia; beat -1: la linea di riproduzione)
    void openSolVoice (int trackId, double beat);
    void putVoiceClip (const juce::File& file, const juce::String& phrase, int colour);
    std::vector<SolSing::Melody> listSingMelodies() const;                          // SING: le clip MIDI del brano
    void putSungClip (const juce::File& wav, const SolSing::Melody& melody);         // SING: il canto sulla traccia "Sol Sing"
    juce::String describeVoiceTarget() const;
    int voiceTrackId = -1;
    double voiceBeat = -1.0;
   #endif

    juce::ApplicationProperties settings;

    AudioEngine engine;

    // Il suono del video (--record): il thread scrive il WAV, l'audio gli passa i campioni senza aspettare
    juce::TimeSliceThread outputRecordingThread { "Sol DAW output recording" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> outputRecording;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> outputWriter { nullptr };
    std::map<int, std::unique_ptr<SynthWindow>> synthWindows; // per traccia; dopo engine: chiuse prima dei synth
    std::unique_ptr<TunerWindow> tunerWindow;                 // l'accordatore, quando è aperto
   #if SOL_PERSONAL_VOICE
    std::unique_ptr<SolVoiceWindow> voiceWindow;              // Sol Voice, quando è aperta
   #endif
    TimeStretch::Worker stretchWorker;                        // le versioni stirate dei clip audio (dopo engine)
    OpenClip openClip { engine.history };
    ArrangementView arrangement { engine, openClip };
    PianoRoll pianoRoll { openClip, engine.transport };
    AudioClipEditor audioEditor { engine, openClip };
    TrackerView tracker { openClip, engine.transport };
    MixerView mixer { engine };
    ReferenceView referenceView { engine }; // prima del pannello Dettaglio, che la mostra
    Divider divider; // tra tracce e pannello Dettaglio: si trascina
    EffectsView effectsView { engine };
    DetailPanel detail { engine, pianoRoll, audioEditor, tracker, mixer, referenceView, effectsView };
    juce::TextButton reopenDetailButton { juce::String::fromUTF8 ("\xe2\x96\xb4 Detail") }; // con il pannello chiuso
    bool detailOpen = true;
    ProjectManager projects { engine, settings, *this };

    LibraryPanel library { settings, engine.samplePreview };
    Divider libraryDivider { true }; // tra Libreria e tracce: si trascina a destra e a sinistra
    juce::TextButton showLibraryButton { juce::String::fromUTF8 ("\xe2\x96\xb8") }; // con la Libreria chiusa
    bool libraryOpen = true;
    int libraryWidth = -1; // -1 = quella iniziale
    int libraryWidthAtDragStart = 0;
    int libraryWidthFor (int availableWidth) const;

    juce::MenuBarComponent menuBar { this };
    SolLogo logo; // al centro della riga del menu
    std::unique_ptr<IntroOverlay> intro; // sopra tutto, per i primi tre secondi
    std::unique_ptr<juce::FileChooser> midiChooser, videoChooser, midiExportChooser;
    std::unique_ptr<VideoMonitorWindow> videoMonitor; // il MONITOR della traccia video (se aperto)
    void showVideoMonitor();
    void exportVideo(); // File → Export video with the mix
    std::unique_ptr<SolWindow> solWindow; // si crea la prima volta che si apre
    juce::TextButton playButton { "Play" };

    // Accanto a Play: la linea di ascolto all'inizio e alla fine del brano. Un pulsante come gli altri della barra,
    // con il disegno (|◀ e ▶|) al posto della scritta
    class SkipButton final : public juce::TextButton
    {
    public:
        SkipButton (const juce::String& name, bool toEnd) : juce::TextButton (name), end (toEnd) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    private:
        bool end;
    };

    SkipButton startButton { "Go to the start of the song (Home)", false }, endButton { "Go to the end of the song (End)", true };
    juce::TextButton recordButton { juce::String::fromUTF8 ("\xe2\x97\x8f Rec") }; // pallino rosso
    juce::Slider bpmSlider;
    juce::Label bpmLabel;
    juce::ToggleButton metronomeToggle { "Metronome" };
    juce::ToggleButton countInToggle { "Count-in" };
    juce::ToggleButton loopToggle { "Loop" };
    juce::Slider loopBarsSlider;
    juce::Label loopBarsLabel;
    juce::Label positionLabel;
    ReferenceSwitch referenceSwitch { engine.reference }; // A/B: il tuo pezzo o il riferimento
    juce::Label lastNoteLabel;
    juce::TooltipWindow tooltipWindow { this }; // mostra i suggerimenti dei pulsanti
    juce::SharedResourcePointer<PluginLibrary> plugins; // i plugin degli altri: la lista vive quanto Sol DAW

    // La scheda audio salvata (per esempio la UMC) non c'era all'avvio: se ne usa un'altra, ma nelle impostazioni
    // resta quella scelta da Franco, così quando la ricollega torna lei. Finisce quando ne sceglie una lui.
    bool usingFallbackDevice = false;
    std::unique_ptr<juce::XmlElement> savedAudioState;

    // Dove vanno i tasti come Canc e Ctrl+D: nella vista tracce (sui clip), nel pannello Dettaglio
    // (note, tracker) o nella Libreria (frecce, Invio). Decide l'ultimo clic; la vista attiva ha il bordo rosso.
    enum class ActiveView { arrangement, detail, library };
    ActiveView activeView = ActiveView::detail;

    // Altezza della vista tracce scelta col divisorio (-1 = quella iniziale, un terzo circa)
    int arrangementHeight = -1;
    int arrangementHeightAtDragStart = 0;
    int arrangementHeightFor (int availableHeight) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
