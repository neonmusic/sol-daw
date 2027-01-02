#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class SolDrumProcessor;
class DrumEngineWindow;

// Pannello di Sol Drum, con la testa rosso scuro degli strumenti "speciali": nome del kit, "Carica kit" e "Salva preset";
// a sinistra i 16 pad (il primo in basso a sinistra, come sulle batterie elettroniche), ognuno con M e S, che
// lampeggiano quando suonano; un clic sul pad lo suona e lo sceglie. Un campione trascinato dalla Libreria su un pad
// prende il posto del suo suono; il tasto destro sul pad: un altro suono di Sol Drum (Sound), ENGINE, carica, svuota,
// torna al suo suono. Load kit: i kit già pronti, i tuoi, un file.
// A destra il pad scelto: la forma d'onda (per un campione con Inizio, Fine, le maniglie rosse di Fade in e Fade out
// e lo zoom; per un suono fatto dal codice la forma del colpo) e le sue manopole, con il gruppo di chiusura in alto.
// Sotto, per tutta la batteria: Volume, Drive, Vel → livello, e in basso a destra ENGINE (il laboratorio per costruire
// i suoni, che ogni tanto luccica).
class SolDrumEditor final : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit SolDrumEditor (SolDrumProcessor& drumProcessor);
    ~SolDrumEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class PadGrid;
    class PadView;
    class EngineButton;

    void timerCallback() override;
    void selectPad (int pad);
    void updatePadControls(); // manopole e pulsanti per quello che suona il pad scelto (808, campione, niente)
    void showKitMenu();
    void openEngine (int pad); // la finestra di ENGINE sul pad (o la porta davanti)
    void loadKitFile (const juce::File& file);
    void showPadMenu (int pad);
    void chooseSampleForPad (int pad);
    void loadSampleOnPad (int pad, const juce::File& file);
    void loadDroppedOnPad (int pad, const juce::var& description); // un campione o un suono di ENGINE trascinato
    void warnAboutMissingSamples();

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setUpKnob (Knob& knob, const juce::String& name);

    SolDrumProcessor& drum;
    int selectedPad = 0;
    juce::String shownPadState; // per accorgersi quando il pad scelto cambia suono
    juce::String currentPadState() const;

    juce::Label titleLabel, kitLabel, padLabel, chokeLabel;
    juce::TextButton loadKitButton { "Load kit" }, savePresetButton { "Save preset" };
    std::unique_ptr<EngineButton> engineButton;
    std::unique_ptr<DrumEngineWindow> engineWindow;
    juce::TextButton reverseButton { "Reverse" }, clearButton { "Clear pad" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> reverseAttachment;
    std::unique_ptr<PadGrid> padGrid;
    std::unique_ptr<PadView> padView;

    // Livello, Pan, Tono (Semitoni), carattere (Cent), Fade in, Decadimento, Taglio, Fade out, Release
    std::array<Knob, 9> padKnobs;
    juce::ComboBox chokeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> chokeAttachment;
    std::array<Knob, 3> kitKnobs;  // Volume, Drive, Vel → livello

    std::unique_ptr<juce::FileChooser> fileChooser;
    juce::Rectangle<int> headerArea, bottomArea, rightArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolDrumEditor)
};
