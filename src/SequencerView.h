#pragma once

#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"

// La pagina Sequencer del pannello Dettaglio: Sol Sequencer della traccia scelta.
// In alto la testa rosso scuro: acceso o spento, gli otto pattern (A-H, quello che si vede è acceso, quello che suona
// ha la lettera viola), la catena dei pattern (Chain), cosa mostrano i quadratini (Note, Velocity, Gate, Chance,
// Repeat, Nudge), Annulla e Ripeti. In mezzo la griglia: una riga per ogni pad di Sol Drum
// (vista Drum) o per ogni nota della scala (vista Notes, con Sol Synth e Sol Sampler), 16 step alla volta. Un clic
// accende o spegne un quadratino (trascinando se ne accendono tanti); negli altri modi anche, ma trascinando in su e in
// giù sul quadratino si cambia il suo valore (Nudge: a destra e a sinistra). La colonna che suona si accende di viola. Il tasto destro dà tutti i comandi: il
// quadratino, la riga (riempire, girare, svuotare, spegnere, sola) e il pattern. Sotto: le pagine (fino a 64 step), quanti
// step, Rate, la scala e Voice (Poly, Mono, Chord: vista Notes) e lo Swing. Sopra di loro la fascia viola di
// Evolution (ogni quante battute, cosa cambia, Amount, Identity, dopo quante generazioni torna a casa), con Generate e
// Variation. Mentre suona, la griglia mostra la generazione che suona: i quadratini cambiati hanno il contorno viola.
// Il chiodo (Pin, tasto destro) protegge un quadratino da Evolution e Variation: un pallino bianco con l'anello viola.
class SequencerView final : public juce::Component,
                            private juce::Timer
{
public:
    explicit SequencerView (AudioEngine& engineToUse);
    ~SequencerView() override;

    enum class Mode { note, velocity, gate, chance, repeat, nudge };

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent& event) override; // il tasto destro sui pattern

    // Print: la clip va messa sulla traccia (o su una copia nuova della traccia, senza clip e senza sequencer). Lo fa
    // la finestra principale, che sa aggiungere clip e tracce con Annulla
    std::function<void (int trackId, Clip clip, bool onNewTrack)> onPrint;

    // Per i test e le foto
    void setMode (Mode newMode);
    void showPage (int newPage);

private:
    class Grid;
    class Ruler;

    StepSequencer* sequencer();       // quello della traccia scelta (nullptr: nessuna, o una traccia audio)
    AudioEngine::Track* track();
    bool drumView();                  // la traccia suona Sol Drum: le righe sono i pad

    void timerCallback() override;
    void refresh();                   // tutto da capo: un'altra traccia, un altro strumento, uno stato nuovo
    void updateControls();
    void centreRows();                // la vista Notes parte dalle note intorno al La 3

    void edit (const std::function<void (Steps::State&)>& change);
    void showStepsMenu();
    void showRateMenu();
    void showScaleMenu();
    void showVoiceMenu();
    void showChainMenu();
    void showEveryMenu();
    void showHomeMenu();
    void showGenerateMenu();
    // ↻: un pattern nuovo dell'ultimo stile scelto (batteria e note ricordano il loro); niente scelto: il menu
    void regenerate();
    void generateDrums (Steps::DrumStyle style, int flavour, juce::uint32 seed);
    void generateLine (Steps::Line line, int flavour, juce::uint32 seed);
    void applyGenerated (const Steps::Pattern& made);
    void updateRegenerateButton();
    void showVariationMenu();
    void showClearMenu();
    void showPrintWindow();
    void showAlsoPlaysMenu();
    void showModeMenu();
    const Steps::Pattern& shownPattern(); // quello che si vede: la generazione che suona, o l'originale
    void showPatternMenu (int index);
    void addRowItems (juce::PopupMenu& menu, int pitch, const juce::String& name);
    void addPatternItems (juce::PopupMenu& menu);
    void audition (int pitch);

    AudioEngine& engine;
    Mode mode = Mode::note;
    int page = 0;
    bool follow = true; // mentre suona, la pagina segue lo step che suona
    bool swingDragging = false;
    int ticks = 0;
    int shownTrackId = -1;
    AudioEngine::InstrumentKind shownKind = AudioEngine::InstrumentKind::synth;

    juce::TextButton powerButton { "Off" }, undoButton { "Undo" }, redoButton { "Redo" };
    std::array<juce::TextButton, Steps::numPatterns> patternButtons;
    std::array<juce::TextButton, 6> modeButtons;
    std::array<juce::TextButton, Steps::maxSteps / Steps::pageSteps> pageButtons;
    juce::TextButton followButton { "Follow" }, stepsButton, rateButton, scaleButton, voiceButton, chainButton;
    int playingPattern = -1; // il pattern che suona adesso (con la catena cambia)
    int shownGeneration = 0; // la generazione di Evolution che suona (0 = l'originale, anche da fermo)

    // La fascia di Evolution
    juce::TextButton evolveButton { "Off" }, everyButton, homeButton, generateButton, variationButton;
    juce::TextButton regenerateButton;
    std::optional<Steps::DrumStyle> lastDrumStyle;
    std::optional<Steps::Line> lastLine;
    int lastFlavour = 0; // la versione scelta (Classic, Half-time...): ↻ ne fa un'altra uguale di quella versione
    std::array<juce::TextButton, 4> kindButtons; // Notes, Velocity, Rhythm, Repeat
    juce::Slider amountKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox },
                 identityKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Label amountLabel, identityLabel, generationLabel;
    bool knobDragging = false;
    juce::Rectangle<int> evolutionArea;
    juce::Label evolutionTitle;

    // Svuotare i pattern; tornare a zero come un sequencer nuovo
    juce::TextButton clearButton, resetButton { "Reset" };

    // Print (scrivere quello che suona come clip, solo se lo chiedi) e Also plays (le note anche su altre tracce)
    class PrintChoices;
    juce::TextButton printButton, alsoPlaysButton;
    std::unique_ptr<juce::AlertWindow> printWindow;

    // Con la Libreria aperta la pagina è stretta: il titolo sparisce, i modi diventano un menu, le fasce in basso
    // vanno a capo
    juce::TextButton modeMenuButton;
    bool showTitle = true;
    juce::Label pageLabel, viewLabel, swingLabel, audioLabel;
    juce::Slider swingKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };

    std::unique_ptr<Grid> grid;
    std::unique_ptr<Ruler> ruler;
    juce::Viewport viewport;
    juce::Rectangle<int> headerArea, bottomArea;

    static constexpr int headerHeight = 32, rulerHeight = 16;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencerView)
};
