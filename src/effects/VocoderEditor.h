#pragma once

#include "VocoderProcessor.h"
#include "FxLook.h"

// Il pannello del Vocoder, come l'Orange: in alto lo schema a blocchi con i fili (MODULATOR, NOTES, SYNTH, BANDS, il
// VOCODER al centro con le bande che si muovono con la voce, CHARACTER, FREEZE · PITCH, FX, OUT; il suono scorre come
// puntini viola sui fili accesi). Un clic su un blocco: sotto le sue manopole (all'apertura il VOCODER: le cose di
// base). Le luci di CHARACTER, FREEZE · PITCH e FX li accendono e li spengono. Tasto destro: tutti i comandi.
class VocoderEditor final : public juce::AudioProcessorEditor,
                            public juce::SettableTooltipClient,
                            private juce::Timer
{
public:
    explicit VocoderEditor (VocoderProcessor& processorToShow);
    ~VocoderEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    enum class Node { modulator, notes, bands, synth, vocoder, character, freezePitch, fx, out };
    static constexpr int numNodes = 9;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();
    void select (Node node);

private:
    void timerCallback() override;
    void updateButtons();
    void paintNode (juce::Graphics& g, Node node);
    void paintVocoder (juce::Graphics& g);
    void paintWire (juce::Graphics& g, std::initializer_list<juce::Point<float>> points, bool active);
    juce::String summary (Node node) const;
    juce::String keyName() const;
    juce::String notesName() const;
    void showKeyMenu (juce::Component* target);
    void showNotesMenu (juce::Component* target);
    void stepPreset (int direction);
    void stepAlgorithm (int direction);

    static juce::Rectangle<float> nodeArea (Node node);
    static juce::String nodeName (Node node);
    static bool hasLight (Node node);
    juce::String lightId (Node node) const;
    std::vector<juce::Component*> controlsOf (Node node);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return vocoder.parameters.getRawParameterValue (id)->load(); }

    VocoderProcessor& vocoder;
    FxLook::Knob modGain, modLowCut, droneNote;
    FxLook::Knob wave1, wave2, tune2, oscMix, unison, detune, cutoff, resonance, synthAttack, synthDecay, synthSustain, synthRelease, glide;
    FxLook::Knob formant, attack, release, mix;
    FxLook::Knob bands, sens, response, unvoiced, hfThru, stereo;
    FxLook::Knob bright, nasal, breath, robot, choir;
    FxLook::Knob pitch;
    FxLook::Knob chorus, reverb, roomSize;
    FxLook::Knob width, outMix, output;
    FxLook::Toggle drone, freeze;
    std::array<juce::TextButton, 2> modulatorButtons;      // This track, Key ▾
    std::array<juce::TextButton, 3> carrierButtons;        // Synth, This track, Key ▾
    std::array<juce::TextButton, 2> pageButtons, modeButtons;
    std::array<juce::TextButton, 3> sizeButtons;
    std::array<juce::TextButton, VocoderProcessor::numAlgorithms> algorithmButtons;
    juce::TextButton notesButton;
    Node chosen = Node::vocoder;
    bool filterPage = false;

    juce::Rectangle<int> screenArea, presetArea;
    float time = 0.0f;

    std::vector<juce::Button*> allButtons();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocoderEditor)
};
