#include "PluginLibrary.h"

namespace
{
    constexpr auto scanCommand = "--scan-plugin";
    constexpr int scanTimeoutMs = 60000; // un plugin grosso può metterci un po', ma non un minuto

    juce::File listFileInConfig()
    {
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".config/SolDaw/plugins.xml");
    }

    juce::FileSearchPath searchPathOf (const juce::StringArray& folders)
    {
        juce::FileSearchPath path;

        for (const auto& folder : folders)
            path.add (juce::File (folder));

        return path;
    }
}

//==============================================================================
// La ricerca in sottofondo: la finestra resta libera e mostra a che punto è

class PluginLibrary::ScanThread final : public juce::Thread
{
public:
    ScanThread (PluginLibrary& ownerToUse, juce::StringArray onlyTheseToUse, bool againToUse, juce::String onlyFormatToUse)
        : juce::Thread ("Sol plugin scan"), owner (ownerToUse), onlyThese (std::move (onlyTheseToUse)),
          again (againToUse), onlyFormat (std::move (onlyFormatToUse))
    {
    }

    void run() override { owner.scanList (onlyThese, again, onlyFormat); }

private:
    PluginLibrary& owner;
    juce::StringArray onlyThese;
    bool again;
    juce::String onlyFormat;
};

//==============================================================================

PluginLibrary::PluginLibrary() : PluginLibrary (listFileInConfig()) {}

PluginLibrary::PluginLibrary (juce::File listFile) : file (std::move (listFile))
{
    juce::addDefaultFormatsToManager (formatManager); // su Linux: VST3 e LV2 (accesi in CMakeLists)
    load();
}

PluginLibrary::~PluginLibrary()
{
    stopScan();
}

//==============================================================================
// Le cartelle

juce::StringArray PluginLibrary::defaultFolders() const
{
    juce::StringArray result;

    for (auto* format : formatManager.getFormats())
    {
        const auto path = format->getDefaultLocationsToSearch();

        for (int i = 0; i < path.getNumPaths(); ++i)
            result.addIfNotAlreadyThere (path[i].getFullPathName());
    }

    return result;
}

juce::StringArray PluginLibrary::folders() const
{
    {
        const juce::ScopedLock sl (lock);

        if (ownFolders)
            return chosenFolders;
    }

    return defaultFolders();
}

void PluginLibrary::setFolders (const juce::StringArray& newFolders)
{
    {
        const juce::ScopedLock sl (lock);
        chosenFolders = newFolders;
        chosenFolders.removeEmptyStrings();
        chosenFolders.removeDuplicates (false);
        ownFolders = true;
    }

    save();
    sendChangeMessage();
}

void PluginLibrary::useDefaultFolders()
{
    {
        const juce::ScopedLock sl (lock);
        chosenFolders.clear();
        ownFolders = false;
    }

    save();
    sendChangeMessage();
}

bool PluginLibrary::usesDefaultFolders() const
{
    const juce::ScopedLock sl (lock);
    return ! ownFolders;
}

//==============================================================================
// Scartati e nascosti

std::vector<PluginLibrary::Failure> PluginLibrary::failures() const
{
    const juce::ScopedLock sl (lock);
    return failed;
}

juce::String PluginLibrary::nameOf (const Failure& failure)
{
    // LV2 dice un indirizzo ("http://lsp-plug.in/plugins/lv2/comp"): l'ultimo pezzo; VST3 un file
    const auto name = failure.identifier.trimCharactersAtEnd ("/\\").fromLastOccurrenceOf ("/", false, false)
                                        .fromLastOccurrenceOf ("\\", false, false);
    return name.endsWithIgnoreCase (".vst3") ? name.dropLastCharacters (5) : name;
}

void PluginLibrary::addFailure (const Failure& failure)
{
    const juce::ScopedLock sl (lock);
    failed.push_back (failure);
}

void PluginLibrary::removeFailure (const juce::String& format, const juce::String& identifier)
{
    const juce::ScopedLock sl (lock);
    failed.erase (std::remove_if (failed.begin(), failed.end(), [&] (const Failure& f)
                                  { return f.format == format && f.identifier == identifier; }),
                  failed.end());
}

bool PluginLibrary::isHidden (const juce::PluginDescription& description) const
{
    const juce::ScopedLock sl (lock);
    return hidden.contains (description.createIdentifierString());
}

void PluginLibrary::setHidden (const juce::PluginDescription& description, bool hide)
{
    {
        const juce::ScopedLock sl (lock);

        if (hide)
            hidden.addIfNotAlreadyThere (description.createIdentifierString());
        else
            hidden.removeString (description.createIdentifierString());
    }

    save();
    sendChangeMessage();
}

juce::Array<juce::PluginDescription> PluginLibrary::visiblePlugins() const
{
    juce::Array<juce::PluginDescription> result;

    for (const auto& type : knownList.getTypes())
        if (! isHidden (type))
            result.add (type);

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
               { return a.name.compareNatural (b.name, false) < 0; });
    return result;
}

