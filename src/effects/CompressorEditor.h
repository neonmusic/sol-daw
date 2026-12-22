#pragma once

#include "CompressorProcessor.h"
#include "FxLook.h"

// Il pannello del Compressor, nello stile dell'Utility. Da sinistra:
// - il meter IN con la freccetta della Threshold (si trascina su e giù);
// - il cerchio violetto della riduzione (gain reduction), con la scala intorno;
// - la storia della riduzione negli ultimi 4 secondi e la curva di compressione con il punto del suono di adesso;
// - le manopole e i pulsanti (Auto gain, Peak/RMS, Auto release);
// - il meter OUT con la freccetta dell'Output.
// Sotto, la barra del Sidechain: accesa/spenta, in una riga cosa fa, il pulsante dei preset, e quello che apre il cassetto a destra con
// la sorgente, il punto, Listen, Gain, Mix e l'EQ (tipo di filtro, Freq, Q e la curva sopra il suono della sorgente).
class CompressorEditor final : public juce::AudioProcessorEditor,
                               public juce::SettableTooltipClient,
                               private juce::Timer
{
public:
    explicit CompressorEditor (CompressorProcessor& processorToShow);
    ~CompressorEditor() override;

    static constexpr int mainWidth = 736, drawerWidth = 372, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    bool isDrawerOpen() const { return drawerOpen; }
    void setDrawerOpen (bool shouldBeOpen);

private:
    class TypeButton;
    enum class Arrow { none, threshold, output };

    void timerCallback() override;
    void updateButtons(); // Peak/RMS e il tipo di filtro, come i parametri

    void paintCircle (juce::Graphics& g);
    void paintHistory (juce::Graphics& g);
    void paintCurve (juce::Graphics& g);
    void paintBar (juce::Graphics& g);
    void paintDrawer (juce::Graphics& g);
    void paintEqGraph (juce::Graphics& g);
    void updateSpectrum();

    Arrow arrowAt (juce::Point<float> point) const;
    juce::RangedAudioParameter* parameterFor (Arrow arrow) const;

    void refreshSources();
    juce::String summary() const;

    CompressorProcessor& compressor;
    FxLook::Knob threshold, ratio, attack, release, knee, color, mix, output;
    FxLook::Knob sidechainGain, sidechainMix, eqFrequency, eqQ;
    FxLook::Toggle autoGain, autoRelease, sidechainOn, listen, eqOn;
    juce::TextButton peakButton { "Peak" }, rmsButton { "RMS" }, drawerButton;
    juce::TextButton presetButton; // i preset: di fabbrica, i miei, Salva
    void updatePresetButton();
    std::array<std::unique_ptr<TypeButton>, 4> typeButtons;
    juce::ComboBox sourceBox, tapBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> tapAttachment;

    juce::Rectangle<int> inMeter, outMeter, circleArea, historyArea, curveArea, barArea, drawerArea, eqGraph;
    bool drawerOpen = false;
    int ticks = 0;
    Arrow dragging = Arrow::none, hovered = Arrow::none;
    std::vector<Sidechain::Choice> choices;

    juce::dsp::FFT fft { 11 };
    std::array<float, 4096> fftData {};
    std::array<float, 96> spectrum {}; // il suono della sorgente, in dB, su 96 punti da 20 Hz a 20 kHz

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompressorEditor)
};
