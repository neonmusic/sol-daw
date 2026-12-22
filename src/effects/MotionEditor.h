#pragma once

#include "AutopanProcessor.h"
#include "TremoloProcessor.h"
#include "FxLook.h"

// Il pannello della famiglia Autopan / Tremolo (le anteprime approvate da Franco, con lo spunto delle sue immagini):
// lo stesso schema, con lo schermo che mostra quello che succede davvero (gli ultimi quattro giri, o tutto il Pattern):
// - Autopan: in alto il pallino che mostra dove sta il suono tra L e R, sotto la traiettoria che scorre; con
//   Pattern i 16 passi (un clic: sinistra, centro, destra);
// - Tremolo: la curva del volume con le pulsazioni (sinistra lilla e riempita, destra magenta).
// Sotto: LFO / Pattern e le forme (Autopan) o i quattro caratteri (Tremolo); Sync, Mix, Mono check, Advanced. A
// destra RATE e DEPTH grandi e le manopole dell'effetto. Il meter IN, il meter OUT con la freccetta dell'Output.
// Nel cassetto: Bass center (Autopan) o Low keep (Tremolo). Tasto destro: i punti di partenza e tutti i comandi.
class MotionEditor final : public juce::AudioProcessorEditor,
                           public juce::SettableTooltipClient,
                           private juce::Timer
{
public:
    explicit MotionEditor (MotionEffect& processorToShow);
    ~MotionEditor() override;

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
    enum class Kind { none, outputArrow, shape, step };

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
    void paintPan (juce::Graphics& g, juce::Rectangle<float> plot);
    void paintVolume (juce::Graphics& g, juce::Rectangle<float> plot);
    void paintShapes (juce::Graphics& g);
    juce::Rectangle<float> plotArea() const;
    juce::Rectangle<float> shapeBox (int shape) const;
    juce::Rectangle<float> stepBox (int step) const;
    Target targetAt (juce::Point<float> point) const;
    float value (const char* id) const;
    void setValue (const juce::String& id, float plainValue);
    void usePattern (bool shouldUsePattern);
    void showPatternMenu();
    void setMonoCheck (bool shouldListenInMono);

    MotionEffect& effect;
    const bool isPan;
    FxLook::Knob rate, note, depth, smooth, phase, output, lowKeep;
    std::unique_ptr<FxLook::Knob> width, symmetry, stereo;
    FxLook::ValueBox mix;
    FxLook::Toggle sync;
    juce::TextButton lfoButton, patternButton, patternsButton, monoButton, drawerButton;
    std::array<juce::TextButton, TremoloProcessor::numModes> modeButtons;
    std::vector<juce::TextButton*> buttons;
    bool drawerOpen = false;

    juce::Rectangle<int> inMeter, outMeter, screen, drawerArea;
    Target hovered, dragging;
    std::vector<std::array<float, 2>> points = std::vector<std::array<float, 2>> (300);
    float shownCorrelation = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MotionEditor)
};
