// Test dei plugin degli altri: le cartelle, la ricerca con un esaminatore finto, scartati e nascosti (fase 1);
// il plugin nella traccia, nel brano e quando manca (fase 2)
#include "../src/PluginLibrary.h"
#include "../src/PluginHost.h"
#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "../src/Automation.h"
#include "TestCheck.h"

namespace
{
    // Finti plugin VST3: cartelle "Nome.vst3" (la ricerca di JUCE guarda solo il nome e che ci siano)
    juce::File fakePlugin (const juce::File& folder, const juce::String& name)
    {
        auto bundle = folder.getChildFile (name + ".vst3");
        bundle.createDirectory();
        return bundle;
    }

    int countVst3 (const PluginLibrary& library)
    {
        int count = 0;

        for (const auto& type : const_cast<PluginLibrary&> (library).known().getTypes())
            if (type.pluginFormatName == "VST3")
                ++count;

        return count;
    }

    bool hasVst3Failure (const PluginLibrary& library, const juce::String& name, const juce::String& reason)
    {
        for (const auto& f : library.failures())
            if (f.format == "VST3" && PluginLibrary::nameOf (f) == name && f.reason == reason)
                return true;

        return false;
    }
}

void runPluginLibraryTests()
{
    std::cout << "Plugin degli altri: cartelle, ricerca, scartati, nascosti\n";

    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::createTempFile ("sol-plugins");
    root.createDirectory();
    const auto folder = root.getChildFile ("vst3");
    folder.createDirectory();
    const auto listFile = root.getChildFile ("plugins.xml");

    fakePlugin (folder, "Alpha");
    const auto beta = fakePlugin (folder, "Beta");
    fakePlugin (folder, "Crashy");

    // L'esaminatore finto: Alpha è uno strumento, Beta un effetto, Crashy fa cadere il processo
    int vst3Calls = 0;
    auto fakeScanner = [&vst3Calls] (const juce::String& format, const juce::String& id, const juce::StringArray&,
                                     PluginLibrary::ScanResult& result)
    {
        if (format != "VST3")
            return;

        ++vst3Calls;
        const juce::File file (id);

        if (file.getFileNameWithoutExtension() == "Crashy")
        {
            result.failure = "Crashed in scan, skipped";
            return;
        }

        auto* type = result.found.add (new juce::PluginDescription());
        type->name = file.getFileNameWithoutExtension();
        type->manufacturerName = "Test maker";
        type->pluginFormatName = "VST3";
        type->fileOrIdentifier = id;
        type->lastFileModTime = file.getLastModificationTime();
        type->uniqueId = type->name.hashCode();
        type->isInstrument = type->name == "Alpha";
    };

    {
        PluginLibrary library (listFile);
        library.setScanner (fakeScanner);

        check (library.usesDefaultFolders() && library.folders() == library.defaultFolders()
                   && library.defaultFolders().joinIntoString (";").contains ("vst3")
                   && library.defaultFolders().joinIntoString (";").contains ("lv2"),
               "senza scelta di Franco si cerca nelle cartelle solite di VST3 e LV2");

        library.setFolders ({ folder.getFullPathName() });
        check (! library.usesDefaultFolders() && library.folders() == juce::StringArray (folder.getFullPathName()),
               "Add folder: valgono le cartelle scelte");

        library.scanNow();
        check (countVst3 (library) == 2 && vst3Calls == 3,
               "la ricerca esamina i 3 plugin e tiene i 2 buoni");
        check (hasVst3Failure (library, "Crashy", "Crashed in scan, skipped"),
               "quello che si pianta finisce tra gli scartati, col motivo");
        check (library.describe().contains ("skipped"), "la riga di stato dice quanti scartati (" + library.describe() + ")");

        vst3Calls = 0;
        library.scanNow();
        check (vst3Calls == 0 && countVst3 (library) == 2,
               "rifare la ricerca non riesamina i plugin già visti né quello scartato");

        library.scanNow (true);
        check (vst3Calls == 3 && countVst3 (library) == 2 && hasVst3Failure (library, "Crashy", "Crashed in scan, skipped"),
               "Scan everything again riesamina tutti, anche lo scartato");

        // Nascosto dai menu: resta nella lista
        juce::PluginDescription alpha;

        for (const auto& type : library.known().getTypes())
            if (type.name == "Alpha")
                alpha = type;

        library.setHidden (alpha, true);
        const auto visible = library.visiblePlugins();
        check (library.isHidden (alpha) && countVst3 (library) == 2
                   && std::none_of (visible.begin(), visible.end(), [] (const auto& t) { return t.name == "Alpha"; })
                   && std::any_of (visible.begin(), visible.end(), [] (const auto& t) { return t.name == "Beta"; }),
               "Hide from menus: Alpha resta nella lista ma non nei menu");

        // Scan again su un solo plugin
        vst3Calls = 0;
        library.rescanOne ("VST3", folder.getChildFile ("Crashy.vst3").getFullPathName());

        for (int i = 0; i < 100 && library.isScanning(); ++i)
            juce::Thread::sleep (20);

        check (vst3Calls == 1 && hasVst3Failure (library, "Crashy", "Crashed in scan, skipped"),
               "Scan again su una riga esamina solo quel plugin (in sottofondo)");
    }

    {
        PluginLibrary reopened (listFile);
        reopened.setScanner (fakeScanner);
        check (countVst3 (reopened) == 2 && reopened.folders() == juce::StringArray (folder.getFullPathName())
                   && hasVst3Failure (reopened, "Crashy", "Crashed in scan, skipped"),
               "riaprendo Sol DAW la lista, le cartelle e gli scartati ci sono ancora (plugins.xml)");

        juce::PluginDescription alpha;

        for (const auto& type : reopened.known().getTypes())
            if (type.name == "Alpha")
                alpha = type;

        check (reopened.isHidden (alpha), "anche il plugin nascosto resta nascosto");

        // Beta disinstallato: alla prossima ricerca sparisce
        beta.deleteRecursively();
        reopened.scanNow();
        const auto types = reopened.known().getTypes();
        check (countVst3 (reopened) == 1 && std::none_of (types.begin(), types.end(), [] (const auto& t) { return t.name == "Beta"; }),
               "un plugin tolto dalla cartella esce dalla lista");

        reopened.setFolders ({});
        check (! reopened.usesDefaultFolders() && reopened.folders().isEmpty(),
               "Remove folder sull'ultima: nessuna cartella (non si torna da sole a quelle solite)");
        reopened.useDefaultFolders();
        check (reopened.usesDefaultFolders() && reopened.folders() == reopened.defaultFolders(),
               "Usual folders: di nuovo quelle solite");
    }

    check (PluginLibrary::nameOf ({ "VST3", "/home/x/.vst3/BrokenThing.vst3", {} }) == "BrokenThing"
               && PluginLibrary::nameOf ({ "LV2", "http://lsp-plug.in/plugins/lv2/comp", {} }) == "comp",
           "il nome di uno scartato: dal file VST3 o dall'indirizzo LV2");

    // Il processo a parte
    check (PluginLibrary::isScanCommand ({ "--scan-plugin", "VST3", "/x/A.vst3", "/tmp/out.xml" })
               && ! PluginLibrary::isScanCommand ({ "--scan-plugin" }) && ! PluginLibrary::isScanCommand ({}),
           "Sol DAW riconosce quando è lanciato solo per esaminare un plugin");

    const auto out = root.getChildFile ("scanned.xml");
    const auto code = PluginLibrary::runScanCommand ({ "--scan-plugin", "NoSuchFormat", "/x/A.vst3", out.getFullPathName() });
    const auto xml = juce::parseXML (out);
    check (code == 0 && xml != nullptr && xml->hasTagName ("SCANNED") && xml->getNumChildElements() == 0,
           "il processo a parte scrive cosa ha trovato (qui niente) e finisce bene");

    root.deleteRecursively();
}

