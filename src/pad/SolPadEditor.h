#pragma once

#include "PadEditView.h"

// Il pannello di Sol Pad nella pagina Strumento: in alto il suono (◀ il nome ▶) ed EDIT, che apre la finestra grande
// con tutto; sotto gli strati, lo schermo dello strato A, il quadrato BLEND, le 8 macro (Dark, Depth, Motion,
// Drift, Air, Space, Shimmer, Freeze) e la tastiera con le rotelle.
class SolPadEditor final : public juce::AudioProcessorEditor,
                           private juce::Timer
{
public:
    explicit SolPadEditor (SolPadProcessor& pad);
    ~SolPadEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void openEdit();

    // EDIT: viola che sfuma nel magenta, ogni tanto ci passa sopra un riflesso
    class EditButton final : public juce::Button
    {
    public:
        EditButton() : juce::Button ("EDIT") {}
        void tick();
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    private:
        int ticks = 0;
        float shimmer = -1.0f;
    };

private:
    void timerCallback() override;

    SolPadProcessor& pad;
    PadEditView::SoundBar soundBar;
    PadGenerateBar generateBar;
    std::vector<std::unique_ptr<PadLayerStrip>> strips;
    PadLook::WaveDisplay display;
    PadLook::BlendPad blend;
    std::vector<std::unique_ptr<PadLook::Knob>> knobs;
    PadLook::Wheel pitchWheel, modWheel;
    PadLook::Keyboard keyboard;
    EditButton editButton;
    std::unique_ptr<PadEditWindow> editWindow;
    juce::Rectangle<float> layersPanel, knobsPanel;
    juce::String lastName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolPadEditor)
};
