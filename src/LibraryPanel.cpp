#include "LibraryPanel.h"
#include "InstalledLibrary.h"
#include "FileDialogs.h"
#include "ProjectFile.h"
#include "SolColours.h"
#include "SynthPresets.h"
#include "drum/DrumRender.h"
#include "synth/SynthRender.h"

#if SOL_PERSONAL_VOICE
 #include "voice/SolVoice.h"
#endif

namespace
{
    constexpr auto foldersKey = "libraryFolders";
    constexpr int maximumResults = 500;
    constexpr int ticksPerSecond = 10;
    constexpr int searchDelay = 3; // la ricerca parte 0,3 secondi dopo l'ultima lettera

    enum class Icon { none, folder, audio, midi, song, instrument, preset, plugin };

    Icon iconFor (const juce::File& file)
    {
        switch (LibraryFiles::kindOf (file))
        {
            case LibraryFiles::Kind::folder: return Icon::folder;
            case LibraryFiles::Kind::audio:  return Icon::audio;
            case LibraryFiles::Kind::midi:   return Icon::midi;
            case LibraryFiles::Kind::song:   return Icon::song;
            case LibraryFiles::Kind::other:  break;
        }

        return Icon::none;
    }

    // Icone piccole e semplici, disegnate a linee come il resto del programma
    void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area)
    {
        const auto box = area.withSizeKeepingCentre (11.0f, 9.0f);

        switch (icon)
        {
            case Icon::folder:
                g.setColour (SolColours::textDim.brighter (0.2f));
                g.fillRect (box.getX(), box.getY(), 4.5f, 2.0f);
                g.drawRect (box.withTrimmedTop (1.5f), 1.0f);
                break;

            case Icon::audio:
            {
                g.setColour (SolColours::accentLight.withAlpha (0.85f));
                const float heights[] = { 0.4f, 0.9f, 0.6f, 1.0f, 0.5f };

                for (int i = 0; i < 5; ++i)
                {
                    const auto h = box.getHeight() * heights[i];
                    g.fillRect (box.getX() + (float) i * 2.3f, box.getCentreY() - h * 0.5f, 1.3f, h);
                }
                break;
            }

            case Icon::midi:
                g.setColour (SolColours::accentLight.withAlpha (0.85f));
                g.fillRect (box.getX(), box.getY() + 1.0f, 4.0f, 1.6f);
                g.fillRect (box.getX() + 3.5f, box.getCentreY() - 0.8f, 5.0f, 1.6f);
                g.fillRect (box.getX() + 6.5f, box.getBottom() - 2.6f, 4.5f, 1.6f);
                break;

            case Icon::song:
                g.setColour (SolColours::accent);
                g.fillRect (box.reduced (2.0f, 1.0f));
                break;

            case Icon::instrument:
            {
                juce::Path wave;
                wave.startNewSubPath (box.getX(), box.getCentreY());

                for (int i = 1; i <= 12; ++i)
                {
                    const auto t = (float) i / 12.0f;
                    wave.lineTo (box.getX() + t * box.getWidth(),
                                 box.getCentreY() - std::sin (t * juce::MathConstants<float>::twoPi) * box.getHeight() * 0.45f);
                }

                g.setColour (SolColours::text);
                g.strokePath (wave, juce::PathStrokeType (1.2f));
                break;
            }

            case Icon::preset:
            {
                // Una manopola
                const auto knob = box.withSizeKeepingCentre (8.0f, 8.0f);
                g.setColour (SolColours::textDim.brighter (0.3f));
                g.drawEllipse (knob, 1.0f);
                g.setColour (SolColours::accentLight);
                g.drawLine (knob.getCentreX(), knob.getCentreY(), knob.getCentreX() + 2.5f, knob.getY() + 1.0f, 1.2f);
                break;
            }

            case Icon::plugin:
                g.setColour (SolColours::textDim.brighter (0.2f));
                g.drawRect (box.withTrimmedBottom (2.0f), 1.0f);
                g.fillRect (box.getX() + 2.5f, box.getBottom() - 2.0f, 1.2f, 2.0f);
                g.fillRect (box.getRight() - 3.7f, box.getBottom() - 2.0f, 1.2f, 2.0f);
                break;

            case Icon::none:
                break;
        }
    }
}

