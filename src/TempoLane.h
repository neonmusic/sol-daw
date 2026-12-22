#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "TimelineView.h"

// La corsia TEMPO, in fondo alla vista tracce (sotto tutte le tracce, ferma quando scorrono): a sinistra TEMPO con il tempo dell'inizio, a destra la linea
// rossa dei BPM lungo il brano (TempoMap). Tutto col mouse: un clic sulla corsia (anche sulla linea) mette un punto, a
// cui si arriva piano piano dal punto prima (la rampa; il salto è nel tasto destro); trascinando un punto in su o in
// giù cambia i BPM e di lato si sposta (Shift: a sedicesimi), trascinando la linea fra due punti si alza o si abbassa
// quel tratto, il doppio clic su un punto lo toglie (sul primo chiede il numero), il bordo in alto si tira per alzare la corsia. Tasto
// destro su un punto: scrivere il tempo, rampa o salto, toglierlo; sulla corsia: aggiungere un cambio, togliere tutti
// i cambi, nascondere. Il video non si muove mai (vive in secondi): si spostano le battute sotto di lui.
class TempoLane final : public juce::Component,
                        public juce::TooltipClient
{
public:
    TempoLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse);

    static constexpr int defaultHeight = 56, minimumHeight = 48, maximumHeight = 240; // si tira dal bordo in alto

    std::function<void()> onLayoutChanged; // aperta o chiusa: la vista si ridispone
    std::function<void()> onTempoChanged;  // la linea è cambiata: la casella BPM, il righello, il video
    std::function<double()> getPlayhead;   // la linea di ascolto (negativa = nessuna)
    std::function<bool()> canEdit;         // durante la registrazione: solo guardare

    void show();
    void hide();

    // Un cambio di tempo al battito beat (dalla casella BPM o dal righello): un salto al tempo che c'è lì
    void addChangeAt (double beat);

    // Dal Tracker (T nella colonna FX): un salto a bpm al battito beat (se c'è già un punto lì, cambia i suoi BPM),
    // oppure il punto a quel battito tolto
    void setChange (double beat, double bpm, bool remember);

    // Tutta la linea nuova (la fase 3: una battuta sul taglio del video), con un passo di Annulla; la corsia si apre
    void setPoints (std::vector<TempoMap::Point> newPoints);
    void removeChangeAt (double beat);

    void undo();
    void redo();

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    juce::String getTooltip() override;

private:
    using Point = TempoMap::Point;

    struct Hit
    {
        int point = -1;   // un punto (il quadratino)
        int segment = -1; // la linea dopo quel punto (fino al seguente)
    };

    std::vector<Point> points() const { return engine.transport.getTempoMap()->getPoints(); }
    bool editable() const { return canEdit == nullptr || canEdit(); }

    // I BPM in alto e in basso nella corsia (fermi mentre trascini)
    juce::Range<double> range() const;
    float xForBeat (double beat) const;
    double beatAtX (float x) const;
    float yForBpm (double bpm) const;
    double bpmAtY (float y) const;
    Hit hitAt (juce::Point<float> position) const;

    // Mette la linea nuova (subito, si sente mentre suona); remember: un passo di Annulla
    void apply (std::vector<Point> newPoints, bool remember);
    void remember();

    void showPointMenu (int index);
    void showLaneMenu (double beat, double bpm);
    void askTempo (int index);
    void setRamp (int index, bool ramp);
    void removePoint (int index);

    AudioEngine& engine;
    const TimelineView& view;
    const int headerWidth;

    Hit hovered, dragging;
    std::vector<Point> dragBefore;
    juce::Range<double> dragRange;
    bool dragMoved = false;
    bool resizing = false;
    int resizeStart = 0;
    std::vector<TempoMap> undoStack, redoStack;
    std::unique_ptr<juce::AlertWindow> tempoWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoLane)
};