juce::PopupMenu PluginLibrary::instrumentMenu (const juce::PluginDescription* current,
                                               std::function<void (const juce::PluginDescription&)> choose,
                                               std::function<void()> findPlugins) const
{
    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;

    for (const auto& description : visiblePlugins())
    {
        if (! description.isInstrument)
            continue;

        const auto label = description.name + "  (" + description.pluginFormatName + ")";
        const auto ticked = current != nullptr && current->isDuplicateOf (description);
        menu.addItem (label, true, ticked, [choose, description] { choose (description); });
        byMaker[description.manufacturerName.isNotEmpty() ? description.manufacturerName : juce::String ("Unknown maker")]
            .addItem (label, true, ticked, [choose, description] { choose (description); });
    }

    if (menu.getNumItems() == 0)
    {
        menu.addItem ("No plugin synths found yet: find them in Settings...", [findPlugins] { if (findPlugins != nullptr) findPlugins(); });
        return menu;
    }

    juce::PopupMenu makers;

    for (auto& [maker, list] : byMaker)
        makers.addSubMenu (maker, list);

    menu.addSeparator();
    menu.addSubMenu ("By maker", makers);
    menu.addItem ("Find more plugins (Settings)...", [findPlugins] { if (findPlugins != nullptr) findPlugins(); });
    return menu;
}

juce::String PluginLibrary::describe() const
{
    const auto found = knownList.getNumTypes();
    const auto skipped = (int) failures().size();
    auto text = "Found " + juce::String (found);

    if (skipped > 0)
        text << " · " << skipped << " skipped";

    return text;
}

//==============================================================================
// La ricerca

void PluginLibrary::scanNow (bool again)
{
    scanList ({}, again, {});
}

void PluginLibrary::startScan (bool again)
{
    stopScan();
    setProgress ("Looking in the folders...");
    thread = std::make_unique<ScanThread> (*this, juce::StringArray(), again, juce::String());
    thread->startThread();
}

void PluginLibrary::rescanOne (const juce::String& format, const juce::String& identifier)
{
    stopScan();
    setProgress ("Scanning " + identifier);
    thread = std::make_unique<ScanThread> (*this, juce::StringArray (identifier), true, format);
    thread->startThread();
}

void PluginLibrary::stopScan()
{
    if (thread != nullptr)
    {
        thread->stopThread (scanTimeoutMs + 5000); // il processo a parte viene chiuso da scanInChildProcess
        thread = nullptr;
    }

    setProgress ({});
}

bool PluginLibrary::isScanning() const
{
    return thread != nullptr && thread->isThreadRunning();
}

juce::String PluginLibrary::scanProgress() const
{
    const juce::ScopedLock sl (lock);
    return progress;
}

void PluginLibrary::setProgress (const juce::String& text)
{
    {
        const juce::ScopedLock sl (lock);

        if (progress == text)
            return;

        progress = text;
    }

    sendChangeMessage();
}

void PluginLibrary::scanList (const juce::StringArray& onlyThese, bool again, const juce::String& onlyFormat)
{
    const auto searchIn = folders();
    std::vector<std::pair<juce::AudioPluginFormat*, juce::String>> toScan;

    for (auto* format : formatManager.getFormats())
    {
        if (onlyFormat.isNotEmpty() && format->getName() != onlyFormat)
            continue;

        if (! onlyThese.isEmpty())
        {
            for (const auto& id : onlyThese)
                toScan.emplace_back (format, id);

            continue;
        }

        const auto ids = format->searchPathsForPlugins (searchPathOf (searchIn), true, false);

        // Spariti dalle cartelle (disinstallati, o cartella tolta): fuori dalla lista
        for (const auto& type : knownList.getTypesForFormat (*format))
            if (! ids.contains (type.fileOrIdentifier))
                knownList.removeType (type);

        for (const auto& f : failures())
            if (f.format == format->getName() && ! ids.contains (f.identifier))
                removeFailure (f.format, f.identifier);

        // Da esaminare: i nuovi e i cambiati (con again tutti, anche gli scartati)
        const auto failedNow = failures();

        for (const auto& id : ids)
        {
            const auto failedBefore = std::any_of (failedNow.begin(), failedNow.end(), [&] (const Failure& f)
                                                   { return f.format == format->getName() && f.identifier == id; });

            if (again || (! failedBefore && ! knownList.isListingUpToDate (id, *format)))
                toScan.emplace_back (format, id);
        }
    }

    for (size_t i = 0; i < toScan.size(); ++i)
    {
        if (juce::Thread::currentThreadShouldExit())
            break;

        auto& [format, id] = toScan[i];
        auto shownName = nameOf ({ format->getName(), id, {} });
        setProgress ("Scanning " + juce::String ((int) i + 1) + " of " + juce::String ((int) toScan.size()) + ": " + shownName);

        ScanResult result;
        scanner (format->getName(), id, searchIn, result);

        if (juce::Thread::currentThreadShouldExit())
            break; // fermata a metà: quello a metà non si segna né buono né scartato

        for (const auto& type : knownList.getTypesForFormat (*format))
            if (type.fileOrIdentifier == id)
                knownList.removeType (type);

        removeFailure (format->getName(), id);

        if (result.failure.isEmpty() && result.found.isEmpty())
            result.failure = "Nothing Sol DAW can load";

        if (result.failure.isNotEmpty())
            addFailure ({ format->getName(), id, result.failure });
        else
            for (auto* type : result.found)
                knownList.addType (*type);
    }

    save();
    setProgress ({});
    sendChangeMessage();
}

