#pragma once

#include "EqProcessor.h"
#include "EqLook.h"

// Il pannello dell'EQ, nello stile del Compressor. A sinistra il grafico: lo spettro violetto del suono che esce, sotto
// ogni banda accesa il suo colore, la curva rossa e i pallini numerati da trascinare (a destra e sinistra la frequenza,
// su e giù il volume; rotellina: Q; doppio clic: piatta; doppio clic sul vuoto: una banda nuova lì; tasto destro:
// tutto il resto). Sotto, le 8 bande in fila: clic per sceglierne una, sul quadratino per accenderla o spegnerla.
// A destra i comandi della banda scelta (tipo, Freq, Gain, Q, pendenza dei tagli, dove lavora, Listen) e il meter OUT
// con la freccetta dell'Output.
class EqEditor final : public juce::AudioProcessorEditor,
                       public juce::SettableTooltipClient,
                       private juce::Timer
{
public:
    explicit EqEditor (EqProcessor& processorToShow);
    ~EqEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    int getSelectedBand() const { return selected; }
    void selectBand (int band);

private:
    class TypeButton;

    // Cosa c'è sotto il mouse
    struct Target
    {
        enum class Kind { none, dot, chip, chipPower, outputArrow, scale, graph } kind = Kind::none;
        int band = -1;
    };

    void timerCallback() override;
    void updateButtons();

    void paintGraph (juce::Graphics& g);
    void paintChips (juce::Graphics& g);
    void paintSide (juce::Graphics& g);

    EqLook::Plot plot() const;
    float scale() const;
    bool analyzerOn() const;
    juce::Point<float> dotPosition (int band) const;
    juce::Rectangle<int> chipArea (int band) const;
    juce::Rectangle<float> scaleButton() const;
    Target targetAt (juce::Point<float> point) const;

    juce::RangedAudioParameter* parameter (const char* name, int band) const;
    void setValue (juce::RangedAudioParameter* target, float plainValue);
    void setBandValue (const char* name, int band, float plainValue) { setValue (parameter (name, band), plainValue); }
    void toggleBand (int band);
    void resetBand (int band);
    void addBandAt (juce::Point<float> point);

    void showBandMenu (int band);
    void showGraphMenu (juce::Point<float> point);

    EqProcessor& eq;
    int selected = 0;
    std::unique_ptr<FxLook::Knob> frequencyKnob, gainKnob, qKnob;
    std::array<std::unique_ptr<TypeButton>, EqFilters::numTypes> typeButtons;
    std::array<juce::TextButton, 3> slopeButtons;
    std::array<juce::TextButton, 5> whereButtons;
    juce::TextButton listenButton { "Listen" }, analyzerButton { "Analyzer" };

    juce::Rectangle<int> graphArea, sideArea, outMeter;
    Target hovered, dragging;
    juce::Point<float> dragOffset;
    EqLook::SpectrumView spectrum;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqEditor)
};