//==============================================================================
// La ricerca nelle cartelle gira su un thread a parte, così la finestra non si blocca

class LibraryPanel::SearchThread final : public juce::Thread
{
public:
    SearchThread() : juce::Thread ("Library search") {}
    ~SearchThread() override { stopThread (4000); }

    void start (juce::Array<juce::File> foldersToSearch, juce::String text)
    {
        cancel();
        foldersToRead = std::move (foldersToSearch);
        wanted = std::move (text);
        startThread();
    }

    void cancel()
    {
        stopThread (4000);
        finished = false;
    }

    // Dal thread della finestra: vero una volta sola, quando i risultati sono pronti
    bool takeResults (juce::Array<juce::File>& out)
    {
        if (! finished.exchange (false))
            return false;

        out = results;
        return true;
    }

private:
    void run() override
    {
        auto found = LibraryFiles::search (foldersToRead, wanted, maximumResults, [this] { return threadShouldExit(); });

        if (! threadShouldExit())
        {
            results = std::move (found);
            finished = true;
        }
    }

    juce::Array<juce::File> foldersToRead, results;
    juce::String wanted;
    std::atomic<bool> finished { false };
};

//==============================================================================
// Una riga della Libreria: sezione, file o cartella, strumento, plugin o una scritta

class LibraryPanel::Item final : public juce::TreeViewItem
{
public:
    enum class Type { root, section, file, instrument, preset, plugin, info };

    Item (LibraryPanel& ownerPanel, Type itemType, juce::String itemText, juce::File itemFile = {})
        : owner (ownerPanel), type (itemType), text (std::move (itemText)), file (std::move (itemFile)),
          isFolder (type == Type::file && file.isDirectory()),
          icon (type == Type::instrument ? Icon::instrument : type == Type::preset ? Icon::preset
              : type == Type::plugin ? Icon::plugin : type == Type::file ? iconFor (file) : Icon::none)
    {
    }

    LibraryPanel& owner;
    const Type type;
    const juce::String text;
    const juce::File file;
    const bool isFolder;
    const Icon icon;

    std::function<void (Item&)> fill; // le sezioni si riempiono ogni volta che si aprono
    juce::String tooltip;
    bool isChosenFolder = false;      // una delle cartelle aggiunte con "+ Cartella"

    bool isSong() const  { return type == Type::file && LibraryFiles::kindOf (file) == LibraryFiles::Kind::song; }
    bool isAudio() const { return type == Type::file && LibraryFiles::kindOf (file) == LibraryFiles::Kind::audio; }

    bool mightContainSubItems() override        { return type == Type::root || type == Type::section || isFolder || fill != nullptr || getNumSubItems() > 0; }
    int getItemHeight() const override          { return type == Type::section ? 22 : 18; }
    bool canBeSelected() const override         { return type != Type::info && type != Type::root; }
    juce::String getUniqueName() const override { return text + "|" + file.getFullPathName(); }

    juce::String getTooltip() override
    {
        if (tooltip.isNotEmpty())
            return tooltip;

        if (type == Type::preset)
            return "Double-click: onto the selected track. Or drag it onto a track (below the tracks: new track)";

        if (isAudio())
            return file.getFullPathName() + "\nDouble-click or Enter: onto the selected track, with Sol Sampler. "
                   "Or drag it onto a track (below the tracks: new track)";

        if (dragKind() == Drag::Kind::midi)
            return file.getFullPathName() + "\nDrag it onto a track: it becomes a clip";

        return type == Type::file ? file.getFullPathName() : juce::String();
    }

    Drag::Kind dragKind() const
    {
        if (type == Type::preset)
            return Drag::Kind::preset;

        if (type == Type::instrument)
            return text == "Sol Sampler" ? Drag::Kind::sampler : text == "Sol Drum" ? Drag::Kind::drum : Drag::Kind::synth;

        if (isAudio())
            return Drag::Kind::audio;

        if (type == Type::file && LibraryFiles::kindOf (file) == LibraryFiles::Kind::midi)
            return Drag::Kind::midi;

        return Drag::Kind::none;
    }

