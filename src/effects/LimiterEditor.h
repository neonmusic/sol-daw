#pragma once

#include "LimiterProcessor.h"
#include "FxLook.h"

// Il pannello del Limiter, nello stile degli altri effetti (con lo spunto di Franco: il grafico grande). Il grafico
// mostra gli ultimi 5 secondi: le punte che entrano (grigio), quello che esce (violetto), la riduzione che scende
// dall'alto (rossa), la loudness (magenta) e il tetto (tratteggiato). Sopra il grafico, in basso, i comandi: Gain;
// Attack, Release (con Auto), Link, Saturate; Ceiling; la loudness in LUFS con i riferimenti (streaming, club).
// A destra il meter della riduzione (GR) e il meter OUT con la freccetta del Ceiling. Tasto destro: i punti di
// partenza, azzera la loudness.
class LimiterEditor final : public juce::AudioProcessorEditor,
                            public juce::SettableTooltipClient,
                            private juce::Timer
{
public:
    explicit LimiterEditor (LimiterProcessor& processorToShow);
    ~LimiterEditor() override;

    static constexpr int editorWidth = 756, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    void showMenu();
    void resetLoudness();

private:
    enum class Target { none, ceilingArrow, wholeSong };

    void timerCallback() override;
    void paintGraph (juce::Graphics& g);
    void paintLoudness (juce::Graphics& g);
    void paintReductionMeter (juce::Graphics& g);
    void paintBar (juce::Graphics& g);
    juce::String summary() const;

    float yFor (float db) const;
    Target targetAt (juce::Point<float> point) const;
    void setValue (const juce::String& id, float plainValue);

    LimiterProcessor& limiter;
    FxLook::Knob gainKnob, attackKnob, releaseKnob, linkKnob, saturateKnob, ceilingKnob;
    FxLook::Toggle autoRelease, truePeak;

    juce::Rectangle<int> graphArea, plotArea, loudnessBox, reductionMeter, outMeter, barArea;
    std::array<juce::Rectangle<int>, 3> controlBoxes;
    Target hovered = Target::none, dragging = Target::none;

    // La loudness: i pezzi da 100 ms dall'inizio (o dall'ultimo azzeramento), la storia per la riga magenta
    std::vector<double> steps;
    float shortTerm = -100.0f, wholeSong = -100.0f;
    static constexpr int loudnessPoints = 150; // 5 secondi a 30 al secondo
    std::array<float, loudnessPoints> loudnessHistory {};
    int loudnessWrite = 0, ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LimiterEditor)
};
