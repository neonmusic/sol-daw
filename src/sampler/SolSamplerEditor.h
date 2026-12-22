#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class SolSamplerProcessor;

// Pannello del Sol Sampler: nome del campione con "Cambia...", "Load preset" e "Salva preset"; la forma d'onda con
// Inizio, Fine e il Giro da trascinare (e le linee delle note che suonano); i modi Classico e Un colpo,
// Giro, Al contrario, Nota base; le manopole Suono (volume, semitoni, cent), Inviluppo e Filtro.
// Nel modo Fette: le linee delle fette sulla forma d'onda (si spostano, doppio clic aggiunge o toglie),
// Dividi (dai colpi, con la Sensibilità, o in 4/8/16/32 parti) e "Crea clip dalle fette".
// Un campione trascinato dalla Libreria sulla forma d'onda prende il posto di quello di prima.
class SolSamplerEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer
{
public:
    explicit SolSamplerEditor (SolSamplerProcessor& samplerProcessor);
    ~SolSamplerEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class WaveformView;

    void timerCallback() override;
    void updateFileLabel();
    void chooseSample();
    void loadSample (const juce::File& file);
    void loadPresetFile (const juce::File& file);
    void updateModeButtons (int mode);
    void updateDivideButtons (int sliceBy);
    bool inSlicesMode() const;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    SolSamplerProcessor& sampler;

    juce::Label titleLabel, fileLabel, rootLabel;
    juce::TextButton changeButton { "Change..." }, loadPresetButton { juce::String::fromUTF8 ("Load preset \xe2\x96\xbe") }, savePresetButton { "Save preset" };
    std::unique_ptr<WaveformView> waveform;

    juce::TextButton classicButton { "Classic" }, oneShotButton { "One shot" }, slicesButton { "Slices" };
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    juce::TextButton loopButton { "Loop" }, reverseButton { "Reverse" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttachment, reverseAttachment;
    juce::Slider rootSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rootAttachment;

    // Solo nel modo Fette
    juce::TextButton createClipButton { "Clip from slices" }, sliceToEndButton { "To the end" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sliceToEndAttachment;
    juce::Label divideLabel;
    std::array<juce::TextButton, 5> divideButtons; // Dai colpi, 4, 8, 16, 32
    std::unique_ptr<juce::ParameterAttachment> sliceByAttachment;
    juce::Slider sensitivitySlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Label sensitivityLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sensitivityAttachment;

    std::array<Knob, 10> knobs;
    std::array<juce::Rectangle<int>, 3> groupAreas; // Suono, Inviluppo, Filtro

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolSamplerEditor)
};
