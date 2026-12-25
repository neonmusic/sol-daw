#pragma once

#include "AudioEngine.h"

// La pagina Plugins del pannello Dettaglio: i plugin degli altri (VST3, LV2) della traccia scelta, da sinistra a
// destra come passa il suono. Il suono della traccia passa prima qui e poi negli effetti di Sol DAW (pagina Effects).
// Ogni riquadro è un plugin: nome, marca, formato, accensione, "Open" per la sua finestra (anche col doppio clic).
// "+ plugin" in alto a destra (in fondo al menu anche i synth: scelti lì diventano lo strumento della traccia);
// tasto destro su un plugin: apri, spegni, sposta, copia, togli, aggiungine un altro dopo; tasto destro sul vuoto:
// aggiungi. Un plugin che manca su questo computer è un riquadro rosso tratteggiato.
class PluginsView final : public juce::Component,
                          private juce::Timer
{
public:
    explicit PluginsView (AudioEngine& engineToShow);
    ~PluginsView() override;

    // I plugin del Master (dal Mixer), finché non scegli un'altra traccia. Lì il suono arriva dopo gli effetti, e
    // Aether, se c'è, resta per ultimo
    void showMaster();

    std::function<void()> onFindPlugins; // nessun plugin trovato ancora: apre Settings → Plugins
    std::function<void (int trackId, const juce::PluginDescription&)> onChoosePluginInstrument; // un synth dal menu: suona la traccia

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    class Box;

    void timerCallback() override;
    EffectChain* chain() const;
    juce::String trackName() const;
    void rebuild();
    void layout();

    juce::PopupMenu addMenu (int position);
    void addPlugin (const juce::PluginDescription& description, int position);
    void showAddMenu (juce::Component* near = nullptr);
    void showBoxMenu (int slotId);
    void open (int slotId);
    void paste (int position);

    static juce::MemoryBlock& copied(); // un plugin con le sue regolazioni (vale anche per le altre tracce)

    int endPosition() const; // dove va un plugin "in fondo": sul Master prima di Aether

    AudioEngine& engine;
    int trackId = -1;
    bool masterShown = false;
    int lastSelected = -1; // la traccia scelta quando si è passati al Master
    EffectChain* shownChain = nullptr;
    std::vector<int> shownIds;

    juce::Viewport viewport;
    juce::Component holder;
    std::vector<std::unique_ptr<Box>> boxes;
    juce::TextButton addButton { "+ plugin" };

    static constexpr int titleHeight = 20, boxWidth = 210, boxHeight = 92, gap = 6;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginsView)
};
