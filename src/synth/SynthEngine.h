#pragma once

#include "SynthDesign.h"
#include "../ZoomHost.h"
#include <deque>
#include <map>

// I pezzi che si vedono di Sol Synth, nello stile di Sol Drum ENGINE: il display dal vivo (l'onda che suona, viola, con
// le scie), le manopole legate ai parametri, i moduli con gli angoli tagliati, il pulsante ENGINE che luccica, la
// tastiera da suonare con il mouse. Poi la finestra ENGINE, a due pagine: SOUND con tutti i moduli del suono (OSC 1,
// OSC 2, SUB / NOISE, FILTER con la sua curva, AMP ENV e FILTER ENV disegnati, VOICE, OUT), MOD con le modulazioni
// viola (LFO 1, LFO 2, MOD ENV, ognuna con la sua curva e il menu di quello che muove), FX con gli effetti (CHORUS,
// DELAY, SPACE), LAB, il laboratorio magenta delle cose strane (TUNING, TAPE, FOLD, CRUSH, CHAOS) e ARP, l'arpeggiatore con
// DRILL. In alto a destra RENDER (il suono in un file WAV) e LIBRARY (il cassetto con i suoni di fabbrica e i tuoi).
namespace SynthLook
{
    juce::Path chamfered (juce::Rectangle<float> area, float cut);

    // Il display: l'onda che esce adesso (agganciata a quando sale per lo zero, così sta ferma), con l'alone viola e le
    // scie dei momenti prima; quando niente suona, un giro dell'onda dei due oscillatori
    class Scope final : public juce::Component,
                        private juce::Timer
    {
    public:
        explicit Scope (SolSynthProcessor& synthToShow);
        void paint (juce::Graphics& g) override;

    private:
        void timerCallback() override;
        juce::Path pathOf (const std::vector<float>& samples, juce::Rectangle<float> area) const;
        std::vector<float> idleCycle() const;

        SolSynthProcessor& synth;
        std::vector<float> buffer;
        std::deque<std::vector<float>> frames;
        bool live = false;
    };

    // Una manopola legata a un parametro di Sol Synth, con il nome sotto. shown: quando si vede (vuoto: sempre)
    class ParamKnob final : public juce::Component
    {
    public:
        ParamKnob (SolSynthProcessor& synth, const juce::String& parameterId, const juce::String& name, bool big = false,
                   std::function<bool()> shownWhen = {});

        bool isShown() const { return shown == nullptr || shown(); }
        juce::Slider& getSlider() { return slider; }
        void resized() override;

        static constexpr int width = 48, height = 68;

    private:
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        std::function<bool()> shown;
        bool large;
    };

    // ENGINE, viola che sfuma nel magenta: ogni 7 secondi ci passa sopra un riflesso
    class EngineButton final : public juce::Button
    {
    public:
        EngineButton() : juce::Button ("ENGINE") {}
        void tick();
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    private:
        int ticks = 0;
        float shimmer = -1.0f;
    };

    // GENERATE (pieno, viola che sfuma nel magenta) e MUTATE (scuro, con il bordo rosso), come in Sol Drum ENGINE
    class GlowButton final : public juce::Button
    {
    public:
        GlowButton (const juce::String& label, bool isFilled) : juce::Button (label), filled (isFilled) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    private:
        bool filled;
    };

    // La tastiera per suonare con il mouse (i tasti premuti si accendono di viola)
    class Keyboard final : public juce::MidiKeyboardComponent
    {
    public:
        explicit Keyboard (juce::MidiKeyboardState& keyboardState);
    };

    // Imposta un parametro come se lo girasse la mano (si può annullare, l'automazione lo vede)
    void setParameter (SolSynthProcessor& synth, const juce::String& id, float value);
    float parameter (const SolSynthProcessor& synth, const juce::String& id);
}

class SynthEngineView final : public juce::Component,
                              public juce::DragAndDropContainer,
                              private juce::Timer
{
public:
    explicit SynthEngineView (SolSynthProcessor& synthToEdit);
    ~SynthEngineView() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    class Module;
    class LibraryDrawer;
    class RenderedChip;

    // Le pagine: SOUND (oscillatori, filtro, inviluppi, voci), MOD (i due LFO e l'inviluppo in più), FX, LAB, ARP
    void showPage (int newPage);

    // Un suono scelto nel cassetto LIBRARY (il pannello lo mette fra gli ultimi suoni); senza, va sul synth e basta
    std::function<void (const SynthDesign::Preset& preset)> onFactoryChosen;
    std::function<void (const juce::File& mine)> onMineChosen;

    void useFactory (const SynthDesign::Preset& preset);
    void useMine (const juce::File& mine);

    // Il cassetto LIBRARY si apre e si chiude; il menu RENDER; i file appena fatti (il chip da trascinare)
    void showLibrary (bool shouldShow);
    void showRenderMenu();
    void rendered (const juce::Array<juce::File>& files);

private:
    void timerCallback() override;

    SolSynthProcessor& synth;
    std::unique_ptr<SynthLook::Scope> scope;
    std::vector<std::unique_ptr<Module>> topRow, bottomRow, modRow, fxRow, labTop, labBottom, arpRow;
    juce::TextButton soundButton { "SOUND" }, modButton { "MOD" }, fxButton { "FX" }, labButton { "LAB" }, arpButton { "ARP" };
    juce::TextButton libraryButton { "LIBRARY" }, renderButton;
    std::unique_ptr<LibraryDrawer> library;
    std::unique_ptr<RenderedChip> renderedChip;
    int page = 0;
    std::unique_ptr<SynthLook::Keyboard> keyboard;
    juce::Label titleLabel;
    std::map<juce::String, float> remembered; // il volume di uno strato spento, per quando si riaccende

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEngineView)
};

// La finestra di ENGINE: si sposta, si ridimensiona, resta sopra le altre (e ricorda dov'era finché Sol DAW è aperto)
class SynthEngineWindow final : public juce::DocumentWindow
{
public:
    SynthEngineWindow (SolSynthProcessor& synth, juce::Component& placeNear);
    ~SynthEngineWindow() override;

    SynthEngineView& getView() { return view; }

    std::function<void()> onCloseRequested;
    void closeButtonPressed() override;

private:
    SynthEngineView view;
    ZoomHost zoom;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEngineWindow)
};
