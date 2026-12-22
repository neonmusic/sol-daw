#pragma once

#include "ResonatorProcessor.h"
#include "FxLook.h"

// Il pannello del Resonator: in alto i tre modi (Strings, Body, Spectral) e i punti di partenza; lo schermo mostra
// quello che suona (le cinque corde che vibrano, l'oggetto con i suoi modi, le note dello spettro); a destra NOTES
// (Fixed: le manopole; Notes ▾: una traccia MIDI). Sotto le sei manopole del modo e le quattro di sempre (Input,
// Mix, Width, Output). Tasto destro: tutti i comandi.
class ResonatorEditor final : public juce::AudioProcessorEditor,
                              public juce::SettableTooltipClient,
                              private juce::Timer
{
public:
    explicit ResonatorEditor (ResonatorProcessor& processorToShow);
    ~ResonatorEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();

private:
    using Mode = ResonatorProcessor::Mode;

    void timerCallback() override;
    void updateControls();
    void paintStrings (juce::Graphics& g, juce::Rectangle<float> area);
    void paintBody (juce::Graphics& g, juce::Rectangle<float> area);
    void paintSpectral (juce::Graphics& g, juce::Rectangle<float> area);
    void paintNotes (juce::Graphics& g);
    juce::String notesName() const;
    void showNotesMenu (juce::Component* target);
    void stepPreset (int direction);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return resonator.parameters.getRawParameterValue (id)->load(); }
    std::vector<juce::Component*> knobsOf (Mode mode);

    ResonatorProcessor& resonator;
    FxLook::Knob root, chord, decay, bright, pluck, spread;
    FxLook::Knob object, tune, bodyDecay, material, hit, inharm;
    FxLook::Knob key, scale, spectralDecay, focus, shimmer, blur;
    FxLook::Knob inputCut, mix, width, output;
    FxLook::Toggle freeze;
    std::array<juce::TextButton, ResonatorProcessor::numModes> modeButtons;
    juce::TextButton fixedButton, notesButton;

    juce::Rectangle<int> screenArea, sideArea, presetArea;
    std::array<float, 128> caps {};   // Spectral: i segni in cima alle note scendono piano
    float time = 0.0f;
    int shownMode = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ResonatorEditor)
};