    juce::var getDragSourceDescription() override
    {
        return dragKind() != Drag::Kind::none ? Drag::describe (dragKind(), file) : juce::var();
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (fill != nullptr)
            owner.openSections[text] = isNowOpen;

        if (! isNowOpen)
            return;

        if (fill != nullptr)
        {
            clearSubItems();
            fill (*this);
        }
        else if (isFolder)
        {
            clearSubItems();

            for (const auto& child : LibraryFiles::childrenOf (file))
                addSubItem (new Item (owner, Type::file, child.getFileName(), child));

            if (getNumSubItems() == 0)
                addSubItem (new Item (owner, Type::info, "Empty"));
        }
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        if (isNowSelected)
            owner.itemSelected (*this);
    }

    void itemClicked (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
            owner.showMenu (*this);
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        owner.activate (*this);
    }

    void paintOpenCloseButton (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour, bool isMouseOver) override
    {
        const auto box = area.withSizeKeepingCentre (7.0f, 7.0f);
        juce::Path triangle;

        if (isOpen())
            triangle.addTriangle (box.getX(), box.getY() + 1.5f, box.getRight(), box.getY() + 1.5f, box.getCentreX(), box.getBottom() - 0.5f);
        else
            triangle.addTriangle (box.getX() + 1.5f, box.getY(), box.getX() + 1.5f, box.getBottom(), box.getRight() - 0.5f, box.getCentreY());

        g.setColour (isMouseOver ? SolColours::text : SolColours::textDim);
        g.fillPath (triangle);
    }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        auto area = juce::Rectangle<int> (width, height).toFloat();

        if (isSelected())
        {
            g.setColour (SolColours::raisedLight);
            g.fillRect (area);
            g.setColour (SolColours::accent);
            g.fillRect (area.withWidth (2.0f));
        }

        if (type == Type::section)
        {
            g.setColour (SolColours::textDim.brighter (0.25f));
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (text.toUpperCase(), area.withTrimmedLeft (3.0f), juce::Justification::centredLeft, true);
            return;
        }

        if (type == Type::info)
        {
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f, juce::Font::italic));
            g.drawText (text, area.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);
            return;
        }

        drawIcon (g, icon, area.removeFromLeft (16.0f).withTrimmedLeft (3.0f));

        const auto missing = isChosenFolder && ! file.isDirectory();
        g.setColour (type == Type::plugin || missing ? SolColours::textDim.brighter (0.3f) : SolColours::text);

        if (type == Type::preset)
            g.setColour (SolColours::text.darker (0.1f));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (missing ? text + " (not found)" : text, area.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);
    }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Item)
};

//==============================================================================

namespace
{
    // Come si scrive ogni cosa trascinata: "preset\n/percorso/del/file", "synth\n"...
    const std::array<std::pair<LibraryPanel::Drag::Kind, const char*>, 6> dragNames {{
        { LibraryPanel::Drag::Kind::preset, "preset" }, { LibraryPanel::Drag::Kind::midi, "midi" },
        { LibraryPanel::Drag::Kind::audio, "audio" },   { LibraryPanel::Drag::Kind::synth, "synth" },
        { LibraryPanel::Drag::Kind::sampler, "sampler" }, { LibraryPanel::Drag::Kind::drum, "drum" }
    }};
}

juce::var LibraryPanel::Drag::describe (Kind kind, const juce::File& file)
{
    for (const auto& [dragKind, name] : dragNames)
        if (dragKind == kind)
            return juce::String (name) + "\n" + (file != juce::File() ? file.getFullPathName() : juce::String());

    return {};
}

juce::var LibraryPanel::Drag::describeSound (const juce::String& factoryName)
{
    return "synthsound\n" + factoryName;
}

