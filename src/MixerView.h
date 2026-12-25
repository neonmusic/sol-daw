#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "Automation.h"

// Un canale del Mixer, verticale: colore e nome, ingresso e pallino per armare (le tracce), mandate ai ritorni
// (A B sopra, C D sotto), pan, fader del volume con il meter accanto, valore in dB, pulsanti M (muto) e S (solo).
// Sotto il meter il picco (clic: azzera); una traccia audio armata mostra anche quello che entra dalla scheda.
// Un ritorno ha tutto tranne le mandate; il Master ha solo fader e meter.
// Doppio clic: fader a 0 dB, pan al centro, mandata chiusa. Tasto destro su una mandata: prima o dopo il fader.
class ChannelStrip final : public juce::Component,
                           public juce::TooltipClient
{
public:
    enum class Kind { track, group, returnTrack, master };

    // getChannel dà il canale da mostrare (nullptr = la traccia non c'è più)
    ChannelStrip (std::function<MixerChannel*()> channelToShow, Kind stripKind);

    void setLook (const juce::String& name, juce::Colour colour, bool isSelected);

    // Quanti ritorni ci sono: le mandate visibili (tracce) e lo spazio che occupano (tutti, per allineare i fader)
    void setNumReturns (int numReturns);

    void refresh(); // valori e meter dal canale (30 volte al secondo)

    // La riga dell'ingresso di una traccia: audio ("1+2", acceso se lo ascolti) o MIDI (la tastiera)
    struct InputState
    {
        bool audio = false;
        juce::String name;
        bool armed = false, monitoring = false;
        std::array<float, 2> levels {}; // quello che entra (1 = 0 dB)
        float peak = 0.0f;              // il picco più alto da quando l'hai azzerato
    };

    void setInput (const InputState& state);

    // Quali controlli hanno una curva di automazione (un pallino verde accanto): volume, pan, mandate
    void setAutomated (bool volume, bool pan, std::array<bool, MixerChannel::maxSends> sends);

    // Gli effetti del canale, i nomi corti ("Util · EQ"); un clic apre la pagina Effetti
    void setEffects (const juce::String& names);
    std::function<void()> onEffectsClicked;

    // Solo il Master: il riquadro di Aether (il preset e quanto è forte, gli ultimi 3 secondi), o l'invito a metterlo
    struct AetherState
    {
        bool present = false, on = true, missing = false;
        juce::String preset;          // "Synthwave · Neon Nights"; vuoto = regolazioni tue
        std::optional<double> lufs;   // mentre suona
    };

    void setAether (const AetherState& state);
    std::function<void()> onAetherClicked;

    std::function<void (bool alsoThis)> onArmClicked; // il pallino (Ctrl+clic: arma anche questa)
    std::function<void()> onInputClicked;             // il pulsante dell'ingresso (tracce audio)
    std::function<void()> onPeakClicked;              // il picco: si azzera

    std::function<void()> onClicked;      // clic sul canale: sceglie la traccia
    std::function<void()> onRightClicked; // tasto destro sul canale (i ritorni: rinomina, togli)

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    juce::String getTooltip() override;

    static constexpr int stripWidth = 84;
    static constexpr int masterWidth = 108;

private:
    bool hasSends() const { return kind == Kind::track || kind == Kind::group; }

    // Una manopola di mandata: il tasto destro apre il menu prima/dopo il fader
    class SendKnob final : public juce::Slider
    {
    public:
        SendKnob() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {}
        std::function<void()> onRightClick;

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu() && onRightClick != nullptr)
                onRightClick();
            else
                juce::Slider::mouseDown (event);
        }
    };

    void showSendMenu (int index);

    std::function<MixerChannel*()> getChannel;
    const Kind kind;

    juce::String name;
    juce::Colour colour;
    bool selected = false;
    int numReturns = 0;

    std::array<SendKnob, MixerChannel::maxSends> sendKnobs;
    std::array<juce::Rectangle<int>, MixerChannel::maxSends> sendLabelAreas;
    std::array<bool, MixerChannel::maxSends> sendPre {};
    juce::Slider panKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::TextButton muteButton { "M" }, soloButton { "S" };

    std::array<float, 2> levels {};
    float peakOut = 0.0f;
    InputState input;
    bool volumeAutomated = false, panAutomated = false;
    juce::String effectNames;
    juce::Rectangle<int> effectsArea;
    AetherState aether;
    juce::Rectangle<int> aetherArea;
    std::array<bool, MixerChannel::maxSends> sendsAutomated {};
    juce::Rectangle<int> nameArea, inputArea, armArea, panLabelArea, meterArea, peakArea, valueArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelStrip)
};

// La pagina Mixer del pannello Dettaglio: un canale per traccia (dopo le tracce di un gruppo, il canale del
// gruppo, con il bordo del suo colore), poi i ritorni (scorrono se
// non ci stanno) e il Master sempre a destra. Si aggiorna da sola quando tracce o ritorni cambiano.
class MixerView final : public juce::Component,
                        private juce::Timer
{
public:
    explicit MixerView (AudioEngine& engineToShow);
    ~MixerView() override;

    std::function<void (int trackId)> onSelectTrack;
    std::function<void (int trackId)> onInputMenu; // il pulsante dell'ingresso di una traccia audio
    std::function<void (int kind, int index)> onShowEffects; // gli effetti di una traccia (0), un gruppo (1), un ritorno (2), il Master (3)
    std::function<void()> onShowMasterPlugins;               // la pagina Plugins con i plugin del Master
    std::function<void()> onAutomationChanged; // una corsia di automazione mostrata o nascosta (la vista tracce si ridispone)

    bool addReturn(); // false se ce ne sono già 4

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildStrips();
    void layoutStrips();
    void showReturnMenu (int index);
    static void markAutomated (ChannelStrip& strip, const AutomationList& automation);
    void showBusMenu (const juce::String& title, int lanesId, std::function<Automation::Target()> target);
    juce::PopupMenu automationMenu (int lanesId, const Automation::Target& target); // le manopole: ognuna mostra o nasconde la sua corsia
    void renameReturn (int index);

    AudioEngine& engine;

    juce::Viewport viewport;
    juce::Component stripHolder;
    std::vector<std::unique_ptr<ChannelStrip>> trackStrips, groupStrips, returnStrips;
    std::vector<int> stripTrackIds, stripGroups, stripLayout;
    std::vector<int> layoutKey() const;
    static juce::String effectNamesOf (const EffectChain& chain);
    void showMasterMenu();
    std::vector<double> masterSteps; // la forza del Master, a pezzi da 100 ms: gli ultimi 3 secondi
    int stripReturns = 0;
    ChannelStrip masterStrip;
    std::unique_ptr<juce::AlertWindow> renameWindow;

    static constexpr int gap = 3;
    static constexpr int groupGap = 12; // tra tracce e ritorni
    static constexpr int scrollBarSize = 8;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
