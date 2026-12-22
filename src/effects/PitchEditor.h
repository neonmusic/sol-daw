#pragma once

#include <juce_dsp/juce_dsp.h>
#include "PitchProcessor.h"
#include "FxLook.h"

// Il pannello di Pitch, fratello del Lo-fi: in alto le tre schede dei moduli (la luce li accende e li spegne, un clic
// mostra sotto le loro manopole; con Custom il simbolo fra due schede le scambia), sotto lo spettro prima (grigio) e
// dopo (viola): si vede il Pitch che allarga le armoniche in proporzione e il Freq Shift che le sposta tutte della
// stessa quantità. A destra Serial / Parallel / Custom, il display dei punti di partenza, MIX, OUTPUT e PROTECT (le
// luci di quando il Feedback o un picco sono stati tenuti a bada). Tasto destro: tutti i comandi.
class PitchEditor final : public juce::AudioProcessorEditor,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    explicit PitchEditor (PitchProcessor& processorToShow);
    ~PitchEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();
    void select (PitchProcessor::Module module);

private:
    using Module = PitchProcessor::Module;

    void timerCallback() override;
    void updateButtons();
    void paintCard (juce::Graphics& g, int slot, Module module);
    void paintSpectrum (juce::Graphics& g);
    void paintPresets (juce::Graphics& g);
    void paintProtect (juce::Graphics& g);
    juce::String summary (Module module) const;
    juce::String keyName() const;
    void showKeyMenu();

    juce::Rectangle<float> cardArea (int slot) const;
    juce::Rectangle<float> connectorArea (int slot) const;
    bool isOn (Module module) const;
    void swap (int slot);
    void stepPreset (int direction);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return pitch.parameters.getRawParameterValue (id)->load(); }

    PitchProcessor& pitch;
    FxLook::Knob mix, output;
    FxLook::Knob semitones, cents, formant, pitchMix;
    FxLook::Knob shift, shiftFine, shiftStereo, feedback, shiftMix;
    FxLook::Knob ringFrequency, depth, balance, spread, lfoRate, lfoAmount, ringMix;
    FxLook::Toggle keepFormants, sync;
    FxLook::ValueBox syncNote;
    std::array<juce::TextButton, 3> routingButtons;
    std::array<juce::TextButton, 2> modeButtons, directionButtons, octaveButtons;
    std::array<juce::TextButton, PitchShifter::numQualities> qualityButtons;
    std::array<juce::TextButton, PitchProcessor::numRanges> rangeButtons;
    std::array<juce::TextButton, PitchProcessor::numWaves> waveButtons;
    juce::TextButton keyButton;
    Module chosen = Module::pitch;

    juce::Rectangle<int> screenArea, spectrumArea, presetArea, protectArea;

    // Lo spettro, ricalcolato 30 volte al secondo
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> fftData;
    std::array<float, fftSize / 2> shownIn {}, shownOut {};

    std::vector<juce::Button*> allButtons();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchEditor)
};
