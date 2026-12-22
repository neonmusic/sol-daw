#pragma once

#include "PadLook.h"
#include "../ZoomHost.h"

// La riga di uno strato (A Wave, B Analog, C Texture, D Depth): la luce di accensione, il nome, M (spento) e S (da
// solo), la barra del volume da trascinare. Un clic sul nome lo sceglie (il pannello grande mostra lui)
class PadLayerStrip final : public juce::Component,
                            public juce::SettableTooltipClient,
                            private juce::Timer
{
public:
    PadLayerStrip (SolPadProcessor& pad, int layer);

    void setSelected (bool shouldBeSelected) { selected = shouldBeSelected; repaint(); }
    std::function<void (int layer)> onSelect;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    static const juce::StringArray& names(); // "A · Wave", "B · Analog"...
    static juce::String prefixOf (int layer) { return juce::String::charToString ((juce::juce_wchar) ('a' + layer)); }

private:
    void timerCallback() override { repaint(); }
    juce::Rectangle<float> ledArea() const, muteArea() const, soloArea() const, barArea() const;
    void showMenu();

    SolPadProcessor& pad;
    int layer;
    bool selected = false, draggingLevel = false;
};

// Le idee: lo stile (per GENERATE), GENERATE, MUTATE e quanto muta (Amount, solo nella vista grande)
class PadGenerateBar final : public juce::Component
{
public:
    PadGenerateBar (SolPadProcessor& pad, bool withAmount);
    void resized() override;

    std::function<void()> onSoundChanged;

private:
    void refreshStyle();

    SolPadProcessor& pad;
    PadLook::BoxButton styleButton;
    PadLook::GlowButton generateButton { "GENERATE", true }, mutateButton { "MUTATE", false };
    juce::Slider amount { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    bool showAmount;
};

// EVOLVE nella vista EDIT (la seconda scheda di MOTION): accesa, quanto dura, la forma, quando riparte, la curva, e i
// quattro bersagli con quanto li sposta
class PadEvolvePanel final : public juce::Component
{
public:
    explicit PadEvolvePanel (SolPadProcessor& pad);
    void resized() override;

private:
    PadLook::Toggle on;
    PadLook::ChoiceBox length, shape, start;
    PadLook::EvolveDisplay display;
    std::vector<std::unique_ptr<PadLook::ChoiceBox>> targets;
    std::vector<std::unique_ptr<PadLook::Knob>> amounts;
};

// SIMPLE: per suonare e colorare il pad senza entrare negli strati. L'onda grande che suona, il quadrato BLEND, le 8
// macro (con due parole sotto su che cosa fanno), la barra di EVOLVE e la tastiera
class PadSimpleView final : public juce::Component
{
public:
    explicit PadSimpleView (SolPadProcessor& pad);
    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    PadLook::WaveDisplay display;
    PadLook::BlendPad blend;
    std::vector<std::unique_ptr<PadLook::Knob>> macros;
    std::vector<std::unique_ptr<juce::Label>> captions;
    PadLook::Toggle evolveOn;
    PadLook::EvolveDisplay evolve;
    PadLook::ChoiceBox evolveLength, chord;
    PadLook::Toggle hold;
    PadLook::Wheel pitchWheel, modWheel;
    PadLook::Keyboard keyboard;
    juce::Rectangle<float> macrosPanel;
};

// La vista grande di Sol Pad (EDIT), come nell'anteprima: in alto il nome del suono con ◀ ▶ e il meter; a sinistra gli
// strati e il quadrato BLEND; poi VOICE, UNISON e CHORD; al centro lo strato scelto (lo schermo, le sue manopole e
// l'elenco delle sue tabelle o onde); a destra FILTER, AMP ed EFFECTS; sotto MOTION (i due LFO) e la tastiera con le
// rotelle.
class PadEditView final : public juce::Component,
                          private juce::Timer
{
public:
    explicit PadEditView (SolPadProcessor& pad);
    ~PadEditView() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void selectLayer (int layer);
    void showSimple (bool shouldShowSimple);

    class SoundBar;
    class LayerBrowser;
    class LfoUnit;
    class EffectRow;

private:
    void timerCallback() override;
    void refreshVisibility();

    SolPadProcessor& pad;
    PadLook::Chip simpleButton { "SIMPLE" }, editButton { "EDIT" }, lfoTab { "LFO 1-2" }, evolveTab { "EVOLVE" };
    std::unique_ptr<PadSimpleView> simpleView;
    std::unique_ptr<PadEvolvePanel> evolvePanel;
    bool simple = false;
    int motionTab = 0;
    std::unique_ptr<SoundBar> soundBar;
    std::unique_ptr<PadGenerateBar> generateBar;
    std::unique_ptr<PadLook::Meter> meter;
    std::vector<std::unique_ptr<PadLayerStrip>> strips;
    std::unique_ptr<PadLook::BlendPad> blend;

    std::unique_ptr<PadLook::ChoiceBox> voiceMode, unison, chord, filterType;
    std::unique_ptr<PadLook::Toggle> hold, holdBelow;
    std::vector<std::unique_ptr<PadLook::Knob>> voiceKnobs, unisonKnobs, filterKnobs, ampKnobs;

    std::unique_ptr<PadLook::Led> layerLed;
    std::unique_ptr<PadLook::WaveDisplay> display;
    std::array<std::vector<std::unique_ptr<PadLook::Knob>>, 4> layerKnobs;
    std::unique_ptr<LayerBrowser> browser;

    std::vector<std::unique_ptr<EffectRow>> effects;
    std::vector<std::unique_ptr<LfoUnit>> lfos;

    std::unique_ptr<PadLook::Wheel> pitchWheel, modWheel;
    std::unique_ptr<PadLook::Keyboard> keyboard;
    std::unique_ptr<PadLook::Knob> volume;

    int selectedLayer = 0;
    juce::Rectangle<float> topBar, layersPanel, voicePanel, unisonPanel, chordPanel, layerPanel, filterPanel, ampPanel,
                           effectsPanel, motionPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadEditView)
};

// La finestra di EDIT: si sposta, si ridimensiona, resta sopra le altre (e ricorda dov'era finché Sol DAW è aperto)
class PadEditWindow final : public juce::DocumentWindow
{
public:
    PadEditWindow (SolPadProcessor& pad, juce::Component& placeNear);
    ~PadEditWindow() override;

    std::function<void()> onCloseRequested;
    void closeButtonPressed() override;

private:
    PadEditView view;
    ZoomHost zoom;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadEditWindow)
};

// La barra del suono (anche nel pannello piccolo): il logo, ◀ il nome ▶ (un clic: i suoni di fabbrica per stile)
class PadEditView::SoundBar final : public juce::Component
{
public:
    explicit SoundBar (SolPadProcessor& pad);
    void paint (juce::Graphics& g) override;
    void resized() override;
    void refresh();

private:
    void step (int direction);
    void showMenu();

    SolPadProcessor& pad;
    juce::TextButton previous, next, name;
};