LibraryPanel::Drag LibraryPanel::Drag::fromDescription (const juce::var& description)
{
    const auto text = description.toString();
    const auto path = text.fromFirstOccurrenceOf ("\n", false, false);

    if (text.startsWith ("synthsound\n") && path.isNotEmpty())
        return { Kind::synthSound, {}, path };

    for (const auto& [kind, name] : dragNames)
    {
        if (! text.startsWith (juce::String (name) + "\n"))
            continue;

        if (kind == Kind::synth || kind == Kind::sampler || kind == Kind::drum) // gli strumenti non hanno un file
            return { kind, {} };

        if (juce::File::isAbsolutePath (path))
            return { kind, juce::File (path) };
    }

    return {};
}

//==============================================================================

LibraryPanel::LibraryPanel (juce::ApplicationProperties& appSettings, SamplePreview& samplePreview)
    : settings (appSettings), previewBox (samplePreview, appSettings)
{
    titleLabel.setText ("Library", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    // I pulsanti non prendono il focus: la barra spaziatrice resta a Play/Stop
    addFolderButton.setTooltip ("Add a folder from the PC to the Library");
    addFolderButton.onClick = [this] { addFolder(); };
    hideButton.setTooltip ("Hide the Library (Ctrl+Alt+B)");
    hideButton.onClick = [this] { if (onHideRequested != nullptr) onHideRequested(); };

    for (auto* button : { &addFolderButton, &hideButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    searchBox.setTextToShowWhenEmpty ("Search (Ctrl+F)", SolColours::textDim);
    searchBox.setFont (juce::FontOptions (13.0f));
    searchBox.setEscapeAndReturnKeysConsumed (true);
    searchBox.onTextChange = [this]
    {
        searchText = searchBox.getText().trim();
        searchThread->cancel();

        if (searchText.isEmpty())
        {
            searchDelayTicks = -1;
            rebuildTree();
        }
        else
        {
            searchDelayTicks = searchDelay;
        }
    };
    searchBox.onEscapeKey = [this]
    {
        searchBox.setText ({}, true);

        if (onSearchFinished != nullptr)
            onSearchFinished();
    };
    searchBox.onReturnKey = [this]
    {
        if (onSearchFinished != nullptr)
            onSearchFinished();
    };
    addAndMakeVisible (searchBox);

    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (false);
    tree.setIndentSize (14);
    tree.setWantsKeyboardFocus (false);
    tree.setColour (juce::TreeView::backgroundColourId, SolColours::panel);
    tree.setColour (juce::TreeView::linesColourId, juce::Colours::transparentBlack);
    tree.setColour (juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
    tree.getViewport()->setScrollBarThickness (8);
    addAndMakeVisible (tree);
    addChildComponent (previewBox); // compare con il primo campione scelto

    // Un preset salvato dal synth compare subito
    SynthPresets::onPresetsChanged = [safeThis = juce::Component::SafePointer<LibraryPanel> (this)]
    {
        if (safeThis != nullptr && safeThis->searchText.isEmpty())
            safeThis->rebuildTree();
    };

    searchThread = std::make_unique<SearchThread>();
    root = std::make_unique<Item> (*this, Item::Type::root, juce::String());
    tree.setRootItem (root.get());
    rebuildTree();

    startTimerHz (ticksPerSecond);
}

LibraryPanel::~LibraryPanel()
{
    stopTimer();
    SynthPresets::onPresetsChanged = nullptr;
    searchThread.reset();
    tree.setRootItem (nullptr);
}

void LibraryPanel::loadFolders()
{
    folders.clear();

    for (const auto& path : juce::StringArray::fromLines (settings.getUserSettings()->getValue (foldersKey)))
        if (juce::File::isAbsolutePath (path))
            folders.addIfNotAlreadyThere (juce::File (path));

    previewBox.loadSettings();
    rebuildTree();
}

//==============================================================================
// Le sezioni

void LibraryPanel::rebuildTree()
{
    root->clearSubItems();

    auto addSection = [this] (const juce::String& title, const juce::String& tooltip, bool openAtFirst, std::function<void (Item&)> fill)
    {
        auto* section = new Item (*this, Item::Type::section, title);
        section->tooltip = tooltip;
        section->fill = std::move (fill);
        root->addSubItem (section);

        const auto remembered = openSections.find (title);
        section->setOpen (remembered != openSections.end() ? remembered->second : openAtFirst);
    };

    addSection ("Instruments", {}, true, [this] (Item& section) { addInstruments (section, {}); });

    addSection ("Songs", "Your songs (the folder is chosen in Settings, General): double-click to open them", true,
                [this] (Item& section) { fillSongs (section); });

    addSection ("Folders", "The PC folders added with + Folder (right-click: remove from the list)", true,
                [this] (Item& section) { fillFolders (section); });

    addSection ("Plugins", "VST3 and LV2 plugins found on the PC: they will be usable with the plugin stage", false,
                [this] (Item& section) { fillPlugins (section); });
}

// Sol Synth e Sol Sampler, ognuno con i suoi preset. Nella ricerca solo quelli che corrispondono, già aperti.
void LibraryPanel::addInstruments (Item& section, const juce::String& filter)
{
    const std::array<std::tuple<const char*, juce::File, const char*>, 3> instruments {{
        { "Sol Synth", SynthPresets::defaultFolder(),
          "The Sol DAW synth. Double-click or drag it: onto the track. Inside: its presets (saved with Save preset)" },
        { "Sol Sampler", SynthPresets::samplerFolder(),
          "Plays a sample on the keyboard. Double-click or drag it: onto the track. Inside: its presets (saved with Save preset)" },
        { "Sol Drum", SynthPresets::drumFolder(),
          "16-pad drum machine: 808, 606, 707, 909, Electro, Synthwave, Drum and bass. Double-click or drag it: onto the track. Inside: your kits (saved with Save preset)" }
    }};

    for (const auto& [name, folder, tooltip] : instruments)
    {
        auto instrument = std::make_unique<Item> (*this, Item::Type::instrument, name);
        instrument->tooltip = tooltip;

        if (filter.isEmpty())
        {
            instrument->fill = [this, presetFolder = folder] (Item& item) { fillPresets (item, presetFolder, {}); };
            auto* added = instrument.release();
            section.addSubItem (added);

            const auto remembered = openSections.find (name);
            added->setOpen (remembered == openSections.end() || remembered->second);
            continue;
        }

        fillPresets (*instrument, folder, filter);

        if (instrument->getNumSubItems() > 0 || juce::String (name).containsIgnoreCase (filter))
        {
            auto* added = instrument.release();
            section.addSubItem (added);
            added->setOpen (true);
        }
    }
}

void LibraryPanel::fillPresets (Item& instrument, const juce::File& folder, const juce::String& filter)
{
    for (const auto& preset : SynthPresets::list (folder))
        if (preset.getFileNameWithoutExtension().containsIgnoreCase (filter))
            instrument.addSubItem (new Item (*this, Item::Type::preset, preset.getFileNameWithoutExtension(), preset));

    // Le raccolte (i kit dei campioni scaricati, per genere): si aprono come le sezioni; cercando, i preset che
    // corrispondono vengono fuori tutti, senza raccolte
    for (const auto& collection : SynthPresets::collections (folder))
    {
        if (filter.isNotEmpty())
        {
            fillPresets (instrument, collection, filter);
            continue;
        }

        auto group = std::make_unique<Item> (*this, Item::Type::section, collection.getFileName());
        group->tooltip = juce::String (SynthPresets::list (collection).size()) + " presets";
        group->fill = [this, collection] (Item& item) { fillPresets (item, collection, {}); };
        instrument.addSubItem (group.release());
    }

    if (instrument.getNumSubItems() == 0 && filter.isEmpty())
        instrument.addSubItem (new Item (*this, Item::Type::info, "No presets: save one from the panel"));
}

void LibraryPanel::fillSongs (Item& section)
{
    shownSongs = LibraryFiles::songsIn (ProjectFile::songsFolder());

    for (const auto& song : shownSongs)
        section.addSubItem (new Item (*this, Item::Type::file, song.getFileNameWithoutExtension(), song));

    if (shownSongs.isEmpty())
        section.addSubItem (new Item (*this, Item::Type::info, "No saved songs"));
}

void LibraryPanel::fillFolders (Item& section)
{
    // I suoni fatti con il Render di Sol Drum ENGINE e di Sol Synth ENGINE: ci sono da soli (non si tolgono dall'elenco)
    if (const auto renders = DrumRender::folder(); renders.isDirectory() && ! folders.contains (renders))
        section.addSubItem (new Item (*this, Item::Type::file, "Sol Drum renders", renders));

    if (const auto renders = SynthRender::folder(); renders.isDirectory() && ! folders.contains (renders))
        section.addSubItem (new Item (*this, Item::Type::file, "Sol Synth renders", renders));

   #if SOL_PERSONAL_VOICE
    if (const auto phrases = SolVoice::folder(); phrases.isDirectory() && ! folders.contains (phrases))
        section.addSubItem (new Item (*this, Item::Type::file, "Sol Voice", phrases));
   #endif

    // I campioni messi dall'installer (la libreria accanto al programma)
    if (const auto installed = InstalledLibrary::folder().getChildFile ("Samples"); installed.isDirectory() && ! folders.contains (installed))
        section.addSubItem (new Item (*this, Item::Type::file, "Installed samples", installed));

    for (const auto& folder : folders)
    {
        auto* item = new Item (*this, Item::Type::file, folder.getFileName().isNotEmpty() ? folder.getFileName() : folder.getFullPathName(), folder);
        item->isChosenFolder = true;
        section.addSubItem (item);
    }

    if (folders.isEmpty() && ! DrumRender::folder().isDirectory() && ! SynthRender::folder().isDirectory())
        section.addSubItem (new Item (*this, Item::Type::info, "Add one with + Folder"));
}

void LibraryPanel::fillPlugins (Item& section)
{
    if (! pluginsScanned)
    {
        plugins = LibraryFiles::findPlugins (LibraryFiles::standardPluginFolders());
        pluginsScanned = true;
    }

    for (const juce::String format : { "VST3", "LV2" })
    {
        auto* group = new Item (*this, Item::Type::section, format);
        group->fill = [this, format] (Item& s) { fillPluginList (s, format, {}); };
        section.addSubItem (group);

        const auto remembered = openSections.find (format);
        group->setOpen (remembered == openSections.end() || remembered->second);
    }
}

void LibraryPanel::fillPluginList (Item& section, const juce::String& format, const juce::String& filter)
{
    for (const auto& plugin : plugins)
        if (plugin.format == format && plugin.name.containsIgnoreCase (filter))
            section.addSubItem (new Item (*this, Item::Type::plugin, plugin.name, plugin.file));

    if (section.getNumSubItems() == 0 && filter.isEmpty())
        section.addSubItem (new Item (*this, Item::Type::info, "No " + format + " plugins found"));
}

void LibraryPanel::refreshSongs()
{
    if (searchText.isNotEmpty() || LibraryFiles::songsIn (ProjectFile::songsFolder()) == shownSongs)
        return;

    for (int i = 0; i < root->getNumSubItems(); ++i)
    {
        if (auto* section = dynamic_cast<Item*> (root->getSubItem (i)); section != nullptr && section->text == "Songs" && section->isOpen())
        {
            section->clearSubItems();
            fillSongs (*section);
        }
    }
}

//==============================================================================
// Ricerca

void LibraryPanel::focusSearch()
{
    searchBox.grabKeyboardFocus();
    searchBox.selectAll();
}

void LibraryPanel::timerCallback()
{
    if (searchDelayTicks > 0 && --searchDelayTicks == 0 && searchText.isNotEmpty())
    {
        showSearchResults (nullptr);
        auto searched = folders;

        for (const auto& renders : { DrumRender::folder(), SynthRender::folder(), InstalledLibrary::folder().getChildFile ("Samples") })
            if (renders.isDirectory())
                searched.addIfNotAlreadyThere (renders);

        searchThread->start (searched, searchText);
    }

    juce::Array<juce::File> results;

    if (searchThread->takeResults (results) && searchText.isNotEmpty())
        showSearchResults (&results);
}

// Risultati divisi per sezione; quelli delle cartelle arrivano dal thread di ricerca
void LibraryPanel::showSearchResults (const juce::Array<juce::File>* files)
{
    root->clearSubItems();

    auto addSection = [this] (const juce::String& title)
    {
        auto* section = new Item (*this, Item::Type::section, title);
        root->addSubItem (section);
        section->setOpen (true);
        return section;
    };

    {
        auto instruments = std::make_unique<Item> (*this, Item::Type::section, "Instruments");
        addInstruments (*instruments, searchText);

        if (instruments->getNumSubItems() > 0)
        {
            auto* section = instruments.release();
            root->addSubItem (section);
            section->setOpen (true);
        }
    }

    Item* songsSection = nullptr;

    for (const auto& song : LibraryFiles::songsIn (ProjectFile::songsFolder()))
    {
        if (song.getFileNameWithoutExtension().containsIgnoreCase (searchText))
        {
            if (songsSection == nullptr)
                songsSection = addSection ("Songs");

            songsSection->addSubItem (new Item (*this, Item::Type::file, song.getFileNameWithoutExtension(), song));
        }
    }

    if (! pluginsScanned)
    {
        plugins = LibraryFiles::findPlugins (LibraryFiles::standardPluginFolders());
        pluginsScanned = true;
    }

    if (std::any_of (plugins.begin(), plugins.end(), [this] (const LibraryFiles::Plugin& p) { return p.name.containsIgnoreCase (searchText); }))
    {
        auto* pluginSection = addSection ("Plugins");
        fillPluginList (*pluginSection, "VST3", searchText);
        fillPluginList (*pluginSection, "LV2", searchText);
    }

    auto* filesSection = addSection ("File");

    if (folders.isEmpty())
        filesSection->addSubItem (new Item (*this, Item::Type::info, "Add a folder to search your files"));
    else if (files == nullptr)
        filesSection->addSubItem (new Item (*this, Item::Type::info, "Searching..."));
    else if (files->isEmpty())
        filesSection->addSubItem (new Item (*this, Item::Type::info, "No files found"));
    else
        for (const auto& file : *files)
            filesSection->addSubItem (new Item (*this, Item::Type::file, file.getFileName(), file));

    if (files != nullptr && files->size() >= maximumResults)
        filesSection->addSubItem (new Item (*this, Item::Type::info, "Only the first " + juce::String (maximumResults) + " results"));
}

//==============================================================================
// Azioni

void LibraryPanel::activate (Item& item)
{
    if (item.isSong())
    {
        if (onOpenSong != nullptr)
            onOpenSong (item.file);
    }
    else if (const Drag drag { item.dragKind(), item.file }; drag.goesOnTrack())
    {
        if (onLoadOnTrack != nullptr)
            onLoadOnTrack (drag);
    }
    else if (item.mightContainSubItems())
    {
        item.setOpen (! item.isOpen());
    }
}

// Un campione audio scelto si prepara nel riquadro del preascolto (e suona, se l'ascolto è automatico).
// Il riquadro resta anche scegliendo altro, così non salta mentre giri tra le cartelle.
void LibraryPanel::itemSelected (Item& item)
{
    if (! item.isAudio())
    {
        previewBox.stop();
        return;
    }

    showPreviewBox();
    previewBox.showFile (item.file);
}

void LibraryPanel::showPreviewBox()
{
    if (! previewBox.isVisible())
    {
        previewBox.setVisible (true);
        resized();
    }
}

void LibraryPanel::showMenu (Item& item)
{
    juce::PopupMenu menu;
    const auto safeThis = juce::Component::SafePointer<LibraryPanel> (this);
    const auto file = item.file;

    const Drag drag { item.dragKind(), item.file };

    if (drag.goesOnTrack())
        menu.addItem (item.type == Item::Type::preset ? "Load onto the selected track" : "Put onto the selected track",
                      [safeThis, drag] { if (safeThis != nullptr && safeThis->onLoadOnTrack != nullptr) safeThis->onLoadOnTrack (drag); });

    if (item.isAudio())
    {
        menu.addItem ("Listen", [safeThis, file] { if (safeThis != nullptr) { safeThis->showPreviewBox(); safeThis->previewBox.showFile (file, false); safeThis->previewBox.play(); } });
        menu.addItem ("Use as reference", [safeThis, file] { if (safeThis != nullptr && safeThis->onUseAsReference != nullptr) safeThis->onUseAsReference (file); });
        menu.addItem ("Convert to MIDI...", [safeThis, file] { if (safeThis != nullptr && safeThis->onConvertToMidi != nullptr) safeThis->onConvertToMidi (file); });
    }

    if (item.isSong())
        menu.addItem ("Open", [safeThis, file] { if (safeThis != nullptr && safeThis->onOpenSong != nullptr) safeThis->onOpenSong (file); });

    if (item.isChosenFolder)
        menu.addItem ("Remove from the Library", [safeThis, file] { if (safeThis != nullptr) safeThis->removeFolder (file); });

    if (item.type == Item::Type::file || item.type == Item::Type::plugin || item.type == Item::Type::preset)
        menu.addItem ("Show in the file manager", [file] { file.revealToUser(); });

    if (item.type == Item::Type::section && item.text == "Folders")
        menu.addItem ("Add folder...", [safeThis] { if (safeThis != nullptr) safeThis->addFolder(); });

    if (item.type == Item::Type::section && item.text == "Plugins" && item.fill != nullptr)
    {
        menu.addItem ("Search again", [safeThis]
        {
            if (safeThis != nullptr)
            {
                safeThis->pluginsScanned = false;
                safeThis->openSections["Plugins"] = true;
                safeThis->rebuildTree();
            }
        });
    }

    if (menu.getNumItems() > 0)
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void LibraryPanel::addFolder()
{
    folderChooser = FileDialogs::make ("Choose a folder to add to the Library",
                                       juce::File::getSpecialLocation (juce::File::userHomeDirectory), {}, this);

    folderChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [safeThis = juce::Component::SafePointer<LibraryPanel> (this)] (const juce::FileChooser& chooser)
    {
        const auto folder = chooser.getResult();

        if (safeThis == nullptr || ! folder.isDirectory())
            return;

        safeThis->folders.addIfNotAlreadyThere (folder);
        safeThis->saveFolders();
        safeThis->openSections["Folders"] = true;
        safeThis->searchBox.setText ({}, true);
        safeThis->rebuildTree();
    });
}

void LibraryPanel::removeFolder (const juce::File& folder)
{
    folders.removeAllInstancesOf (folder);
    saveFolders();
    rebuildTree();
}

void LibraryPanel::saveFolders()
{
    juce::StringArray paths;

    for (const auto& folder : folders)
        paths.add (folder.getFullPathName());

    settings.getUserSettings()->setValue (foldersKey, paths.joinIntoString ("\n"));
    settings.saveIfNeeded();
}

bool LibraryPanel::keyPressed (const juce::KeyPress& key)
{
    using juce::KeyPress;

    if (key.getModifiers().isAnyModifierKeyDown())
        return false;

    if (key.isKeyCode (KeyPress::returnKey))
    {
        if (auto* item = dynamic_cast<Item*> (tree.getSelectedItem (0)))
            activate (*item);

        return true;
    }

    for (auto code : { KeyPress::upKey, KeyPress::downKey, KeyPress::leftKey, KeyPress::rightKey,
                       KeyPress::pageUpKey, KeyPress::pageDownKey, KeyPress::homeKey, KeyPress::endKey })
        if (key.isKeyCode (code))
            return tree.keyPressed (key);

    return false;
}

//==============================================================================

void LibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    const auto header = getLocalBounds().removeFromTop (headerHeight);
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, header.toFloat()));
    g.fillRect (header);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());
}

void LibraryPanel::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop (headerHeight).reduced (4, 3);
    hideButton.setBounds (header.removeFromRight (22));
    header.removeFromRight (3);
    addFolderButton.setBounds (header.removeFromRight (74));
    titleLabel.setBounds (header);

    area.removeFromTop (4);
    searchBox.setBounds (area.removeFromTop (22).reduced (4, 0));
    area.removeFromTop (4);

    if (previewBox.isVisible())
        previewBox.setBounds (area.removeFromBottom (PreviewBox::preferredHeight));

    tree.setBounds (area);
}

void LibraryPanel::visibilityChanged()
{
    if (! isVisible())
        previewBox.stop();
}