//==============================================================================
// Il processo a parte

bool PluginLibrary::isScanCommand (const juce::StringArray& args)
{
    return args.size() >= 4 && args[0] == scanCommand;
}

int PluginLibrary::runScanCommand (const juce::StringArray& args)
{
    if (! isScanCommand (args))
        return 1;

    const auto formatName = args[1], identifier = args[2];
    const juce::File out (args[3]);
    juce::StringArray searchIn;

    for (int i = 4; i < args.size(); ++i)
        searchIn.add (args[i]);

    juce::AudioPluginFormatManager manager;
    juce::addDefaultFormatsToManager (manager);
    juce::OwnedArray<juce::PluginDescription> found;

    for (auto* format : manager.getFormats())
    {
        if (format->getName() != formatName)
            continue;

        // LV2 conosce solo i plugin delle cartelle che ha visto: gli si mostrano quelle scelte
        if (! searchIn.isEmpty())
            format->searchPathsForPlugins (searchPathOf (searchIn), true, false);

        format->findAllTypesForFile (found, identifier);
    }

    juce::XmlElement xml ("SCANNED");

    for (auto* type : found)
        xml.addChildElement (type->createXml().release());

    // Il file si scrive solo arrivati qui: se il plugin ha fatto cadere il processo, il file non c'è
    return xml.writeTo (out) ? 0 : 1;
}

void PluginLibrary::scanInChildProcess (const juce::String& format, const juce::String& identifier,
                                        const juce::StringArray& folders, ScanResult& result)
{
    const auto out = juce::File::createTempFile (".xml");
    juce::StringArray command { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                                scanCommand, format, identifier, out.getFullPathName() };
    command.addArray (folders);

    juce::ChildProcess process;

    if (! process.start (command, 0))
    {
        result.failure = "Could not start the scan";
        return;
    }

    const auto start = juce::Time::getMillisecondCounter();

    while (process.isRunning())
    {
        if (juce::Thread::currentThreadShouldExit() || juce::Time::getMillisecondCounter() - start > (juce::uint32) scanTimeoutMs)
        {
            process.kill();
            result.failure = juce::Thread::currentThreadShouldExit() ? "Scan stopped" : "Took too long, skipped";
            out.deleteFile();
            return;
        }

        process.waitForProcessToFinish (200);
    }

    if (auto xml = juce::parseXML (out))
    {
        for (auto* child : xml->getChildIterator())
        {
            auto type = std::make_unique<juce::PluginDescription>();

            if (type->loadFromXml (*child))
                result.found.add (type.release());
        }
    }
    else
    {
        result.failure = "Crashed in scan, skipped";
    }

    out.deleteFile();
}

//==============================================================================
// Il file

void PluginLibrary::load()
{
    const auto xml = juce::parseXML (file);

    if (xml == nullptr)
        return;

    const juce::ScopedLock sl (lock);

    if (auto* list = xml->getChildByName ("KNOWNPLUGINS"))
        knownList.recreateFromXml (*list);

    if (auto* list = xml->getChildByName ("FOLDERS"))
    {
        ownFolders = true;

        for (auto* folder : list->getChildIterator())
            chosenFolders.add (folder->getStringAttribute ("path"));
    }

    if (auto* list = xml->getChildByName ("HIDDEN"))
        for (auto* plugin : list->getChildIterator())
            hidden.add (plugin->getStringAttribute ("id"));

    if (auto* list = xml->getChildByName ("FAILED"))
        for (auto* plugin : list->getChildIterator())
            failed.push_back ({ plugin->getStringAttribute ("format"), plugin->getStringAttribute ("id"),
                                plugin->getStringAttribute ("reason") });
}

void PluginLibrary::save() const
{
    juce::XmlElement xml ("SOL_PLUGINS");

    {
        const juce::ScopedLock sl (lock);

        if (ownFolders)
        {
            auto* list = xml.createNewChildElement ("FOLDERS");

            for (const auto& folder : chosenFolders)
                list->createNewChildElement ("FOLDER")->setAttribute ("path", folder);
        }

        auto* hiddenList = xml.createNewChildElement ("HIDDEN");

        for (const auto& id : hidden)
            hiddenList->createNewChildElement ("PLUGIN")->setAttribute ("id", id);

        auto* failedList = xml.createNewChildElement ("FAILED");

        for (const auto& f : failed)
        {
            auto* plugin = failedList->createNewChildElement ("PLUGIN");
            plugin->setAttribute ("format", f.format);
            plugin->setAttribute ("id", f.identifier);
            plugin->setAttribute ("reason", f.reason);
        }
    }

    if (auto list = knownList.createXml())
        xml.addChildElement (list.release());

    file.getParentDirectory().createDirectory();
    xml.writeTo (file);
}
