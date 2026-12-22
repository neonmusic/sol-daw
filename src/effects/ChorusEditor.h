#pragma once

#include "ChorusProcessor.h"
#include "FxLook.h"

// Il pannello del Chorus (l'anteprima approvata da Franco): a sinistra lo schermo violetto con le voci, pallini che
// si muovono tra sinistra e destra (in orizzontale) e nel ritardo (in verticale), con la scia; in basso nello schermo
// la barra MONO (come suona sommato in mono). Sotto i quattro caratteri, Mono check, Sync, Mix e "Advanced". A destra
// RATE e DEPTH grandi, DELAY e VOICES; sotto WIDTH, MOTION, FEEDBACK, TONE, OUTPUT. Il meter IN, il meter OUT con la
// freccetta dell'Output. Nel cassetto: Low cut e Warmth. Tasto destro: i punti di partenza e tutti i comandi.
class ChorusEditor final : public juce::AudioProcessorEditor,
                           public juce::SettableTooltipClient,
                           private juce::Timer
{
public:
    explicit ChorusEditor (ChorusProcessor& processorToShow);
    ~ChorusEditor() override;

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
    enum class Target { none, outputArrow };

    void timerCallback() override;
    void updateButtons();
    void paintScreen (juce::Graphics& g);
    void setValue (const juce::String& id, float plainValue);
    void chooseMode (int mode);
    void setMonoCheck (bool shouldListenInMono);
    float value (const char* id) const;
    juce::Point<float> voicePosition (const ChorusProcessor::VoiceView& voice) const;

    ChorusProcessor& chorus;
    FxLook::Knob rate, note, depth, delay, voices, width, motion, feedback, tone, output, lowCut, warmth;
    FxLook::ValueBox mix;
    FxLook::Toggle sync;
    std::array<juce::TextButton, ChorusProcessor::numModes> modeButtons;
    juce::TextButton monoButton, drawerButton;
    bool drawerOpen = false;

    juce::Rectangle<int> inMeter, outMeter, screen, drawerArea;
    Target hovered = Target::none, dragging = Target::none;

    static constexpr int trailLength = 24;
    std::array<std::array<juce::Point<float>, trailLength>, ChorusProcessor::maxVoices> trails {};
    float shownCorrelation = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChorusEditor)
};
