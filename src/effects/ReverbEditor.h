#pragma once

#include "ReverbProcessor.h"
#include "FxLook.h"

// Il pannello del Reverb, nello stile del Compressor e degli EQ. In alto: MOD (Amount, Rate), FREEZE e Color, al
// centro lo "schermo" del modo (il disegno del modo nel nostro violetto, che si accende e respira con la coda; le
// frecce ‹ › cambiano modo, un clic sul nome li mostra tutti) e l'EQ del riverbero (Low cut, High cut). In mezzo le
// manopole: Pre-delay (con Sync: a tempo col brano), Diffusion, SIZE, Width, MIX, Early, DECAY, Low × e High × con la
// frequenza dove cominciano. Sotto, in una riga, cosa sta facendo, e "Open" che apre il cassetto a destra (Drive, Duck,
// Gate e la coda degli ultimi 4 secondi). A destra il meter OUT con la freccetta dell'Output.
// Tasto destro: i punti di partenza, i modi, Freeze.
class ReverbEditor final : public juce::AudioProcessorEditor,
                           public juce::SettableTooltipClient,
                           private juce::Timer
{
public:
    explicit ReverbEditor (ReverbProcessor& processorToShow);
    ~ReverbEditor() override;

    static constexpr int editorWidth = 820, drawerWidth = 372, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    void showMenu();

    bool isDrawerOpen() const { return drawerOpen; }
    void setDrawerOpen (bool shouldBeOpen);

private:
    enum class Target { none, previousMode, nextMode, modeName, outputArrow };

    struct Particle
    {
        float x = 0.0f, y = 0.0f, speed = 0.0f, size = 1.0f, phase = 0.0f;
    };

    void timerCallback() override;
    void updateButtons();

    void paintScreen (juce::Graphics& g);
    void paintShape (juce::Graphics& g, ReverbProcessor::Mode mode, juce::Point<float> centre, float glow);
    void paintEqGraph (juce::Graphics& g);
    void paintBar (juce::Graphics& g);
    void paintDrawer (juce::Graphics& g);
    void paintTail (juce::Graphics& g);
    juce::String summary() const;

    Target targetAt (juce::Point<float> point) const;
    void stepMode (int direction);
    void showModeMenu();
    void setValue (const juce::String& id, float plainValue);

    ReverbProcessor& reverb;
    FxLook::Knob modAmount, modRate, lowCut, highCut, preDelay, preNote, diffusion, size, width, mix, early, decay, lowMult, highMult;
    FxLook::ValueBox lowFreq, highFreq;
    FxLook::Toggle freeze, preSync;
    std::array<juce::TextButton, 3> colorButtons;

    // Il cassetto
    FxLook::Knob driveAmount, duckAmount, duckRelease, gateThreshold, gateHold;
    FxLook::Toggle driveOn, duckOn, gateOn;
    std::array<juce::TextButton, 3> driveTypeButtons;
    std::array<juce::TextButton, 2> driveWhereButtons;
    juce::TextButton drawerButton;
    bool drawerOpen = false;

    juce::Rectangle<int> modWell, screenArea, eqWell, eqGraph, barArea, outMeter, drawerArea, tailArea;
    Target hovered = Target::none, dragging = Target::none;
    std::array<Particle, 48> particles;
    float time = 0.0f, glow = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverbEditor)
};
