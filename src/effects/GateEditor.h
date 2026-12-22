#pragma once

#include "GateProcessor.h"
#include "FxLook.h"

// Il pannello del Gate (l'anteprima approvata da Franco, con lo spunto della sua immagine):
// - lo schermo: quello che il gate sente (la linea grigia) e quello che esce (viola pieno), negli ultimi secondi, con
//   le due soglie da trascinare (OPEN lilla, CLOSE magenta tratteggiata: la differenza è Hysteresis); sotto, la
//   barra di cosa fa il gate (aperto, Hold, si chiude, chiuso) e, con Rhythm, i 16 passi da accendere e spegnere;
// - a destra dello schermo la curva (entra / esce, col gradino) e quanto abbassa adesso;
// - THRESHOLD e RANGE grandi, OUTPUT, poi ATTACK, HOLD, RELEASE e HYSTERESIS (in Expand: RATIO);
// - sotto: Gate / Expand / Duck, Soft / Hard, Key (chi apre il gate), Listen, Mix, Rhythm, Advanced;
// - nel cassetto: il filtro del key (Low cut e High cut, con la curva) e Lookahead.
// Tasto destro: i punti di partenza e tutti i comandi.
class GateEditor final : public juce::AudioProcessorEditor,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    explicit GateEditor (GateProcessor& processorToShow);
    ~GateEditor() override;

    static constexpr int editorWidth = 820, drawerWidth = 200, editorHeight = 236;
    static constexpr float topDb = 0.0f, bottomDb = -80.0f;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

    void showMenu();
    void setDrawerOpen (bool shouldBeOpen);
    bool isDrawerOpen() const { return drawerOpen; }

private:
    enum class Kind { none, outputArrow, openLine, closeLine, step };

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
    void paintCurve (juce::Graphics& g);
    void paintReduction (juce::Graphics& g);
    void paintDrawer (juce::Graphics& g);
    juce::Rectangle<float> plotArea() const;
    juce::Rectangle<float> bandArea() const;
    juce::Rectangle<float> stepBox (int step) const;
    float yFor (float db) const;
    float dbFor (float y) const;
    bool hasCloseLine() const;
    Target targetAt (juce::Point<float> point) const;
    float value (const char* id) const;
    void setValue (const juce::String& id, float plainValue);
    juce::String sourceName() const;
    void showSourceMenu();
    void showPatternMenu();
    void addSourceItems (juce::PopupMenu& menu);

    GateProcessor& gate;
    FxLook::Knob threshold, range, output, attack, hold, release, hysteresis, ratio, keyLow, keyHigh;
    FxLook::ValueBox mix, note, lookahead;
    FxLook::Toggle listen, rhythm;
    std::array<juce::TextButton, GateProcessor::numModes> modeButtons;
    juce::TextButton softButton, hardButton, keyButton, patternsButton, drawerButton;
    std::vector<juce::TextButton*> buttons;
    bool drawerOpen = false;

    juce::Rectangle<int> inMeter, outMeter, screen, curveBox, reductionBox, drawerArea;
    Target hovered, dragging;
    std::vector<GateProcessor::Point> points = std::vector<GateProcessor::Point> (400);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GateEditor)
};
