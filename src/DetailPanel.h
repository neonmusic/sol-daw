#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AudioClipEditor.h"
#include "AudioEngine.h"
#include "EffectsView.h"
#include "MixerView.h"
#include "PianoRoll.h"
#include "PluginsView.h"
#include "ReferenceView.h"
#include "SequencerView.h"
#include "TrackerView.h"

// Il pannello Dettaglio, in basso: otto pagine.
// Note = piano roll (su una traccia audio si chiama Audio e mostra i suoi clip grandi), Tracker = il clip in righe,
// Sequencer = Sol Sequencer della traccia, Strumento = il synth agganciato, Effetti, Plugins = i plugin degli altri
// della traccia (il suono passa prima lì e poi negli Effetti), Mixer = tutti i canali,
// Riferimento = la traccia di riferimento.
// Si sceglie la pagina con le linguette (o Shift+Tab); [▾] chiude il pannello.
class DetailPanel final : public juce::Component
{
public:
    enum class Page { notes, tracker, instrument, mixer, reference, effects, sequencer, plugins };

    DetailPanel (AudioEngine& engineToShow, PianoRoll& pianoRollToShow, AudioClipEditor& audioEditorToShow, TrackerView& trackerToShow,
                 MixerView& mixerToShow, ReferenceView& referenceToShow, EffectsView& effectsToShow);
    ~DetailPanel() override;

    void showPage (Page page);
    void showMasterPlugins() { pluginsView.showMaster(); showPage (Page::plugins); } // dal Mixer: i plugin del Master
    Page getPage() const { return page; }
    void showNextPage();

    std::function<void()> onCloseRequested;
    std::function<void (Page)> onPageChanged;

    // Il synth della traccia scelta è aperto in una finestra a parte? (lo sa la finestra principale)
    std::function<bool (int trackId)> isSynthInWindow;
    std::function<void (int trackId)> onBringSynthBack; // chiudi la finestra e riportalo qui
    std::function<void (int trackId, AudioEngine::InstrumentKind kind)> onChooseInstrument; // la riga in cima alla pagina Strumento
    std::function<void (int trackId, Clip clip, bool onNewTrack)> onPrintSequencer;          // Print di Sol Sequencer
    std::function<void()> onFindPlugins;                                                    // Settings → Plugins
    std::function<void (int trackId, const juce::PluginDescription&)> onChoosePluginInstrument; // Plugin ▾ → un synth degli altri

    // Da chiamare quando cambia la traccia scelta o si apre/chiude una finestra di synth
    void refreshInstrument();

    // Prima di togliere una traccia o di aprire il suo synth in una finestra: il pannello lo lascia
    void releaseSynth (int trackId);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void closeDockedEditor();

    AudioEngine& engine;
    PianoRoll& pianoRoll;
    AudioClipEditor& audioEditor;
    TrackerView& tracker;
    MixerView& mixer;
    ReferenceView& referenceView;
    EffectsView& effectsView;
    Page page = Page::notes;

    SequencerView sequencerView;
    PluginsView pluginsView;

    juce::TextButton notesTab { "Notes" }, trackerTab { "Tracker" }, sequencerTab { "Sequencer" }, instrumentTab { "Instrument" }, effectsTab { "Effects" }, pluginsTab { "Plugins" }, mixerTab { "Mixer" },
                     referenceTab { "Reference" };
    juce::TextButton closeButton { juce::String::fromUTF8 ("\xe2\x96\xbe") }; // triangolino in giù
    juce::TextButton addReturnButton { "+ Return" };                          // solo nella pagina Mixer

    juce::Label inWindowLabel;    // il synth è in una finestra a parte
    juce::Label chooseLabel;      // una traccia nuova senza strumento: sceglilo dalla riga sopra
    juce::Label audioLabel;       // la traccia scelta è audio: niente note né strumento
    juce::TextButton bringBackButton { "Bring back here" };

    // In cima alla pagina Strumento: "La traccia suona:" e gli strumenti (acceso quello della traccia); l'ultimo è
    // "Plugin ▾", il menu dei synth degli altri
    juce::Label playsLabel;
    std::array<juce::TextButton, 5> instrumentButtons;
    void showPluginInstrumentMenu();

    // Un synth plugin suona la traccia: il suo nome e il pulsante per la sua finestra (il pannello è del plugin)
    juce::Label pluginLabel;
    juce::TextButton openPluginButton { "Open the plugin window" };
    juce::TextButton audioInButton; // Audio in ▾: il canale che entra nel plugin (anche col tasto destro sul nome)
    void showAudioInMenu (juce::Component& target);
    void mouseDown (const juce::MouseEvent& event) override;
    static constexpr int instrumentBarHeight = 30;

    // Il pannello dello strumento sta in un riquadro che scorre: se il pannello Dettaglio è basso
    // non si taglia niente, e tornando alto riprende la sua misura
    juce::Viewport editorViewport;
    std::unique_ptr<juce::AudioProcessorEditor> dockedEditor;
    int dockedHeight = 0; // l'altezza che il pannello dello strumento vuole
    int dockedTrackId = -1;
    AudioEngine::InstrumentKind dockedKind = AudioEngine::InstrumentKind::synth;

    static constexpr int tabBarHeight = 22;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DetailPanel)
};