//==============================================================================
// Fase 2: il plugin nella catena della traccia (pagina Plugins), nel brano, e quando manca


namespace
{
    // Lo stato di un plugin che su questo computer non c'è (il brano viene da un altro PC)
    juce::MemoryBlock ghostState()
    {
        juce::PluginDescription ghost;
        ghost.name = "Ghost";
        ghost.manufacturerName = "Nobody";
        ghost.pluginFormatName = "VST3";
        ghost.fileOrIdentifier = "/nowhere/Ghost.vst3";
        ghost.uniqueId = 1234;

        juce::XmlElement xml ("PluginHost");
        xml.addChildElement (ghost.createXml().release());
        xml.createNewChildElement ("State")->addTextElement (juce::MemoryBlock ("knobs", 5).toBase64Encoding());

        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        return block;
    }
}

void runPluginHostTests()
{
    std::cout << "Plugin degli altri: nella traccia, nel brano, mancanti\n";
    juce::ScopedJuceInitialiser_GUI gui;

    {
        PluginHost host;
        const auto state = ghostState();
        host.setStateInformation (state.getData(), (int) state.getSize());
        check (host.isMissing() && host.getName() == "Ghost" && host.getDescription().manufacturerName == "Nobody",
               "un plugin che non c'è resta mancante, ma sa come si chiama e di chi è");

        juce::MemoryBlock saved;
        host.getStateInformation (saved);
        PluginHost again;
        again.setStateInformation (saved.getData(), (int) saved.getSize());
        juce::MemoryBlock savedAgain;
        again.getStateInformation (savedAgain);
        check (saved == savedAgain && saved == state, "risalvando il brano le sue regolazioni restano com'erano");

        host.prepareToPlay (44100.0, 256);
        juce::AudioBuffer<float> buffer (2, 256);

        for (int i = 0; i < 256; ++i)
            buffer.setSample (0, i, 0.25f), buffer.setSample (1, i, -0.5f);

        juce::MidiBuffer midi;
        host.processBlock (buffer, midi);
        check (juce::exactlyEqual (buffer.getSample (0, 100), 0.25f) && juce::exactlyEqual (buffer.getSample (1, 100), -0.5f),
               "mancante, il suono passa com'è");
    }

    // Nel brano: i plugin della traccia stanno a parte dagli effetti, e tornano uguali
    {
        const auto state = ghostState();
        ProjectData project;
        TrackData track;
        track.name = "Bass";
        track.plugins.push_back ({ PluginHost::type, 7, false, state.toBase64Encoding() });
        track.effects.push_back ({ "utility", 8, true, {} });
        project.tracks.push_back (std::move (track));

        const auto xml = ProjectFile::toXml (project);
        const auto loaded = ProjectFile::fromXml (*xml);
        check (loaded.has_value() && loaded->tracks.size() == 1 && loaded->tracks[0].plugins.size() == 1
                   && loaded->tracks[0].effects.size() == 1 && loaded->tracks[0].plugins[0].type == PluginHost::type
                   && loaded->tracks[0].plugins[0].id == 7 && ! loaded->tracks[0].plugins[0].on
                   && loaded->tracks[0].effects[0].type == "utility",
               "il file del brano tiene i plugin (<Plugin>) separati dagli effetti (<Effect>), con lo stato e il Bypass");

        AudioEngine engine;
        engine.prepareToPlay (256, 44100.0);
        engine.applyProject (std::move (project));
        const auto captured = engine.captureProject();
        check (captured.tracks.size() == 1 && captured.tracks[0].plugins.size() == 1
                   && captured.tracks[0].plugins[0].state == state.toBase64Encoding() && captured.tracks[0].effects.size() == 1,
               "il motore apre il brano col plugin mancante e lo risalva uguale");

        engine.releaseResources();
    }

    // Un synth plugin come strumento della traccia (fase 3): nel brano resta anche se su questo computer manca
    {
        const auto state = ghostState();
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        ProjectData project;
        TrackData track;
        track.name = "Lead";
        track.instrumentState = std::move (xml);
        project.tracks.push_back (std::move (track));

        const auto saved = ProjectFile::toXml (project);
        const auto loaded = ProjectFile::fromXml (*saved);
        check (loaded.has_value() && loaded->tracks[0].instrumentState != nullptr
                   && loaded->tracks[0].instrumentState->hasTagName ("PluginHost"),
               "il file del brano tiene il synth plugin come strumento della traccia");

        AudioEngine engine;
        engine.prepareToPlay (256, 44100.0);
        engine.applyProject (std::move (project));
        const auto& lead = engine.getTrack (0);
        check (lead.plays (AudioEngine::InstrumentKind::plugin) && lead.pluginInstrument.isMissing()
                   && lead.pluginInstrument.getName() == "Ghost",
               "aperto il brano la traccia suona il plugin (qui mancante: muta, ma sa quale)");

        const auto captured = engine.captureProject();
        const auto again = captured.tracks[0].instrumentState != nullptr
                         ? captured.tracks[0].instrumentState->toString() : juce::String();
        check (again == juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize())->toString(),
               "risalvato, lo strumento plugin mancante resta uguale (nome, marca, regolazioni)");

        engine.releaseResources();
    }

    // Con un plugin vero, se sul computer c'è (Surge XT Effects): si carica, suona, si risalva e si ricarica
    const juce::File surge ("/usr/lib/vst3/Surge XT Effects.vst3");

    if (! surge.exists())
    {
        std::cout << "  (Surge XT Effects non installato: prova col plugin vero saltata)\n";
        return;
    }

    juce::SharedResourcePointer<PluginLibrary> library;
    juce::OwnedArray<juce::PluginDescription> found;

    for (auto* format : library->formats().getFormats())
        if (format->getName() == "VST3")
            format->findAllTypesForFile (found, surge.getFullPathName());

    check (! found.isEmpty(), "Surge XT Effects si lascia esaminare");

    if (found.isEmpty())
        return;

    EffectChain chain;
    chain.prepare (44100.0, 256);
    auto* slot = chain.add (PluginHost::type);
    auto* host = slot != nullptr ? dynamic_cast<PluginHost*> (slot->processor.get()) : nullptr;
    juce::String error;
    check (host != nullptr && host->load (*found[0], error) && ! host->isMissing() && host->getName() == "Surge XT Effects",
           "Surge XT Effects entra nella catena della traccia " + error);

    if (host == nullptr || host->isMissing())
        return;

    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;

    for (int block = 0; block < 20; ++block)
    {
        for (int i = 0; i < 256; ++i)
            buffer.setSample (0, i, std::sin ((float) (block * 256 + i) * 0.05f) * 0.3f), buffer.setSample (1, i, buffer.getSample (0, i));

        chain.process (buffer, midi);
    }

    check (buffer.getMagnitude (0, 256) < 4.0f, "suona venti blocchi senza scoppiare");

    juce::MemoryBlock saved;
    host->getStateInformation (saved);
    PluginHost reloaded;
    reloaded.prepareToPlay (44100.0, 256);
    reloaded.setStateInformation (saved.getData(), (int) saved.getSize());
    check (! reloaded.isMissing() && reloaded.getName() == "Surge XT Effects",
           "salvato e riaperto, torna lo stesso plugin");

    // Surge XT come strumento: le note diventano suono
    const juce::File surgeSynth ("/usr/lib/vst3/Surge XT.vst3");

    if (! surgeSynth.exists())
    {
        std::cout << "  (Surge XT non installato: prova dello strumento vero saltata)\n";
        return;
    }

    juce::OwnedArray<juce::PluginDescription> synths;

    for (auto* format : library->formats().getFormats())
        if (format->getName() == "VST3")
            format->findAllTypesForFile (synths, surgeSynth.getFullPathName());

    PluginHost instrument;
    instrument.prepareToPlay (44100.0, 256);
    check (! synths.isEmpty() && synths[0]->isInstrument && instrument.load (*synths[0], error),
           "Surge XT si carica come strumento " + error);

    if (instrument.isMissing())
        return;

    juce::MidiBuffer notes;
    notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    auto loudest = 0.0f;

    for (int block = 0; block < 40; ++block)
    {
        juce::AudioBuffer<float> out (2, 256);
        out.clear();
        instrument.processBlock (out, notes);
        notes.clear();
        loudest = std::max (loudest, out.getMagnitude (0, 256));
    }

    check (loudest > 0.001f && loudest < 4.0f, "una nota a Surge XT fa suono (" + juce::String (loudest, 3) + ")");

    // Fase 4: le manopole dei plugin nelle corsie di automazione (il synth della traccia e i plugin della pagina Plugins)
    {
        AudioEngine engine;
        engine.prepareToPlay (256, 44100.0);

        ProjectData project;
        TrackData lead;
        lead.name = "Lead";
        PluginHost scratchHost;
        scratchHost.prepareToPlay (44100.0, 256);
        scratchHost.load (*synths[0], error);
        lead.instrumentState = scratchHost.getStateXml(); // Surge XT come strumento

        juce::MemoryBlock effectState;
        host->getStateInformation (effectState); // Surge XT Effects, nella pagina Plugins
        lead.plugins.push_back ({ PluginHost::type, 41, true, effectState.toBase64Encoding() });
        project.tracks.push_back (std::move (lead));
        engine.applyProject (std::move (project));

        auto* track = engine.findTrack (engine.getTrack (0).midi.getId());
        const auto parameters = Automation::parametersOf (engine, *track);
        juce::String synthKnob, effectKnob;
        auto synthCount = 0, effectCount = 0;
        auto grouped = false;

        for (const auto& parameter : parameters)
        {
            if (parameter.id.startsWith ("plugin:"))
            {
                ++synthCount;
                grouped = grouped || parameter.section.endsWith ("1-40");

                if (synthKnob.isEmpty() && parameter.id.isNotEmpty())
                    synthKnob = parameter.id;
            }

            if (parameter.id.startsWith ("pl41:"))
            {
                ++effectCount;

                if (effectKnob.isEmpty())
                    effectKnob = parameter.id;
            }
        }

        check (synthCount > 40 && grouped && effectCount > 0,
               "le manopole di Surge XT (" + juce::String (synthCount) + ") e di Surge XT Effects (" + juce::String (effectCount)
                   + ") si possono automatizzare; quelle tante vanno a gruppi di 40");

        Automation::apply (*track, synthKnob, 0.25f);
        const auto synthValue = Automation::read (*track, synthKnob);
        Automation::apply (*track, effectKnob, 0.75f);
        const auto effectValue = Automation::read (*track, effectKnob);
        check (synthValue.has_value() && std::abs (*synthValue - 0.25f) < 0.02f && effectValue.has_value() && std::abs (*effectValue - 0.75f) < 0.02f,
               "la curva muove la manopola del synth e quella del plugin, e si rilegge (" + Automation::nameOf (*track, synthKnob) + ")");

        AutomationLane lane;
        lane.parameter = synthKnob;
        lane.points = { { 0.0, 0.1f }, { 4.0, 0.9f } };
        Automation::applyAll (*track, { lane }, 2.0);
        const auto middle = Automation::read (*track, synthKnob);
        check (middle.has_value() && std::abs (*middle - 0.5f) < 0.03f, "a metà della curva la manopola è a metà");

        check (Automation::text (*track, synthKnob, 0.5f).isNotEmpty() && ! Automation::read (*track, "pl999:1").has_value(),
               "il valore si legge come lo scrive il plugin; un plugin tolto non risponde più");

        engine.releaseResources();
    }
}
