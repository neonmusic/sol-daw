#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <deque>
#include "AudioEngine.h"
#include "SolBridge.h"

// La pagina Riferimento del pannello Dettaglio: il brano di riferimento (trascinato dalla Libreria o scelto
// con Scegli...), la sua forma d'onda con il punto che va con la battuta 1 (un clic lo sposta) e la linea
// che suona, il volume pareggiato e le misure, riferimento contro il tuo pezzo: tempo ("usa" lo mette nel
// brano), tonalità (la tua dalle note), stereo, dinamica e le cinque fasce di energia.
// La pagina fa anche il lavoro di fondo, visibile o no: legge il file che il brano vuole (in sottofondo),
// misura il riferimento (su un thread a parte) e il tuo pezzo mentre suona (gli ultimi 30 secondi),
// e abbassa o alza il riferimento della differenza di volume.
class ReferenceView final : public juce::Component,
                            public juce::DragAndDropTarget,
                            private juce::Timer
{
public:
    explicit ReferenceView (AudioEngine& engineToUse);
    ~ReferenceView() override;

    std::function<void (double bpm)> onUseTempo; // "use 128": il brano prende il tempo del riferimento

    void useFile (const juce::File& file); // un brano nuovo come riferimento (dalla Libreria o da Scegli...)
    void chooseFile();
    void clear();

    // Il riferimento che il brano vuole non c'è sul disco (per l'avviso all'apertura)
    bool isFileMissing() const;

    // Quello che si sa del riferimento e del tuo pezzo, per Sol
    SolBridge::Listening listening() const;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;

    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragEnter (const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropping = false; repaint(); }
    void itemDropped (const SourceDetails& details) override;

private:
    void timerCallback() override;
    void startMeasuring (std::shared_ptr<const AudioSample> sample);
    void setStartFromMouse (float x);
    juce::String volumeText() const;
    void readMix();      // il tuo pezzo dal thread audio: fasce, stereo, picchi
    void updateMixKey(); // la tonalità delle tue note (tracce Sol Drum escluse)
    void paintMeasures (juce::Graphics& g);

    AudioEngine& engine;
    AudioSample::Loader loader;
    juce::File requested;      // il file chiesto al loader (o già letto)
    juce::String loadError;

    // La misura del riferimento, su un thread a parte (un brano di 4 minuti: meno di un secondo)
    struct Measure
    {
        juce::File file;
        std::atomic<bool> done { false }, cancelled { false };
        std::optional<double> lufs;
        Analysis::Measures measures;
    };
    std::shared_ptr<Measure> measure;
    std::optional<double> referenceLufs, mixLufs;
    std::deque<double> mixSteps; // gli ultimi 30 secondi del tuo pezzo, a pezzi da 100 ms
    int ticks = 0;

    std::optional<Analysis::Measures> referenceMeasures;
    std::unique_ptr<Analysis::FrameAnalyser> mixAnalyser;
    double mixAnalyserRate = 0.0;
    std::vector<Analysis::FrameStats> mixFrames; // gli ultimi 30 secondi
    std::vector<float> captureLeft, captureRight;
    Analysis::Balance mixBalance;
    std::optional<Analysis::Key> mixKey;

    juce::TextButton chooseButton { "Choose..." }, clearButton { "Remove" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> headerArea, waveArea, infoArea, measuresArea, useTempoArea;
    bool dropping = false;
    double shownPosition = -2.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceView)
};

// Il pulsante A/B nella barra in alto: "A tuo" o "B rif.". Senza riferimento, B chiede di sceglierne uno.
class ReferenceSwitch final : public juce::Component,
                              public juce::SettableTooltipClient,
                              private juce::Timer
{
public:
    explicit ReferenceSwitch (ReferencePlayer& playerToSwitch);

    std::function<void()> onNoReference; // B senza riferimento: la finestra apre la pagina Riferimento

    void toggle(); // anche da Ctrl+R
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    void timerCallback() override;

    ReferencePlayer& player;
    bool shownListening = false, shownAvailable = false;
};
