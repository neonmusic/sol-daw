#pragma once

#include <map>
#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "AudioToMidi.h"
#include "Automation.h"
#include "EditCommands.h"
#include "LibraryPanel.h"
#include "OpenClip.h"
#include "StructureLane.h"
#include "TempoLane.h"
#include "PictureLane.h"
#include "TimelineRuler.h"
#include "TimelineView.h"

// Vista delle tracce: a sinistra i nomi, a destra i clip sulla linea del tempo del brano. Le tracce sono di
// note (MIDI) o audio: sulle tracce audio i clip sono file audio, con la forma d'onda, agganciati ai battiti.
// Clic su una traccia la sceglie, clic su un clip lo apre nel piano roll, doppio clic
// su uno spazio vuoto crea un clip di una battuta. Tasto destro sul nome: rinomina, elimina.
// Accanto al nome: M (muto), S (solo), il pallino per armare la traccia, il pulsante che apre
// il suo synth e un meter sottile.
// I clip si trascinano (con Ctrl si copiano), si allungano dai bordi (il giro si ripete),
// tutto agganciato a battute intere. Canc, Ctrl+D (duplica), Ctrl+E (dividi al cursore).
// Dalla Libreria si trascinano qui i preset (sulla traccia, o sotto le tracce per una nuova)
// e i file MIDI, che diventano un clip dalla battuta dove li lasci.
class ArrangementView final : public juce::Component,
                              public juce::TooltipClient,
                              public juce::DragAndDropTarget,
                              private juce::Timer,
                              private juce::ScrollBar::Listener
{
public:
    ArrangementView (AudioEngine& engineToShow, OpenClip& openClipToUse);
    ~ArrangementView() override;

    // La traccia scelta o il clip aperto sono cambiati: la finestra aggiorna synth e piano roll
    std::function<void()> onSelectionChanged;

    // Gli appunti dei clip (Copia, Taglia), in comune con la pagina Audio; e aprire un clip da fuori
    // Il clip copiato (se è uno solo: l'editor audio incolla dentro un clip); setClipboard: copiato dall'editor audio
    std::optional<Clip> getClipboard() const;
    void setClipboard (Clip clip) { clipboard = { { -1, std::move (clip) } }; }
    void showClip (int trackId, int clipId)         { openClip (trackId, clipId); }
    std::function<void (int trackId)> onOpenSynth;        // apre lo strumento della traccia in una finestra
    std::function<void (int trackId)> onInstrumentMenu;   // tasto destro sul pulsante dello strumento
    std::function<void (int trackId, AudioEngine::InstrumentKind kind)> onChooseInstrument; // il menu della traccia → Instrument
    std::function<void (int trackId, const juce::PluginDescription&)> onChoosePluginInstrument; // Instrument → Plugin → un synth
    std::function<void()> onFindPlugins;                                                       // Settings → Plugins

    // BLEND di Sol Pad nelle automazioni: le corsie Blend X e Blend Y della traccia si aprono e scrivono insieme,
    // così premendo Play il movimento del punto nel quadrato resta nel brano
    void writeBlend (int trackId);

    // Automate nella finestra di un plugin: la corsia di quel parametro si vede sotto la traccia (creata, se non c'è);
    // write: e scrive muovendo la manopola (premendo Play)
    void showAutomationLane (int trackId, const juce::String& parameter, bool write);
    std::function<void()> onClipDoubleClicked; // apre il clip nel pannello Dettaglio
    // Preset, campione o strumento lasciato su una traccia (isNewTrack: sotto le tracce, appena creata)
    std::function<void (const LibraryPanel::Drag& item, int trackId, bool isNewTrack)> onItemDropped;
    // Un file audio lasciato su una traccia (trackIndex) o sotto le tracce (-1), al battito beat:
    // la finestra chiede cosa farne (Sol Sampler o Converti in MIDI) prima di toccare qualcosa
    std::function<void (const juce::File& audio, int trackIndex, double beat)> onAudioDropped;
    std::function<void (int trackId)> onBounceTrack; // tasto destro su una traccia MIDI → Converti in audio
    std::function<void (int trackId, AudioToMidi::Kind kind)> onTrackToMidi; // tasto destro su una traccia audio → Trasforma in MIDI
    std::function<void()> onTempoChanged;            // un file MIDI ha portato il brano al suo tempo, o la corsia TEMPO è cambiata
    std::function<void()> onLoopChanged;             // i bordi del loop spostati sul righello
    std::function<void (int trackId, int clipId)> onExportClipMidi; // tasto destro su un clip di note → Export clip as MIDI
    std::function<juce::File()> getAudioFolder; // dove vanno i suoni nuovi (Consolidate sulle tracce audio)
    std::function<void (int trackId)> onInputMenu;   // traccia audio: il pulsante dell'ingresso (quale ingresso, ascolto)
    static juce::String inputName (int left, int right); // "1+2", "3": gli ingressi contati da 1

    void addTrack (bool audio = false, int belowIndex = -1); // audio: una traccia audio; belowIndex: sotto quella traccia
    void importMidi (const juce::File& file); // File → Importa: una traccia nuova con il nome del file

    // Menu Modifica, sul clip aperto (Incolla: sulla traccia scelta, alla battuta della linea di riproduzione)
    bool canPerform (EditCommand command) const;
    void perform (EditCommand command);
    void importVideo (const juce::File& file); // la corsia PICTURE (con la copia leggera fatta da FFmpeg)
    std::function<void()> onImportVideoRequested; // "Import video..." dal righello o dalla corsia: la scelta del file
    std::function<void()> onShowVideoMonitor;     // la finestra del MONITOR
    std::function<void()> onExportVideoRequested; // "Export video with the mix..."

   #if SOL_PERSONAL_VOICE
    // "Speak a phrase... (Sol Voice)": dal menu della traccia (beat -1: la linea di riproduzione) o dal tasto destro in
    // un punto vuoto della corsia (beat: lì)
    std::function<void (int trackId, double beat)> onSpeakPhrase;
   #endif
    void addClip (int trackId, Clip clip); // lo mette sulla traccia (si annulla con Ctrl+Z) e lo apre
    void selectTrack (int trackId); // apre anche un suo clip, se quello aperto è di un'altra traccia

    // Le tracce scelte: quella scelta più quelle aggiunte con Ctrl+clic sul nome, nell'ordine della vista
    std::vector<int> getChosenTracks() const;
    bool isChosen (int trackId) const;
    void refresh(); // dopo aver caricato un brano
    void showWholeSong(); // lo zoom che fa vedere tutto il brano

    // I tasti accanto a Play: la linea di ascolto esattamente all'inizio (1.1.000) o alla fine del brano (la fine
    // dell'ultimo clip, o del video se finisce dopo); la vista scorre fin lì se non si vede
    // La corsia TEMPO (dal tasto destro sulla casella BPM): aprirla, un cambio di tempo dove suona
    void showTempoLane() { tempoLane.show(); }
    void addTempoChange (double beat) { tempoLane.show(); tempoLane.addChangeAt (beat); }
    void setTempoChange (double beat, double bpm, bool remember) { tempoLane.show(); tempoLane.setChange (beat, bpm, remember); }
    void removeTempoChange (double beat) { tempoLane.removeChangeAt (beat); }

    void goToStart();
    void goToEnd();
    double songEndBeat() const;
    void setEditingEnabled (bool shouldBeEnabled); // durante la registrazione: solo guardare

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    bool keyPressed (const juce::KeyPress& key) override; // chiamata dalla finestra quando questa vista è attiva
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    juce::String getTooltip() override;

    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragEnter (const SourceDetails& details) override { updateDrop (details); }
    void itemDragMove (const SourceDetails& details) override  { updateDrop (details); }
    void itemDragExit (const SourceDetails& details) override;
    void itemDropped (const SourceDetails& details) override;

    juce::Rectangle<int> toggleMute (int index); // per il video (--record): come un clic sulla M; dov'è la M
    juce::Rectangle<int> trackName (int index) const { return headerRow (index).withWidth (70); } // per il video: il nome

private:
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart) override;

    void paintHeader (juce::Graphics& g, int index);
    void paintRecordingTake (juce::Graphics& g, const AudioEngine::Track& track, juce::Rectangle<int> bounds);
    static float headerLevel (const AudioEngine::Track& track);
    void paintLane (juce::Graphics& g, int index);
    void paintGrid (juce::Graphics& g, juce::Rectangle<int> bounds, bool overClip) const; // battute, battiti, sedicesimi
    void paintClip (juce::Graphics& g, const Clip& clip, juce::Rectangle<float> bounds, juce::Colour colour, bool isOpen);
    void paintAudio (juce::Graphics& g, const Clip& clip, juce::Rectangle<float> area, juce::Colour colour);

    juce::Rectangle<int> headerBounds (int index) const;
    juce::Rectangle<int> armButtonBounds (int index) const;
    juce::Rectangle<int> synthButtonBounds (int index) const;
    juce::Rectangle<int> muteButtonBounds (int index) const;
    juce::Rectangle<int> soloButtonBounds (int index) const;
    juce::Rectangle<int> meterBounds (int index) const;
    int trackIndexAt (float y) const;
    int trackTop (int index) const;
    int heightOf (int index) const;  // l'altezza della traccia (si tira dal bordo sotto del nome)
    int contentHeight() const;       // tutte le tracce una sotto l'altra
    juce::Rectangle<int> headerRow (int index) const; // la prima riga del nome, con i pulsanti
    int resizeEdgeAt (juce::Point<int> point) const;  // il bordo sotto del nome di una traccia: il suo numero, o -1

    // Chi ha le corsie di automazione: una traccia (il suo numero nella lista), un gruppo, un ritorno o il Master.
    // Gruppi: le corsie sotto la loro riga; ritorni e Master: in una fascia in fondo, sotto tutte le tracce, che si
    // vede solo quando hanno una corsia
    static constexpr int groupOwnerBase = 1000, returnOwnerBase = 2000, masterOwner = 3000;
    static constexpr int busHeaderHeight = 24, busGap = 6;
    std::vector<int> automationOwners() const;   // tutti, nell'ordine della vista
    std::vector<int> busOwners() const;          // i ritorni che ci sono e il Master
    MidiTrack* lanesOf (int owner) const;
    std::optional<Automation::Target> targetOf (int owner) const;
    int ownerOfLanes (int lanesId) const;        // dal numero delle corsie (non cambia) al proprietario, o -1
    juce::uint32 ownerColour (int owner) const;
    juce::String ownerTitle (int owner) const;   // "MASTER", "RETURN A · REVERB"
    int groupLanesHeight (int group) const;
    int tracksHeight() const;                    // le tracce con i gruppi, senza la fascia in fondo
    int busBandHeight() const;
    int busHeaderTop (int owner) const;          // ritorno o Master: la riga con il nome, nella fascia in fondo
    int busAt (float y) const;                   // la riga con il nome di un ritorno o del Master, o -1
    void paintBusHeader (juce::Graphics& g, int owner);
    void showBusMenu (int owner);
    void addBusAutomationItems (juce::PopupMenu& menu); // Automation: Master, Return A...

    // L'automazione: corsie sotto la traccia, una per parametro
    std::vector<int> visibleLanes (int index) const;             // le corsie che si vedono (numeri nell'automazione)
    int automationHeightOf (int index) const;
    juce::Rectangle<int> automationRow (int index, int lane) const; // tutta la riga: nome a sinistra e curva
    std::pair<int, int> automationAt (float y) const;           // (traccia, corsia) a quell'altezza, o (-1, -1)
    void paintAutomation (juce::Graphics& g, int index, int lane);
    float yForValue (juce::Rectangle<int> row, float value) const;
    static juce::uint32 automationColour (const MidiTrack& track); // quello dei suoi clip
    float valueForY (juce::Rectangle<int> row, float y) const;
    int pointAt (int index, int lane, juce::Point<float> position) const; // il punto sotto il mouse, o -1
    void changeAutomation (int index, const std::function<void (AutomationList&)>& change, bool newStep);
    void showAutomationMenu (int index, int lane, juce::Point<float> position);
    void showParameterMenu (int index, int lane); // la tendina in alto a sinistra: cambia parametro
    void toggleAutomationLane (int lanesId, const juce::String& parameter); // dal menu della traccia (o del gruppo, del bus)
    void stopAllWriting(); // le corsie che scrivono smettono (una scrittura alla volta)
    juce::PopupMenu parametersMenu (int lanesId, std::function<bool (const juce::String&)> ticked,
                                    std::function<void (const juce::String&)> chosen);
    void updateAutomationWriting(); // "Scrivi muovendo la manopola": la curva prende il valore della manopola

    static constexpr int automationHeight = 64;
    enum class AutomationDrag { none, point, trim };
    AutomationDrag automationDrag = AutomationDrag::none;
    int dragAutomationTrack = -1, dragAutomationLane = -1, dragPoint = -1;
    std::vector<AutomationPoint> trimOriginal;
    bool automationEditStarted = false;

    // La scrittura in corso: una corsia, o due insieme (BLEND di Sol Pad, X e Y), della stessa traccia
    struct WritePass
    {
        juce::String parameter;
        double start = 0.0;
        std::vector<AutomationPoint> original, points;
    };

    int writingTrackId = -1;
    bool writeStarted = false;
    double lastWriteBeat = 0.0;
    std::vector<WritePass> writePasses;

    // I gruppi: una riga sopra le loro tracce (che si nascondono quando il gruppo è chiuso)
    int groupStartingAt (int index) const; // il gruppo la cui riga sta sopra questa traccia, o -1
    int groupTop (int group) const;
    int groupAt (float y) const;           // la riga di gruppo a quell'altezza, o -1
    juce::Rectangle<int> groupHeaderBounds (int group) const;
    void paintGroup (juce::Graphics& g, int group);
    void showGroupMenu (int group);
    void showGroupDialog (std::vector<int> checkedIds); // Raggruppa...: quali tracce (queste già spuntate) e che nome
    void chooseTrack (int trackId);        // sceglie la traccia senza togliere le altre scelte con Ctrl
    std::vector<int> moreChosen;           // le tracce aggiunte con Ctrl+clic, oltre a quella scelta
    std::unique_ptr<juce::AlertWindow> groupWindow;
    double beatAt (float x) const;
    float xForBeat (double beat) const;
    const Clip* clipAt (int trackIndex, double beat) const;

    enum class DragMode { none, move, resizeStart, resizeEnd };

    DragMode dragModeAt (int trackIndex, const Clip& clip, float x) const;
    static double snapToBarFloor (double beat);
    static double snapLoopEdge (double beat); // alla battuta, con Shift al battito
    void setLoopEdge (bool end, double beat);
    static double snapClip (const Clip& clip, double beat, bool shift);
    bool canPaste() const;
    void restoreDraggedTracks();

    // Operazioni sul clip aperto (selezionato)
    void deleteOpenClip();
    void duplicateOpenClip();
    void splitOpenClip();
    void copyOpenClip();
    void cutOpenClip();
    void pasteClip (double atBeat = -1.0); // -1: dall'inizio della battuta della linea di riproduzione
    bool canSplitOpenClip() const;
    void showClipMenu();
    // Le frecce ‹ › delle take nella fascia del nome di un clip registrato con il loop (vuote se non ci stanno)
    struct TakeArrows { juce::Rectangle<float> previous, label, next; };
    static TakeArrows takeArrowsFor (const Clip& clip, juce::Rectangle<float> clipBounds);
    juce::Rectangle<float> clipBoundsFor (const Clip& clip, int index) const;
    void changeOpenClip (const std::function<void (Clip&)>& change); // annullabile
    void askForName (const juce::String& title, const juce::String& current, std::function<void (juce::String)> onName,
                     const juce::String& prompt = "New name:");

    void openClip (int trackId, int clipId);
    void createClipAt (int trackIndex, double beat);
    void showTrackMenu (int trackId);
    void renameTrack (int trackId);
    void duplicateTracks (std::vector<int> trackIds); // ognuna con la sua copia subito sotto
    void deleteTrack (int trackId);
    void deleteTracks (std::vector<int> trackIds);
    void removeTrackNow (int trackId);
    void unbounceTrack (int trackId); // Torna MIDI: via la traccia audio, riaccesa quella MIDI

    // Trascinamento dalla Libreria
    void updateDrop (const SourceDetails& details);
    void paintDrop (juce::Graphics& g);
    void dropMidi (const juce::File& file, int trackIndex, double beat, bool nameNewTrack = false);
    void placeMidiClip (Clip clip, int trackId, const juce::String& newTrackName);

    void updateScrollBars();
    void clampScroll();
    double playheadPosition() const;
    void selectionChanged();

    AudioEngine& engine;
    OpenClip& openClipRef;

    TimelineView view;
    TimelineRuler ruler { view, engine.transport };
    StructureLane structureLane { engine, view, headerWidth }; // la struttura del brano, sotto il righello (se aperta)
    TempoLane tempoLane { engine, view, headerWidth };         // i cambi di tempo, in fondo sotto le tracce (se aperta)
    PictureLane pictureLane { engine, view, headerWidth };     // il video del brano, sotto la struttura (se c'è e se aperta)
    juce::TextButton addTrackButton { "+ MIDI" };
    juce::TextButton addAudioTrackButton { "+ Audio" };
    juce::ScrollBar horizontalScroll { false };
    juce::ScrollBar verticalScroll { true };
    std::unique_ptr<juce::AlertWindow> renameWindow;

    // Trascinamento di un clip: i clip di tutte le tracce com'erano all'inizio
    DragMode dragMode = DragMode::none;
    std::vector<EditHistory::TrackClips> dragOriginals;
    std::vector<int> draggedTrackIds; // tracce cambiate dal trascinamento
    Clip draggedClip;                 // il clip com'era all'inizio
    int dragTrackIndex = -1;
    int dragCopyId = 0;               // con Ctrl: il numero della copia
    double dragStartBeat = 0.0;
    bool dragChanged = false;

    LibraryPanel::Drag drop;   // quello che sta arrivando dalla Libreria
    int dropTrackIndex = -1;   // -1 = sotto le tracce: una traccia nuova
    double dropBeat = 0.0;
    double dropLength = 4.0;   // lunghezza del clip che creerà il file MIDI
    juce::File dropLengthFile; // il file di cui si conosce già la lunghezza

    // Copia e Taglia dei clip: uno solo o tutti quelli del gruppo, ognuno con la traccia da cui viene (-1: dall'editor
    // audio). Incolla: da una traccia sola sulla traccia scelta; da più tracce ognuno sulla sua, tutti alla stessa
    // distanza fra loro, dall'inizio della battuta della linea di riproduzione
    struct Copied
    {
        int trackId = -1;
        Clip clip;
    };

    std::vector<Copied> clipboard;
    bool clipboardFromManyTracks() const;
    int pasteTrackFor (const Copied& copied) const; // dove va quel clip incollando, -1 se da nessuna parte
    void placeCopiesOnTracks (const std::vector<std::pair<int, Clip>>& clips, double delta, int opened);

    // Più clip insieme: quelli del gruppo si spostano, si accorciano, si dividono e si tolgono tutti insieme (con il
    // bordo violetto). Con più tracce scelte un clic su un clip prende anche quelli delle altre tracce scelte nello
    // stesso tempo; Ctrl+clic su un clip lo aggiunge o lo toglie; "Select from here to the end" prende il resto
    struct ClipRef
    {
        int trackId = -1, clipId = 0;
        bool operator== (const ClipRef& other) const { return trackId == other.trackId && clipId == other.clipId; }
    };

    std::vector<ClipRef> clipGroup;
    std::vector<ClipRef> groupedClips() const;  // quelli del gruppo che ci sono ancora; vuoto se non sono almeno due
    bool inClipGroup (int trackId, int clipId) const;
    void groupClipsAt (int trackId, const Clip& clip); // il clip, più quelli nello stesso tempo sulle altre tracce scelte
    // Consolidate: traccia per traccia i clip del gruppo diventano uno solo (con un solo Annulla); le tracce con un clip
    // solo del gruppo restano com'erano. Sulle tracce audio il suono va in un file nuovo nella cartella Audio del brano
    bool canConsolidate() const;
    void consolidateClips();
    std::optional<Clip> consolidatedAudioClip (const ClipList& clips, const std::vector<int>& ids, juce::String& error);
    void groupToTheEnd();                       // dal clip aperto alla fine del brano, sulle tracce scelte
    std::map<int, std::vector<int>> groupByTrack() const; // traccia → i suoi clip del gruppo
    std::vector<ClipRef> splitTargets() const;  // i clip che Ctrl+E divide al cursore
    void focusTrack (int trackId, bool add);    // diventa la traccia scelta; le altre scelte restano se è fra loro (o con add)
    void dragGroup (const juce::MouseEvent& event); // il trascinamento quando il clip preso è nel gruppo
    bool ctrlClicked = false;                   // Ctrl+clic su un clip senza trascinarlo: entra o esce dal gruppo
    ClipRef openBeforeClick;                    // il clip aperto prima del clic (con Ctrl+clic entra nel gruppo)
    // Il rettangolo: premuto sul vuoto fra le tracce e trascinato, prende i clip che tocca (poi si spostano insieme)
    bool selectingArea = false, areaMoved = false;
    juce::Point<float> areaStart, areaEnd;
    void selectArea();
    std::vector<std::pair<ClipRef, int>> groupCopies; // trascinando il gruppo con Ctrl: ogni clip e il numero della copia
    double cursorBeat = -1.0; // dove Ctrl+E divide il clip
    int cursorTrackId = -1;

    juce::Rectangle<int> headerArea, laneArea;
    int scrollY = 0;
    bool editingEnabled = true;
    double lastPaintedPosition = -1.0;
    int lastPaintedX = 0; // dove è stato disegnato il cursore (le corsie)
    std::vector<float> paintedMeterState; // i meter come sono disegnati nelle intestazioni
    std::vector<float> paintedHeaderState; // muto, solo, armata... come sono disegnati (i meter a parte)

    static constexpr int headerWidth = 180;
    static constexpr int trackHeight = 36;     // la più bassa (e quella di una traccia nuova)
    static constexpr int maxTrackHeight = 240;
    int resizingTrackId = -1, resizeStartHeight = 0; // mentre tiri il bordo sotto del nome di una traccia

    // Trascinando il nome di una traccia la si sposta sopra o sotto le altre
    int movingTrackId = -1, movingTo = -1;
    bool movingTrack = false;
    int dropPositionAt (float y) const; // dove andrebbe la traccia lasciata a quell'altezza
    void moveTrackTo (int trackId, int position);
    void addNewTrackItems (juce::PopupMenu& menu, int belowIndex = -1); // "Nuova traccia MIDI / audio"
    static constexpr int rulerHeight = 20;
    static constexpr int scrollBarSize = 8;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangementView)
};
