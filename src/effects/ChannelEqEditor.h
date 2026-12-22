#pragma once

#include "ChannelEqProcessor.h"
#include "EqLook.h"

// Il pannello del Channel EQ, nello stile del Compressor: in alto il grafico (lo spettro violetto, la curva rossa e i
// tre pallini da trascinare: L e H su e giù, M anche a destra e sinistra; doppio clic: a 0 dB), sotto il pulsante del
// Low cut e le manopole Low, Mid freq, Mid, High e Output; a destra il meter OUT con la freccetta dell'Output.
class ChannelEqEditor final : public juce::AudioProcessorEditor,
                              public juce::SettableTooltipClient,
                              private juce::Timer
{
public:
    explicit ChannelEqEditor (ChannelEqProcessor& processorToShow);
    ~ChannelEqEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

private:
    // Cosa c'è sotto il mouse: un pallino (0 Low, 1 Mid, 2 High), la freccetta dell'Output o il grafico
    enum class Target { none, low, mid, high, outputArrow, graph };

    void timerCallback() override;

    EqLook::Plot plot() const;
    bool analyzerOn() const;
    juce::Point<float> dotPosition (Target dot) const;
    Target targetAt (juce::Point<float> point) const;
    juce::RangedAudioParameter* gainParameter (Target dot) const;
    void setValue (juce::RangedAudioParameter* target, float plainValue);
    void showMenu (Target target);

    ChannelEqProcessor& channelEq;
    FxLook::Knob low, midFrequency, mid, high, output;
    FxLook::Toggle lowCut;
    juce::Rectangle<int> graphArea, outMeter;
    Target hovered = Target::none, dragging = Target::none;
    juce::Point<float> dragOffset;
    EqLook::SpectrumView spectrum;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelEqEditor)
};
