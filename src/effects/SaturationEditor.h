#pragma once

#include "SaturationProcessor.h"
#include "FxLook.h"

// Il pannello della Saturation, nello stile degli altri effetti, con l'oblò (lo spunto di Franco): al centro il disegno
// del carattere (la valvola, la bobina, il transistor, l'onda tagliata) nel nostro violetto, che si accende con il
// Drive e con il suono; ai lati DRIVE e BIAS grandi; sotto i quattro caratteri. A destra HARMONICS: le armoniche
// che aggiunge adesso (pari in magenta, dispari in lilla), poi Color, Tone, Mix, Output. Il meter IN, il meter OUT con
// la freccetta dell'Output; sotto Auto gain e "Advanced" che apre il cassetto (Low cut, High cut).
// Tasto destro: i punti di partenza.
class SaturationEditor final : public juce::AudioProcessorEditor,
                               public juce::SettableTooltipClient,
                               private juce::Timer
{
public:
    explicit SaturationEditor (SaturationProcessor& processorToShow);
    ~SaturationEditor() override;

    static constexpr int editorWidth = 820, drawerWidth = 200, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    void showMenu();
    void setDrawerOpen (bool shouldBeOpen);
    bool isDrawerOpen() const { return drawerOpen; }

private:
    enum class Target { none, previousMode, nextMode, outputArrow };

    void timerCallback() override;
    void updateButtons();
    void paintPorthole (juce::Graphics& g);
    void paintCharacter (juce::Graphics& g, SaturationProcessor::Mode mode, juce::Point<float> centre, float light);
    void paintHarmonics (juce::Graphics& g);
    void paintBar (juce::Graphics& g);
    Target targetAt (juce::Point<float> point) const;
    void setValue (const juce::String& id, float plainValue);
    void stepMode (int direction);

    SaturationProcessor& saturation;
    FxLook::Knob drive, bias, color, tone, mix, output, lowCut, highCut;
    FxLook::Toggle autoGain;
    std::array<juce::TextButton, SaturationProcessor::numModes> modeButtons;
    juce::TextButton drawerButton;
    bool drawerOpen = false;

    juce::Rectangle<int> inMeter, outMeter, harmonicsArea, barArea, drawerArea;
    juce::Point<float> portholeCentre { 266.0f, 82.0f };
    static constexpr float portholeRadius = 72.0f;
    Target hovered = Target::none, dragging = Target::none;
    std::array<float, 10> shownHarmonics {};
    float glow = 0.0f, time = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaturationEditor)
};
