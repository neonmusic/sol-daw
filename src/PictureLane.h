#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "TimelineView.h"
#include "AudioSample.h"
#include "AudioClips.h"
#include "Video.h"

// La corsia PICTURE, sotto la struttura nella vista tracce: il video del brano come una pellicola, un fotogramma
// accanto all'altro (quelli piccoli della copia leggera), con i tagli di scena in ambra (CUT 1, CUT 2...) e la linea di
// ascolto. A sinistra il nome, la misura e i fotogrammi al secondo; mentre FFmpeg prepara la copia, la barra.
// Il montaggio leggero: il video si taglia in pezzi (Split), e ogni pezzo si sposta trascinandolo (libero; con Shift
// al battito), si accorcia dai bordi, ha le sue dissolvenze (le maniglie bianche negli angoli in alto: dal nero e verso
// il nero) e si toglie; un pezzo sopra quello prima fa la dissolvenza incrociata (la X viola). Ogni pezzo ha la sua
// velocità (rallentato o accelerato, con l'etichetta 50%, 200%...). Annulla e Ripeti nel
// menu. Tasto destro: tutto questo, e importare un altro video, dove comincia, l'audio del video come traccia guida
// (che segue il montaggio da sola), il MONITOR, l'esportazione, nascondere la corsia, togliere il video.
class PictureLane final : public juce::Component,
                          public juce::TooltipClient,
                          private juce::Timer
{
public:
    PictureLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse);
    ~PictureLane() override;

    static constexpr int minimumHeight = 64, maximumHeight = 320; // l'altezza si tira dal bordo in basso (Picture::laneHeight)

    std::function<void()> onLayoutChanged; // aperta, chiusa, tolta: la vista si ridispone
    std::function<double()> getPlayhead;   // la linea di ascolto in battiti (negativa = nessuna)
    std::function<bool()> canEdit;         // durante la registrazione: solo guardare
    std::function<void()> onImportRequested; // "Import video...": la finestra principale apre la scelta del file
    std::function<void()> onShowMonitor;     // "Show the monitor" (o doppio clic): la finestra del MONITOR
    std::function<void()> onExportRequested; // "Export video with the mix..."
    std::function<void (std::vector<TempoMap::Point>)> onSetTempo; // "Land bar N on the cut": la corsia TEMPO nuova

    // "Import its audio as a guide track": FFmpeg estrae l'audio del video; la vista tracce fa la traccia guida
    void importAudio();
    std::function<void (std::shared_ptr<const AudioSample>)> onGuideAudioReady;

    // La clip guida (Video::guideClipName) allo stesso punto del video, lunga quanto il suo audio al BPM di adesso.
    // Lo fa da sola quando cambiano il BPM o l'inizio del video; true se c'è una clip guida
    bool alignGuide();

    // Un video nuovo (prende il posto di quello di prima): controlla FFmpeg, lo legge e prepara la copia leggera
    void importVideo (const juce::File& file);

    // Dopo aver aperto un brano (o quando la vista si rifà): ritrova, o prepara, la copia leggera del suo video. Se la
    // sta già preparando, continua
    void refresh();

    bool isPreparing() const { return preparation != nullptr; }

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void resized() override;

    // Il montaggio (anche per i test): tagliare un pezzo in quel punto del brano; annullare e ripetere
    bool splitAt (double songSeconds);
    bool canUndo() const { return ! undoStack.empty(); }
    void undo();
    void redo();
    juce::String getTooltip() override;

private:
    Video::Picture& picture() { return engine.picture; }
    // Le battute e i secondi del brano, con i cambi di tempo (il video vive in secondi)
    double secondsAt (double beat) const { return engine.transport.secondsAt (beat); }
    double beatAt (double songSeconds) const { return engine.transport.beatAt (songSeconds); }
    float xForSeconds (double songSeconds) const; // nel componente
    double secondsAtX (float x) const;
    bool editable() const { return canEdit == nullptr || canEdit(); }

    void startPreparation();
    void prepared (bool ok, const juce::String& error);
    void showMenu();
    void timerCallback() override;

    AudioEngine& engine;
    const TimelineView& view;
    const int headerWidth;

    Video::Thumbnails thumbnails { Video::Picture().laneHeight - 8 };

    // La barretta degli attrezzi, in basso a sinistra: forbice, dissolvenze, cancella, Annulla, Ripeti, MONITOR
    class Tool;
    enum class Action { split, fadeIn, fadeOut, dissolve, speed, remove, undo, redo, monitor };
    std::vector<std::unique_ptr<Tool>> tools;
    void use (Action action);

    // La velocità di un pezzo (tasto destro → Speed, il contachilometri, Alt + il bordo destro): 25%... 200% o un'altra,
    // e se l'audio guida di quel pezzo la segue o tace
    juce::PopupMenu speedMenu (int piece);
    void setSpeed (int piece, double speed);
    void askSpeed (int piece);
    std::unique_ptr<juce::AlertWindow> speedWindow;
    int targetPiece() const; // quello scelto, o quello sotto la linea di ascolto
    bool resizing = false;
    int resizeStart = 0;
    std::unique_ptr<Video::Preparation> preparation;
    juce::File preparingFile, shownFolder; // il video che si sta preparando; la cartella dei fotogrammi mostrati
    void showFolder (const juce::File& cacheFolder);
    juce::String problem; // quello che non va (file sparito, FFmpeg che manca...), scritto nella corsia

    // Cosa c'è sotto il mouse: quale pezzo e quale sua parte
    enum class Part { none, body, leftEdge, rightEdge, fadeIn, fadeOut };

    struct Hit
    {
        int piece = -1;
        Part part = Part::none;
    };

    Hit hitAt (juce::Point<float> position) const;
    juce::Rectangle<float> pieceArea (const Video::Piece& piece) const;
    void edit (std::vector<Video::Piece> pieces); // una modifica che si può annullare
    void remember();                              // com'era prima di una modifica (Annulla)
    void paintPieces (juce::Graphics& g, juce::Rectangle<float> strip, juce::Rectangle<float> lane);
    juce::String guideSignature() const;

    bool gettingAudio = false;
    Hit dragging;                          // il pezzo che si trascina e da dove
    std::vector<Video::Piece> dragBefore;  // i pezzi com'erano all'inizio del trascinamento
    Video::Picture dragUndo;
    bool dragMoved = false;
    int selected = -1;                     // il pezzo scelto (contorno viola)
    std::vector<Video::Picture> undoStack, redoStack;
    juce::String alignedSignature;         // come era allineata la traccia guida l'ultima volta

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PictureLane)
};
