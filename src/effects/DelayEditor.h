#pragma once

#include "DelayProcessor.h"
#include "FxLook.h"

// Il pannello del Delay, nello stile del Reverb. In alto: TIME (Sync, Link, le note 1/16-1/2 con dritta, puntata o
// terzina), lo schermo (le due bobine che girano al passo del tempo, il nastro con la testina e le ripetizioni che si
// consumano, a sinistra e a destra; le frecce ‹ › cambiano carattere, un clic sul nome li mostra tutti), STEREO (Mono,
// Stereo, Ping-pong), DUCK e FREEZE. In mezzo le manopole: TIME, Time R (se non è legato a sinistra), FEEDBACK, Low cut,
// High cut, Wow, Wear, Drive, MIX, Width. Sotto, in una riga, cosa sta facendo. A destra il meter OUT con la freccetta
// dell'Output. Tasto destro: i punti di partenza, i caratteri, Freeze, Sync.
class DelayEditor final : public juce::AudioProcessorEditor,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    explicit DelayEditor (DelayProcessor& processorToShow);
    ~DelayEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    void showMenu();

private:
    enum class Target { none, previousMode, nextMode, modeName, outputArrow };

    void timerCallback() override;
    void updateButtons();

    void paintScreen (juce::Graphics& g);
    void paintReel (juce::Graphics& g, juce::Point<float> centre, float radius, float angle, float light);
    void paintBar (juce::Graphics& g);
    juce::String summary() const;

    Target targetAt (juce::Point<float> point) const;
    void stepMode (int direction);
    void showModeMenu();
    void setValue (const juce::String& id, float plainValue);

    DelayProcessor& delay;
    FxLook::Knob noteLeft, timeLeft, noteRight, timeRight, feedback, lowCut, highCut, wow, wear, drive, mix, width;
    FxLook::Toggle sync, link, duckOn, freeze;
    FxLook::ValueBox duckAmount;
    std::array<juce::TextButton, 4> lengthButtons;
    std::array<juce::TextButton, 3> kindButtons, stereoButtons;

    juce::Rectangle<int> timeWell, screenArea, rightWell, barArea, outMeter, timeRightSlot;
    Target hovered = Target::none, dragging = Target::none;
    float reelAngle = 0.0f, glow = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayEditor)
};
