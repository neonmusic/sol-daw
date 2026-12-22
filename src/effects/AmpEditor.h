#pragma once

#include "AmpProcessor.h"
#include "FxLook.h"

// Il pannello dell'Amp: in alto i sette amplificatori e i punti di partenza. A sinistra TUBES: la curva delle valvole
// con il Gain di adesso e un punto che ci corre sopra con il suono (e la sua scia), i livelli IN, SAG, OUT. A destra
// CABINET: la cassa con i suoi coni e il microfono da trascinare (destra-sinistra: dal centro al bordo; su-giù:
// lontano o vicino), la cassa da scegliere con le frecce, i tre microfoni. Sotto le manopole. Tasto destro: tutto.
class AmpEditor final : public juce::AudioProcessorEditor,
                        public juce::SettableTooltipClient,
                        private juce::Timer
{
public:
    explicit AmpEditor (AmpProcessor& processorToShow);
    ~AmpEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

    void showMenu();

private:
    void timerCallback() override;
    void updateButtons();
    void paintTubes (juce::Graphics& g);
    void paintCabinet (juce::Graphics& g);
    void stepPreset (int direction);
    void stepCabinet (int direction);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return amp.parameters.getRawParameterValue (id)->load(); }

    // Il cono dove sta il microfono, e il microfono
    juce::Rectangle<float> speakerArea (int index) const;
    juce::Point<float> micPoint() const;

    AmpProcessor& amp;
    FxLook::Knob gain, bass, middle, treble, presence, power, position, distance, mix, output;
    FxLook::Toggle cabinetOn;
    std::array<juce::TextButton, AmpProcessor::numModels> modelButtons;
    std::array<juce::TextButton, AmpProcessor::numMics> micButtons;

    juce::Rectangle<int> tubesArea, cabinetArea, boxArea, cabinetNameArea, presetArea;
    std::array<juce::Point<float>, 10> trail {};   // gli ultimi punti sulla curva, che svaniscono
    float shownIn = 0.0f, shownOut = 0.0f, shownSag = 0.0f, time = 0.0f;
    bool draggingMic = false;
    juce::Point<float> dragStart;
    float startPosition = 0.0f, startDistance = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpEditor)
};
