#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include "LibraryFiles.h"
#include "PreviewBox.h"

// La Libreria, la colonna a sinistra: ricerca in alto e quattro sezioni che si aprono e chiudono.
// Strumenti (Sol Synth e i suoi preset), Brani (i progetti, doppio clic apre), Cartelle (le cartelle
// del PC scelte con "+ Cartella", ad albero) e Plugin (VST3 e LV2 trovati nelle cartelle di Linux:
// per ora si vedono soltanto). La ricerca guarda anche nelle sottocartelle, in sottofondo.
// Preset, strumenti, campioni e file MIDI si trascinano sulle tracce (doppio clic o Invio: sulla traccia scelta).
// Un campione audio scelto si ascolta nel riquadro in fondo.
// Le cartelle scelte si ricordano nelle impostazioni.
// Dal disco non si cancella mai niente.
class LibraryPanel final : public juce::Component,
                           private juce::Timer
{
public:
    // Cosa si trascina dalla Libreria: un preset, un file MIDI, un campione audio o uno strumento; dal cassetto di Sol
    // Synth ENGINE anche un suono di fabbrica (synthSound, con il suo nome)
    struct Drag
    {
        enum class Kind { none, preset, midi, audio, synth, sampler, drum, synthSound };

        Kind kind = Kind::none;
        juce::File file;
        juce::String name {};

        bool goesOnTrack() const { return kind != Kind::none && kind != Kind::midi; } // cambia il suono della traccia

        static juce::var describe (Kind kind, const juce::File& file = {});
        static juce::var describeSound (const juce::String& factoryName);
        static Drag fromDescription (const juce::var& description);
    };

    LibraryPanel (juce::ApplicationProperties& appSettings, SamplePreview& samplePreview);
    ~LibraryPanel() override;

    std::function<void (const juce::File& song)> onOpenSong;
    std::function<void (const Drag& item)> onLoadOnTrack; // doppio clic o Invio: preset, campione o strumento sulla traccia scelta
    std::function<void (const juce::File& audio)> onUseAsReference; // tasto destro su un audio: traccia di riferimento
    std::function<void (const juce::File& audio)> onConvertToMidi;  // tasto destro su un audio: Converti in MIDI
    std::function<void()> onHideRequested;
    std::function<void()> onSearchFinished; // Invio o Esc nella ricerca: i tasti tornano alla finestra

    // Le cartelle scelte e l'ascolto automatico, dalle impostazioni (da chiamare quando sono pronte)
    void loadFolders();

    // La lista dei brani si aggiorna (dopo un salvataggio, per esempio)
    void refreshSongs();

    void focusSearch();

    // Chiamata dalla finestra principale quando la Libreria è la vista attiva: frecce e Invio
    bool keyPressed (const juce::KeyPress& key) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override; // nascosta: il preascolto si ferma

private:
    class Item;
    class SearchThread;

    void timerCallback() override;

    void rebuildTree();
    void showSearchResults (const juce::Array<juce::File>* files); // nullptr = ricerca in corso
    void fillSongs (Item& section);
    void fillFolders (Item& section);
    void fillPresets (Item& instrument, const juce::File& folder, const juce::String& filter);
    void addInstruments (Item& section, const juce::String& filter); // nella ricerca: solo quelli che corrispondono
    void fillPlugins (Item& section);
    void fillPluginList (Item& section, const juce::String& format, const juce::String& filter);

    void activate (Item& item); // doppio clic o Invio
    void itemSelected (Item& item);
    void showPreviewBox();
    void showMenu (Item& item);
    void addFolder();
    void removeFolder (const juce::File& folder);
    void saveFolders();

    juce::ApplicationProperties& settings;

    juce::Label titleLabel;
    juce::TextButton addFolderButton { "+ Folder" };
    juce::TextButton hideButton { juce::String::fromUTF8 ("\xe2\x97\x82") }; // triangolino a sinistra
    juce::TextEditor searchBox;
    juce::TreeView tree;
    PreviewBox previewBox;
    std::unique_ptr<Item> root;

    juce::Array<juce::File> folders;                // scelte con "+ Folder"
    juce::Array<juce::File> shownSongs;
    std::vector<LibraryFiles::Plugin> plugins;
    bool pluginsScanned = false;
    std::unique_ptr<juce::FileChooser> folderChooser;

    std::map<juce::String, bool> openSections; // sezioni aperte o chiuse, anche dopo una ricerca

    std::unique_ptr<SearchThread> searchThread;
    juce::String searchText;
    int searchDelayTicks = -1; // la ricerca parte poco dopo l'ultima lettera scritta

    static constexpr int headerHeight = 26;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryPanel)
};
