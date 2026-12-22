#pragma once

#include "DrumBusProcessor.h"
#include "FxLook.h"

// Il pannello del Drum Bus, nello stile degli altri effetti (dal Drumstressor lo schermo con i colpi che scorrono e
// il GR accanto): a sinistra lo schermo (quello che entra in grigio, quello che esce in viola, la riga magenta della
// riduzione, una tacca per ogni colpo), poi i meter IN, GR, OUT e le barre di PUNCH, BODY e DRIVE (quello che fanno
// adesso). Al centro GLUE grande, con l'anello che si accende a ogni colpo (il groove). A destra Clean, Punch,
// Vintage, i punti di partenza, Auto gain e "Advanced" (il cassetto: Ratio, Attack, Release, Knee, Makeup, Key HPF,
// Peak/RMS, Auto release, Boom tune). Sotto le otto manopole. Tasto destro: tutti i comandi.
class DrumBusEditor final : public juce::AudioProcessorEditor,
                            public juce::SettableTooltipClient,
                            private juce::Timer
{
public:
    explicit DrumBusEditor (DrumBusProcessor& processorToShow);
    ~DrumBusEditor() override;

    static constexpr int editorWidth = 820, drawerWidth = 260, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();
    void setDrawerOpen (bool shouldBeOpen);
    bool isDrawerOpen() const { return drawerOpen; }

private:
    void timerCallback() override;
    void updateButtons();
    void paintScreen (juce::Graphics& g);
    void paintMeters (juce::Graphics& g);
    void paintRing (juce::Graphics& g);
    void setValue (const juce::String& id, float plainValue);
    float value (const char* id) const { return drumBus.parameters.getRawParameterValue (id)->load(); }

    DrumBusProcessor& drumBus;
    FxLook::Knob glue, punch, body, drive, boom, air, width, mix, output;
    FxLook::Knob ratio, attack, release, knee, makeup, keyHpf;
    FxLook::ValueBox boomTune;
    FxLook::Toggle autoGain, autoRelease;
    std::array<juce::TextButton, DrumBusProcessor::numCharacters> characterButtons;
    juce::TextButton pointsButton, drawerButton, peakButton, rmsButton;
    bool drawerOpen = false;

    juce::Rectangle<int> screenArea, metersArea, shapeArea, drawerArea;
    juce::Point<float> ringCentre { 610.0f, 70.0f };
    static constexpr float ringInner = 44.0f, ringOuter = 51.0f;
    int seenHits = 0;
    float pulse = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBusEditor)
};
