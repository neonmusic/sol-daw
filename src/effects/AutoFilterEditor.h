#pragma once

#include "AutoFilterProcessor.h"
#include "EqLook.h"
#include "FxLook.h"

// Il pannello dell'Auto Filter (l'anteprima approvata da Franco): a sinistra lo schermo violetto con lo spettro, la
// curva del filtro che si muove (con la scia di dove è passata) e il pallino da trascinare (destra-sinistra: Cutoff,
// su-giù: Resonance); sotto il tipo e la pendenza, Auto gain, Mix e "Advanced". Al centro CUTOFF grande, RES, DRIVE e
// Clean/Warm. A destra le tre sorgenti del movimento in linguette (LFO, ENVELOPE, RHYTHM), ognuna con la sua lucina
// (accesa/spenta), e la striscia MOVEMENT con il movimento di tutte insieme. Il meter IN, il meter OUT con la
// freccetta dell'Output. Nel cassetto: Movement range e Restart on play. Tasto destro: tutti i comandi.
class AutoFilterEditor final : public juce::AudioProcessorEditor,
                               public juce::SettableTooltipClient,
                               private juce::Timer
{
public:
    explicit AutoFilterEditor (AutoFilterProcessor& processorToShow);
    ~AutoFilterEditor() override;

    static constexpr int editorWidth = 820, drawerWidth = 200, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    void showMenu();
    void setDrawerOpen (bool shouldBeOpen);
    bool isDrawerOpen() const { return drawerOpen; }
    void showTab (int tab);

private:
    enum class Kind { none, screen, dot, outputArrow, tab, led, shape, steps };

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
    void paintSources (juce::Graphics& g);
    void paintMovement (juce::Graphics& g, juce::Rectangle<float> area);
    void paintShapes (juce::Graphics& g);
    void paintSteps (juce::Graphics& g);
    Target targetAt (juce::Point<float> point) const;
    float value (const char* id) const;
    void setValue (const juce::String& id, float plainValue);
    void setStepAt (juce::Point<float> point);
    void showSourceMenu();
    juce::String sourceName() const;

    // Lo schermo: le frequenze in orizzontale, i dB (da +24 a -54) in verticale
    float xForHz (double hz) const;
    double hzForX (float x) const;
    float yForDb (float db) const;
    juce::Point<float> dotPosition() const;

    AutoFilterProcessor& filter;
    FxLook::Knob cutoff, resonance, drive;
    FxLook::Knob lfoNote, lfoHz, lfoAmount, lfoSpread, lfoSmooth;
    FxLook::Knob envAmount, envAttack, envRelease, envSense;
    FxLook::Knob rhythmNote, rhythmGlide, rhythmAmount, rhythmSwing;
    FxLook::Knob rangeFrom, rangeTo;
    FxLook::ValueBox mix;
    FxLook::Toggle autoGain, lfoSync, restart;
    std::array<juce::TextButton, AutoFilterProcessor::numTypes> typeButtons;
    std::array<juce::TextButton, AutoFilterProcessor::numSlopes> slopeButtons;
    std::array<juce::TextButton, 2> characterButtons;
    juce::TextButton drawerButton, sourceButton;
    std::vector<juce::TextButton*> buttons; // quelli con il nostro aspetto
    bool drawerOpen = false;
    int tab = 0;

    juce::Rectangle<int> inMeter, outMeter, screen, sourcesArea, movementArea, stepsArea, drawerArea;
    Target hovered, dragging;
    juce::Point<float> dragStart;
    float startResonance = 0.0f;
    int lastStep = -1;

    EqLook::SpectrumView spectrum;
    std::array<float, 10> trail {};       // dove è stato il taglio negli ultimi giri del timer
    std::vector<float> movementPoints = std::vector<float> (480, 1000.0f);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFilterEditor)
};
