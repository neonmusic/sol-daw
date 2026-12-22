#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AudioEngine.h"

// La pagina Effetti del pannello Dettaglio: la catena di effetti della traccia scelta (o del gruppo o del ritorno
// scelto dal Mixer), da sinistra a destra come passa il suono. Ogni riquadro è l'effetto vero, con le sue
// manopole; sopra ha il nome, l'accensione e un menu (anche col tasto destro): spegni, sposta, togli.
// In fondo "+ effetto", e un altro "+ effect" fisso in alto a destra (con un effetto largo come il Reverb quello in
// fondo può finire fuori dalla pagina); tasto destro su un effetto: "Add an effect after this"; tasto destro sul
// vuoto: aggiungi. Se non ci stanno tutti, la pagina scorre di lato. Dal menu un effetto (o tutta la catena) si copia
// con le sue regolazioni e si incolla su un'altra traccia.
class EffectsView final : public juce::Component,
                          private juce::Timer
{
public:
    enum class Kind { track, group, returnTrack, master };

    explicit EffectsView (AudioEngine& engineToShow);
    ~EffectsView() override;

    void showTrack (int trackId);                  // segue la traccia scelta
    void showChannel (Kind kind, int index);       // un gruppo, un ritorno o il Master (dal Mixer)

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    class SlotFrame;

    void timerCallback() override;
    EffectChain* chain() const;
    juce::String channelName() const;
    void rebuild();
    void layout();
    void showAddMenu (juce::Component* near = nullptr);
    // Tutti gli effetti: quello scelto va al posto position (-1: in fondo). withPaste: sopra, "Paste ..." se c'è qualcosa
    juce::PopupMenu addMenu (int position, const juce::String& header = {}, bool withPaste = false);
    void addEffect (const juce::String& type, int position);
    void showSlotMenu (int slotId);

    // Copia e incolla: un effetto con le sue regolazioni, o tutta la catena, da una traccia (gruppo, ritorno, Master)
    // all'altra. Gli appunti valgono per tutto il programma finché non si copia altro
    struct CopiedEffect
    {
        juce::String type;
        bool on = true;
        juce::MemoryBlock state;
    };

    static std::vector<CopiedEffect>& copied();
    static CopiedEffect copyOf (const EffectChain::Slot& slot);
    void paste (int position);                 // quello che è negli appunti, al posto position (-1: in fondo)
    void pasteSettings (int slotId);           // le regolazioni copiate su un effetto dello stesso tipo
    juce::String pasteName() const;            // "Compressor", "the chain (3 effects)"; vuoto se non c'è niente
    void addPasteItem (juce::PopupMenu& menu, int position);

    AudioEngine& engine;
    Kind kind = Kind::track;
    int index = -1;

    juce::Viewport viewport;
    juce::Component holder;
    std::vector<std::unique_ptr<SlotFrame>> frames;
    juce::TextButton addButton { "+ effect" }, topAddButton { "+ effect" };
    std::vector<int> shownIds;
    EffectChain* shownChain = nullptr;

    static constexpr int headerHeight = 24, gap = 6, titleHeight = 20;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsView)
};
