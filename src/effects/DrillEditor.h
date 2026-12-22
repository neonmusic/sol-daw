#pragma once

#include "DrillProcessor.h"
#include "FxLook.h"

// Il pannello del Drill: in alto i punti di partenza, GENERATE (un altro schema), Same every bar / Evolves, PRINT (la
// traccia con il Drill in audio, su una traccia nuova sotto, e questa continua a suonare: tutta o solo il loop) e DRILL NOW (tenuto premuto
// trapana ogni passo). A sinistra lo schema di due battute: i passi della griglia, i trapani colorati
// (Repeat rosso con le ripetizioni che si infittiscono, Reverse viola, Tape stop arancio che frena, Scatter rosa a
// pezzi) e la linea viola con la scia. A destra WHEN (Chance, Grid, Length, Variety, Mix) e WHAT (Repeat, Ramp,
// Pitch, Decay, Reverse, Tape, Scatter). Tasto destro: tutti i comandi.
class DrillEditor final : public juce::AudioProcessorEditor,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    explicit DrillEditor (DrillProcessor& processorToShow);
    ~DrillEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    static juce::Colour colourOf (DrillProcessor::Action action);

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();
    void showPrintMenu();

private:
    // GENERATE (viola) e DRILL NOW (si tiene premuto)
    class ActionButton final : public juce::Component,
                               public juce::SettableTooltipClient
    {
    public:
        ActionButton (const juce::String& text, juce::Colour accent, bool hold);

        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& event) override;
        void mouseUp (const juce::MouseEvent& event) override;

        std::function<void()> onPress, onRelease;
        bool lit = false;

    private:
        juce::String text;
        juce::Colour accent;
        bool hold = false, down = false;
    };

    void timerCallback() override;
    void updateButtons();
    void paintLane (juce::Graphics& g, juce::Rectangle<float> area);
    void paintEvent (juce::Graphics& g, const DrillProcessor::Event& event, juce::Rectangle<float> box, double stepBeats, bool playing);
    void stepPreset (int direction);
    void addPrintItems (juce::PopupMenu& menu);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return drill.parameters.getRawParameterValue (id)->load(); }

    DrillProcessor& drill;
    FxLook::Knob chance, grid, length, variety, mix;
    FxLook::Knob repeat, ramp, pitch, decay, reverse, tape, scatter;
    ActionButton generateButton, printButton, drillNowButton;
    juce::TextButton sameButton, evolvesButton;

    juce::Rectangle<int> screenArea, presetArea;
    std::vector<float> trail; // le ultime posizioni della linea
    double lastBeat = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrillEditor)
};
