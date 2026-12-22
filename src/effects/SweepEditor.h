#pragma once

#include "SweepEffect.h"
#include "FxLook.h"

// Il pannello della famiglia Phaser / Flanger (le anteprime approvate da Franco, con lo spunto delle sue immagini): lo
// schermo con la curva a tacche che si muove (sinistra lilla, destra magenta), la scia, il numero grande a destra
// (le tacche del Phaser, il ritardo del Flanger) e la barra MONO; sotto Endless Rise / Fall (e Through zero nel
// Flanger), Mono check, Mix, Advanced. Al centro la manopola grande e le due piccole dell'effetto. A destra la
// MODULAZIONE in due linguette con la lucina: LFO (la forma disegnata con il pallino che ci corre sopra, tre forme,
// Sync, Rate, Depth, Stereo, Phase) ed ENVELOPE (Amount, Sense, Attack, Release). Nel cassetto: Low cut, Warmth,
// Auto gain. Tasto destro: i punti di partenza e tutti i comandi.
class SweepEditor final : public juce::AudioProcessorEditor,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    explicit SweepEditor (SweepEffect& processorToShow);
    ~SweepEditor() override;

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
    void showTab (int tab);

private:
    enum class Kind { none, outputArrow, tab, led, shape };

    struct Target
    {
        Kind kind = Kind::none;
        int index = 0;

        bool operator== (const Target& other) const { return kind == other.kind && index == other.index; }
        bool operator!= (const Target& other) const { return ! (*this == other); }
    };

    void timerCallback() override;
    void updateButtons();
    void paintScreen (juce::Graphics& g);
    void paintModulation (juce::Graphics& g);
    juce::Path curvePath (double value) const;
    Target targetAt (juce::Point<float> point) const;
    float value (const char* id) const;
    void setValue (const juce::String& id, float plainValue);
    void setEndless (int which);
    void setMonoCheck (bool shouldListenInMono);

    // Lo schermo: le frequenze in orizzontale (fino al numero grande), da +12 a -36 dB in verticale
    juce::Rectangle<float> plotArea() const;
    float xForHz (double hz) const;
    double hzForX (float x) const;
    float yForDb (float db) const;

    SweepEffect& effect;
    const SweepEffect::Look looks;
    FxLook::Knob mainKnob, smallKnob, feedbackKnob;
    FxLook::Knob rate, note, depth, stereo, phase;
    FxLook::Knob envAmount, envSense, envAttack, envRelease;
    FxLook::Knob lowCut, warmth;
    FxLook::ValueBox mix;
    FxLook::Toggle sync, autoGain;
    std::unique_ptr<FxLook::Toggle> throughZero;
    juce::TextButton riseButton, fallButton, monoButton, drawerButton;
    bool drawerOpen = false;
    int tab = 0;

    juce::Rectangle<int> inMeter, outMeter, screen, modulationArea, previewArea, drawerArea;
    Target hovered, dragging;

    std::array<float, 10> trail {};
    float shownCorrelation = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SweepEditor)
};
