#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// I plugin degli altri (VST3 e LV2): le cartelle dove cercarli, la ricerca e la lista di quelli trovati.
// Ogni plugin si esamina in un processo a parte (Sol DAW stesso, lanciato con --scan-plugin): se un plugin
// si pianta, muore quel processo, Sol DAW resta in piedi e il plugin finisce tra gli scartati col motivo.
// Tutto sta in ~/.config/SolDaw/plugins.xml. Una sola lista per tutto il programma:
// juce::SharedResourcePointer<PluginLibrary>.
class PluginLibrary final : public juce::ChangeBroadcaster
{
public:
    PluginLibrary(); // la lista vera, in ~/.config/SolDaw/plugins.xml
    explicit PluginLibrary (juce::File listFile);
    ~PluginLibrary() override;

    juce::AudioPluginFormatManager& formats() { return formatManager; }
    juce::KnownPluginList& known() { return knownList; }

    // --- Le cartelle dove cercare (senza scelta di Franco: quelle solite di VST3 e LV2) ---
    juce::StringArray folders() const;
    void setFolders (const juce::StringArray& newFolders); // scelte da Franco (anche nessuna)
    void useDefaultFolders();
    bool usesDefaultFolders() const;
    juce::StringArray defaultFolders() const;

    // --- I plugin che non si sono lasciati esaminare ---
    struct Failure
    {
        juce::String format, identifier, reason; // reason: "Crashed in scan", "Took too long"...
    };
    std::vector<Failure> failures() const;
    static juce::String nameOf (const Failure&); // dal file: "BrokenThing" da ".../BrokenThing.vst3"

    // --- Nascosti dai menu (restano nella lista, si riaccendono col clic destro) ---
    bool isHidden (const juce::PluginDescription&) const;
    void setHidden (const juce::PluginDescription&, bool hidden);

    // I plugin da mostrare nei menu: trovati, non nascosti, in ordine di nome
    juce::Array<juce::PluginDescription> visiblePlugins() const;

    // Il menu dei synth plugin per lo strumento di una traccia (spuntato current, se c'è): per nome e per marca,
    // e in fondo "Find plugins (Settings)...". Vale per la pagina Instrument e per il tasto destro sulla traccia
    juce::PopupMenu instrumentMenu (const juce::PluginDescription* current,
                                    std::function<void (const juce::PluginDescription&)> choose,
                                    std::function<void()> findPlugins) const;

    // --- La ricerca ---
    // Esamina un plugin e dice cosa c'è dentro; quello vero lancia il processo a parte, i test ne mettono uno finto
    struct ScanResult
    {
        juce::OwnedArray<juce::PluginDescription> found;
        juce::String failure; // vuoto = andato bene
    };
    using Scanner = std::function<void (const juce::String& format, const juce::String& identifier,
                                        const juce::StringArray& folders, ScanResult& result)>;
    void setScanner (Scanner newScanner) { scanner = std::move (newScanner); }

    // Cerca nelle cartelle: esamina i plugin nuovi o cambiati, toglie quelli spariti.
    // again = riesamina tutto, anche gli scartati. Dal thread che la chiama (i test); startScan la fa in sottofondo.
    void scanNow (bool again = false);
    void startScan (bool again = false);
    void rescanOne (const juce::String& format, const juce::String& identifier); // "Scan again" su una riga
    void stopScan();
    bool isScanning() const;
    juce::String scanProgress() const; // "Scanning 3 of 14: Surge XT"; vuoto quando ha finito

    // "Found 14 · 1 skipped"
    juce::String describe() const;

    void save() const;

    // --- Il processo a parte ---
    static bool isScanCommand (const juce::StringArray& args);
    static int runScanCommand (const juce::StringArray& args); // dentro il processo a parte: esamina e scrive il risultato

private:
    class ScanThread;

    void load();
    void scanList (const juce::StringArray& onlyThese, bool again, const juce::String& onlyFormat);
    void setProgress (const juce::String& text);
    void addFailure (const Failure& failure);
    void removeFailure (const juce::String& format, const juce::String& identifier);
    static void scanInChildProcess (const juce::String& format, const juce::String& identifier,
                                    const juce::StringArray& folders, ScanResult& result);

    juce::File file;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownList;
    Scanner scanner = scanInChildProcess;

    mutable juce::CriticalSection lock; // la lista si tocca anche dal thread della ricerca
    juce::StringArray chosenFolders;
    bool ownFolders = false; // Franco ha cambiato le cartelle: valgono chosenFolders
    std::vector<Failure> failed;
    juce::StringArray hidden; // createIdentifierString() dei plugin nascosti
    juce::String progress;
    std::unique_ptr<ScanThread> thread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibrary)
};
