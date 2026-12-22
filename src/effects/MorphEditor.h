#pragma once

#include "MorphProcessor.h"
#include "FxLook.h"

// I pezzi di SOL MORPH. Lo schermo: lo spettro che esce scorre da destra a sinistra, rosso finché è il suono vero,
// viola mentre si scioglie. MORPH: la grande manopola verticale, dal centro (il suono com'è) in su verso TEXTURE e in
// giù verso RHYTHM; si trascina, doppio clic la riporta al centro, tasto destro i comandi.
namespace MorphLook
{
    class Spectrum final : public juce::Component,
                           private juce::Timer
    {
    public:
        explicit Spectrum (MorphProcessor& morph);
        void paint (juce::Graphics& g) override;
        void tick() { timerCallback(); } // un passo dello schermo (per le foto dei test)
        void resized() override;

    private:
        void timerCallback() override;
        MorphProcessor& morph;
        juce::Image image;
    };

    class Slider final : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
    {
    public:
        explicit Slider (MorphProcessor& morph);
        ~Slider() override;
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;
        juce::Rectangle<float> track() const;
        void set (float value);

        MorphProcessor& morph;
        juce::RangedAudioParameter* parameter = nullptr;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        float value = 0.0f, dragStart = 0.0f, shownMoved = 0.0f; // shownMoved: dove la porta EVOLVE (l'ultima disegnata)
        bool dragging = false;
    };

    // I 16 passi di RHYTHM: rossi quelli accesi, viola quello che suona; un clic accende o spegne, trascinando si
    // dipinge; tasto destro i disegni pronti e i comandi
    class Steps final : public juce::Component,
                        public juce::SettableTooltipClient,
                        private juce::Timer
    {
    public:
        explicit Steps (MorphProcessor& morph);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;
        int stepAt (juce::Point<int> point) const;

        MorphProcessor& morph;
        std::array<bool, MorphProcessor::numSteps> shown {};
        int playing = -1;
        bool painting = true;
    };

    // La curva di EVOLVE: la forma lungo le battute, il punto dove è adesso; tasto destro i comandi di EVOLVE
    class Evolve final : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
    {
    public:
        explicit Evolve (MorphProcessor& morph);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;

        MorphProcessor& morph;
    };

    // I pulsanti viola GENERATE e RENDER: un clic fa la cosa, il tasto destro apre il suo menu
    class Action final : public juce::Component,
                         public juce::SettableTooltipClient
    {
    public:
        explicit Action (const juce::String& text);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& event) override;
        void mouseUp (const juce::MouseEvent& event) override;

        std::function<void()> onPress, onMenu;

    private:
        juce::String text;
        bool down = false;
    };

    // Un suono nuovo dello stile scelto; gli stili (sceglierne uno ne inventa subito un suono); il menu dei preset
    // (pronti, i miei, Save preset...) sotto button; il testo del pulsante dei preset
    void generateNow (MorphProcessor& morph);
    void addStyleItems (juce::PopupMenu& menu, MorphProcessor& morph);
    void showPresets (juce::Component& button, MorphProcessor& morph);
    juce::String presetButtonText (MorphProcessor& morph);

    // RENDER: tutta la traccia o solo il loop (before: prima di cominciare, per esempio nascondere SOL MORPH grande)
    void addRenderItems (juce::PopupMenu& menu, MorphProcessor& morph, std::function<void()> before);

    // I comandi dei passi (anche nel menu di SOL MORPH): i disegni pronti, a caso, tutti accesi, spenti, spostati
    void addPatternItems (juce::PopupMenu& menu, MorphProcessor& morph);

    // LAB: None e i canali che possono essere Source B; il nome di quello scelto ("none" se nessuno)
    void addLabItems (juce::PopupMenu& menu, MorphProcessor& morph);
    juce::String labSourceName (MorphProcessor& morph);

    // EVOLVE: acceso o spento, quanto è lunga, la forma, che cosa muove
    void addEvolveItems (juce::PopupMenu& menu, MorphProcessor& morph);
}

class MorphWindow;

// Il pannello nella catena degli effetti: i preset, GENERATE, RENDER, lo schermo, MORPH, le manopole di TEXTURE (Soften, Smear, Tune, Key,
// Scale), FREEZE, Mix e Output; OPEN apre SOL MORPH grande, con tutto
class MorphEditor final : public juce::AudioProcessorEditor,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    explicit MorphEditor (MorphProcessor& processorToShow);
    ~MorphEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

    void openBig();
    void showMenu();

private:
    void timerCallback() override; // i nomi sul pulsante dei preset e su quello dello stile

    MorphProcessor& morph;
    MorphLook::Spectrum spectrum;
    MorphLook::Slider slider;
    FxLook::Knob soften, smear, tune, key, scale, grains, mix, output;
    FxLook::Toggle freeze;
    MorphLook::Action generate { "GENERATE" }, render { juce::String::fromUTF8 ("RENDER \xe2\x96\xbe") };
    juce::TextButton presetButton, styleButton;
    juce::TextButton openButton { juce::String::fromUTF8 ("OPEN \xe2\x96\xb8") };
    std::unique_ptr<MorphWindow> window;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphEditor)
};

// SOL MORPH grande, come nell'anteprima approvata (16/12): in alto il nome, i preset, GENERATE e il suo stile, RENDER, Quality; lo schermo largo e MORPH; sotto
// TEXTURE (con i grani), RHYTHM (Rate, Pattern, i 16 passi, Gate, Decay, Pitch, Chance), LAB (Source B, A <-> B,
// Follow); in fondo OUTPUT ed EVOLVE (ON, battute, forma, la curva, che cosa muove, Amount)
class MorphView final : public juce::Component,
                        public juce::SettableTooltipClient,
                        private juce::Timer
{
public:
    explicit MorphView (MorphProcessor& processorToShow);
    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    void timerCallback() override;
    void refreshTexts(); // i nomi sui pulsanti (il preset, lo stile, Quality, Rate, Pattern, Source B, EVOLVE) e la frase di LAB

    MorphProcessor& morph;
    MorphLook::Spectrum spectrum;
    MorphLook::Slider slider;
    FxLook::Knob soften, smear, tune, key, scale, mix, width, output;
    FxLook::Knob grains, grainSize, grainDensity, grainScatter, grainPitch;
    FxLook::Knob rhythmGate, rhythmDecay, rhythmPitch, rhythmChance;
    FxLook::Knob labBlend, labFollow, evolveAmount;
    FxLook::Toggle freeze, reverse, evolveOn;
    MorphLook::Steps steps;
    MorphLook::Evolve evolveCurve;
    MorphLook::Action generate { "GENERATE" }, render { juce::String::fromUTF8 ("RENDER \xe2\x96\xbe") };
    juce::TextButton presetButton, styleButton, qualityButton, rateButton, patternButton, sourceButton, lengthButton, shapeButton, targetButton;
    juce::Rectangle<int> topBar, morphArea, texturePanel, rhythmPanel, labPanel, evolvePanel, outputPanel;
    juce::String labCaption;
};

class MorphWindow final : public juce::DocumentWindow
{
public:
    MorphWindow (MorphProcessor& morph, juce::Component& placeNear);
    ~MorphWindow() override;
    void closeButtonPressed() override { if (onCloseRequested != nullptr) onCloseRequested(); }
    std::function<void()> onCloseRequested;

private:
    MorphView view;
};
