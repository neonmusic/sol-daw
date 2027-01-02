#include "MainComponent.h"
#include "AetherLink.h"
#include "PluginWindow.h"
#include "ClipEditing.h"
#include "ControllerPages.h"
#include <map>
#include "RenderPanel.h"
#include "VideoExport.h"
#include "FileDialogs.h"
#include "OfflineRender.h"
#include "SongTemplates.h"
#include "HelpWindows.h"
#include "ManualWindow.h"
#include "AudioToMidi.h"
#include "AudioClips.h"
#include "SolColours.h"
#include "SynthPresets.h"
#include "synth/SynthLibrary.h"
#include "effects/DrillProcessor.h"
#include "effects/MorphProcessor.h"

#if SOL_PERSONAL_VOICE
 #include "voice/SolVoice.h"
#endif

namespace
{
    constexpr auto audioSettingsKey = "audioDeviceState";
    constexpr auto countInKey = "countIn";
    constexpr auto arrangementHeightKey = "arrangementHeight";
    constexpr auto detailOpenKey = "detailOpen";
    constexpr auto detailPageKey = "detailPage";
    constexpr auto libraryOpenKey = "libraryOpen";
    constexpr auto libraryWidthKey = "libraryWidth";
    constexpr int reopenBarHeight = 20;
    constexpr int menuBarHeight = 24;

    // Il divisorio non può far sparire né le tracce né il piano roll
    constexpr int minimumArrangementHeight = 80;
    constexpr int minimumPianoRollHeight = 150;
    constexpr int dividerHeight = 8;

    // La Libreria: larga 200 all'inizio, tra 170 e 400, e alle tracce restano almeno 400 pixel
    constexpr int defaultLibraryWidth = 200;
    constexpr int minimumLibraryWidth = 170;
    constexpr int maximumLibraryWidth = 400;
    constexpr int minimumTracksWidth = 400;
    constexpr int libraryStripWidth = 18;
    constexpr int timerHz = 30; // aggiornamento della posizione

    // Le impostazioni finiscono in ~/.config/SolDaw/SolDaw.settings (Sol DAW VR, provata sul PC, ha le sue: non
    // tocca quelle della Sol DAW vera)
    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolDaw";
       #if SOL_VR
        options.folderName      = ".config/SolDawVR";
       #else
        options.folderName      = ".config/SolDaw";
       #endif
        options.filenameSuffix  = ".settings";
        return options;
    }

    // Battuta . movimento . tick (960 tick per movimento), a partire da 1 . 1 . 000.
    // Durante il conteggio: le battute che mancano all'inizio.
    juce::String formatPosition (double beats)
    {
        if (beats < 0.0)
            return "Count-in " + juce::String ((int) std::ceil (-beats / Transport::beatsPerBar));

        const auto wholeBeats = (long long) std::floor (beats);
        const auto bar  = wholeBeats / Transport::beatsPerBar + 1;
        const auto beat = wholeBeats % Transport::beatsPerBar + 1;
        const auto tick = (int) ((beats - (double) wholeBeats) * 960.0);

        return juce::String (bar) + " . " + juce::String (beat) + " . "
             + juce::String (tick).paddedLeft ('0', 3);
    }
}

MainComponent::MainComponent (bool forPicture)
{
    settings.setStorageParameters (settingsOptions());

    savedAudioState = settings.getUserSettings()->getXmlValue (audioSettingsKey);
    setAudioChannels (0, 2, savedAudioState.get()); // all'inizio nessun ingresso, due uscite
   #if SOL_VR
    usingFallbackDevice = false; // nel visore la scheda è sempre "Godot", che Sol DAW VR aggiunge subito dopo
   #else
    usingFallbackDevice = AppSettings::savedDeviceMissing (savedAudioState.get(), deviceManager.getAudioDeviceSetup().outputDeviceName);
   #endif

    deviceManager.addMidiInputDeviceCallback ({}, this);
   #if SOL_VR
    enableNewMidiInputs();
    midiDevicesChanged = juce::MidiDeviceListConnection::make ([this] { enableNewMidiInputs(); });
    FileDialogs::onOpening = [safeThis = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safeThis != nullptr)
            safeThis->showFilesNotice();
    };
   #endif
    deviceManager.addChangeListener (this);

    // I controlli non prendono il focus, così la barra spaziatrice arriva sempre a Play/Stop
    menuBar.setWantsKeyboardFocus (false);
    addAndMakeVisible (menuBar);
    addAndMakeVisible (logo); // sopra la riga del menu, al centro

    playButton.setWantsKeyboardFocus (false);
    playButton.onClick = [this] { togglePlayStop(); };
    addAndMakeVisible (playButton);

    for (auto* skip : { &startButton, &endButton })
    {
        skip->setWantsKeyboardFocus (false);
        skip->setTooltip (skip->getButtonText());
        addAndMakeVisible (*skip);
    }

    startButton.onClick = [this] { arrangement.goToStart(); };
    endButton.onClick = [this] { arrangement.goToEnd(); };

    recordButton.setWantsKeyboardFocus (false);
    recordButton.setTooltip ("Record on the armed tracks: the MIDI keyboard and the audio interface inputs (R key)");
    recordButton.setColour (juce::TextButton::buttonOnColourId, SolColours::accent);
    recordButton.onClick = [this] { toggleRecording(); };
    addAndMakeVisible (recordButton);

    bpmLabel.setText ("BPM", juce::dontSendNotification);
    bpmLabel.attachToComponent (&bpmSlider, true);
    bpmSlider.setSliderStyle (juce::Slider::IncDecButtons);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 22);
    bpmSlider.setRange (20.0, 300.0, 1.0);
    bpmSlider.setValue (engine.transport.getBpm(), juce::dontSendNotification);
    bpmSlider.setWantsKeyboardFocus (false);
    bpmSlider.onValueChange = [this] { engine.transport.setBpm (bpmSlider.getValue()); };
    bpmSlider.setTooltip ("The tempo of the song. With tempo changes (AUTO) it shows the tempo where you are and changing it "
                          "moves the whole TEMPO line. Right-click: tempo changes");
    bpmSlider.addMouseListener (this, true); // il tasto destro: i cambi di tempo
    bpmLabel.addMouseListener (this, false);
    addAndMakeVisible (bpmSlider);

    metronomeToggle.setToggleState (engine.metronome.isEnabled(), juce::dontSendNotification);
    metronomeToggle.setWantsKeyboardFocus (false);
    metronomeToggle.onClick = [this] { engine.metronome.setEnabled (metronomeToggle.getToggleState()); };
    addAndMakeVisible (metronomeToggle);

    countInToggle.setToggleState (settings.getUserSettings()->getBoolValue (countInKey, true), juce::dontSendNotification);
    countInToggle.setTooltip ("Before recording from stop, the metronome counts 2 bars");
    countInToggle.setWantsKeyboardFocus (false);
    countInToggle.onClick = [this]
    {
        settings.getUserSettings()->setValue (countInKey, countInToggle.getToggleState());
        settings.saveIfNeeded();
    };
    addAndMakeVisible (countInToggle);

    loopToggle.setToggleState (engine.transport.isLooping(), juce::dontSendNotification);
    loopToggle.setWantsKeyboardFocus (false);
    loopToggle.onClick = [this] { updateLoop(); };
    addAndMakeVisible (loopToggle);

    loopBarsSlider.setSliderStyle (juce::Slider::IncDecButtons);
    loopBarsSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 22);
    loopBarsSlider.setRange (1.0, 64.0, 1.0);
    loopBarsSlider.setValue (engine.transport.getLoopLengthBeats() / Transport::beatsPerBar, juce::dontSendNotification);
    loopBarsSlider.setWantsKeyboardFocus (false);
    loopBarsSlider.onValueChange = [this] { updateLoop(); };
    addAndMakeVisible (loopBarsSlider);

    loopBarsLabel.setText ("bars", juce::dontSendNotification);
    addAndMakeVisible (loopBarsLabel);

    positionLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 17.0f, juce::Font::plain));
    positionLabel.setJustificationType (juce::Justification::centred);
    positionLabel.setColour (juce::Label::backgroundColourId, SolColours::window.darker (0.5f));
    positionLabel.setColour (juce::Label::outlineColourId, SolColours::outline);
    positionLabel.setColour (juce::Label::textColourId, SolColours::accentLight);
    positionLabel.setText (formatPosition (0.0), juce::dontSendNotification);
    addAndMakeVisible (positionLabel);

    referenceSwitch.onNoReference = [this] { showDetailPage (DetailPanel::Page::reference); };
    addAndMakeVisible (referenceSwitch);


    // Prima di togliere una traccia si chiude la finestra del suo synth
    engine.onTrackRemoving = [this] (AudioEngine::Track& track)
    {
        closeSynthWindow (track.midi.getId());
        detail.releaseSynth (track.midi.getId());
    };

    arrangement.onSelectionChanged = [this] { selectionChanged(); };
    arrangement.onClipDoubleClicked = [this]
    {
        const auto* clip = openClip.getClip();
        detail.showPage (clip != nullptr && clip->showInTracker ? DetailPanel::Page::tracker : DetailPanel::Page::notes);
        setDetailOpen (true);
    };
    arrangement.addMouseListener (this, true); // per sapere quale vista è attiva
    detail.addMouseListener (this, true);

    // Pannello Dettaglio: pagina e aperto/chiuso come l'ultima volta
    detail.isSynthInWindow = [this] (int trackId) { return synthWindows.count (trackId) > 0; };
    detail.onBringSynthBack = [this] (int trackId) { closeSynthWindow (trackId); };
    detail.onFindPlugins = [this] { openSettings (SettingsWindow::Page::plugins); };

    // Automate ▾ nella finestra di un plugin: di chi è (il synth di una traccia, o un plugin della sua pagina
    // Plugins), poi la corsia sotto quella traccia
    PluginWindow::onAutomate = [this] (const PluginHost& host, const juce::String& parameterId, bool write)
    {
        for (int i = 0; i < engine.getNumTracks(); ++i)
        {
            const auto& track = engine.getTrack (i);
            juce::String id;

            if (&track.pluginInstrument == &host)
                id = "plugin:" + parameterId;

            for (const auto& slot : track.plugins.getSlots())
                if (slot->processor.get() == &host)
                    id = "pl" + juce::String (slot->id) + ":" + parameterId;

            if (id.isNotEmpty())
            {
                arrangement.showAutomationLane (track.midi.getId(), id, write);
                return;
            }
        }

        // Un plugin del Master (Aether): la corsia sotto il Master
        for (const auto& slot : engine.masterPlugins.getSlots())
            if (slot->processor.get() == &host)
                arrangement.showAutomationLane (AudioEngine::masterLanesId, "pl" + juce::String (slot->id) + ":" + parameterId, write);
    };
    detail.onChooseInstrument = [this] (int trackId, AudioEngine::InstrumentKind kind) { withInstrument (trackId, kind, false, nullptr); };
    detail.onChoosePluginInstrument = [this] (int trackId, const juce::PluginDescription& chosen) { choosePluginInstrument (trackId, chosen); };
    arrangement.onImportVideoRequested = [this] { importVideo(); };
    arrangement.onShowVideoMonitor = [this] { showVideoMonitor(); };
    arrangement.onExportVideoRequested = [this] { exportVideo(); };

    // Print di Sol Sequencer: la clip sulla traccia (Ctrl+Z la toglie), o su una copia nuova della traccia, subito sotto,
    // con lo stesso suono ma senza clip e senza sequencer. La pagina Sequencer resta dov'è
    detail.onPrintSequencer = [this] (int trackId, Clip clip, bool onNewTrack)
    {
        auto* track = engine.findTrack (trackId);

        if (track == nullptr)
            return;

        if (onNewTrack)
        {
            const auto name = track->midi.name;
            track = engine.duplicateTrack (trackId);

            if (track == nullptr)
                return;

            track->midi.name = name + " print";
            track->midi.setClips ({});
            track->midi.setAutomation ({});
            track->steps.setState ({});
            track->steps.setDrumKit (track->getInstrumentKind() == AudioEngine::InstrumentKind::drum);
            engine.selectTrack (trackId); // la pagina resta sul sequencer di prima
        }

        engine.history.beginEdit (track->midi);
        track->midi.setClips (ClipEditing::placeClip (track->midi.getClips(), std::move (clip)));
        arrangement.refresh();
    };
    detail.onCloseRequested = [this] { setDetailOpen (false); };
    detail.onPageChanged = [this] (DetailPanel::Page page)
    {
        // Il clip aperto si ricorda se lo guardi nel piano roll o nel tracker
        if (page == DetailPanel::Page::notes || page == DetailPanel::Page::tracker)
            openClip.setShowInTracker (page == DetailPanel::Page::tracker);

        settings.getUserSettings()->setValue (detailPageKey, (int) page);
        settings.saveIfNeeded();
    };
    detail.showPage ((DetailPanel::Page) juce::jlimit (0, 5, settings.getUserSettings()->getIntValue (detailPageKey, 0)));
    mixer.onSelectTrack = [this] (int trackId) { arrangement.selectTrack (trackId); };

    // La pagina Audio: gli appunti sono quelli della vista tracce, i file nuovi vanno nella cartella Audio del brano
    audioEditor.onCopy = [this] (const Clip& copied) { arrangement.setClipboard (copied); };
    audioEditor.getClipboard = [this] { return arrangement.getClipboard(); };
    arrangement.getAudioFolder = [this] { return audioEditor.getAudioFolder(); };
    arrangement.onExportClipMidi = [this] (int trackId, int clipId) { exportClipMidi (trackId, clipId); };
    audioEditor.getAudioFolder = [this]
    {
        const auto song = projects.getProjectFile();
        return song != juce::File() ? AudioClips::folderFor (song) : ProjectFile::songsFolder().getChildFile ("Audio");
    };
    audioEditor.onOpenClip = [this] (int trackId, int clipId) { arrangement.showClip (trackId, clipId); };
    audioEditor.onChanged = [this] { arrangement.refresh(); };
    audioEditor.onWarning = [this] (const juce::String& title, const juce::String& message) { showWarning (title, message); };
    mixer.onInputMenu = [this] (int trackId) { showInputMenu (trackId); };
    mixer.onAutomationChanged = [this] { arrangement.refresh(); };
    mixer.onShowEffects = [this] (int kind, int index)
    {
        if (kind == 0)
            arrangement.selectTrack (index);

        effectsView.showChannel (kind == 1 ? EffectsView::Kind::group : kind == 2 ? EffectsView::Kind::returnTrack
                               : kind == 3 ? EffectsView::Kind::master : EffectsView::Kind::track, index);
        showDetailPage (DetailPanel::Page::effects);
    };
    mixer.onShowMasterPlugins = [this]
    {
        detail.showMasterPlugins();
        showDetailPage (DetailPanel::Page::plugins);
    };
    detailOpen = settings.getUserSettings()->getBoolValue (detailOpenKey, true);
    addChildComponent (detail);
    detail.setVisible (detailOpen);

    reopenDetailButton.setWantsKeyboardFocus (false);
    reopenDetailButton.setTooltip ("Reopen the Detail panel (Ctrl+Alt+L)");
    reopenDetailButton.onClick = [this] { setDetailOpen (true); };
    addChildComponent (reopenDetailButton);
    reopenDetailButton.setVisible (! detailOpen);

    arrangementHeight = settings.getUserSettings()->getIntValue (arrangementHeightKey, -1);
    divider.onDragStarted = [this] { arrangementHeightAtDragStart = arrangement.getHeight(); };
    divider.onDragged = [this] (int distanceY)
    {
        arrangementHeight = arrangementHeightAtDragStart + distanceY;
        resized();
    };
    divider.onDragEnded = [this]
    {
        arrangementHeight = arrangement.getHeight(); // la misura vera, dopo i limiti
        settings.getUserSettings()->setValue (arrangementHeightKey, arrangementHeight);
        settings.saveIfNeeded();
    };
    divider.onDoubleClicked = [this]
    {
        arrangementHeight = -1;
        settings.getUserSettings()->removeValue (arrangementHeightKey);
        settings.saveIfNeeded();
        resized();
    };
    addAndMakeVisible (divider);
    divider.setVisible (detailOpen);
    arrangement.onOpenSynth = [this] (int trackId) { openSynthWindow (trackId); };

    // Libreria: aperta/chiusa e larghezza come l'ultima volta
    library.onOpenSong = [this] (const juce::File& song) { projects.openProjectFile (song); };
    library.onHideRequested = [this] { setLibraryOpen (false); };
    library.onLoadOnTrack = [this] (const LibraryPanel::Drag& item)
    {
        // Un audio aperto sulla traccia scelta: prima la domanda, dove sta la linea di riproduzione
        if (item.kind == LibraryPanel::Drag::Kind::audio)
            askWhatToDoWithAudio (item.file, engine.indexOfTrack (engine.getSelectedTrackId()), engine.transport.getPositionInBeats());
        else if (engine.getSelectedTrack().isAudio)
            showWarning ("Audio track", "Presets and instruments go on a MIDI track: choose one and try again.");
        else
            putOnTrack (item, engine.getSelectedTrackId(), false);
    };
    library.onConvertToMidi = [this] (const juce::File& file)
    {
        // Da una traccia audio le note vanno su una traccia nuova
        const auto index = engine.getSelectedTrack().isAudio ? -1 : engine.indexOfTrack (engine.getSelectedTrackId());
        askWhatToDoWithAudio (file, index, engine.transport.getPositionInBeats());
    };
    arrangement.onBounceTrack = [this] (int trackId) { bounceTrack (trackId); };
    setUpDrillPrint();
    arrangement.onTrackToMidi = [this] (int trackId, AudioToMidi::Kind kind) { trackToMidi (trackId, kind); };
    arrangement.onTempoChanged = [this] { bpmSlider.setValue (engine.transport.getBpm(), juce::dontSendNotification); };
    arrangement.onLoopChanged = [this]
    {
        loopToggle.setToggleState (true, juce::dontSendNotification);
        loopBarsSlider.setValue (engine.transport.getLoopLengthBeats() / Transport::beatsPerBar, juce::dontSendNotification);
    };
    arrangement.onAudioDropped = [this] (const juce::File& file, int trackIndex, double beat) { askWhatToDoWithAudio (file, trackIndex, beat); };
    referenceView.onUseTempo = [this] (double bpm) { bpmSlider.setValue (bpm); }; // il cursore cambia anche il trasporto
    library.onUseAsReference = [this] (const juce::File& file)
    {
        referenceView.useFile (file);
        showDetailPage (DetailPanel::Page::reference);
    };
    arrangement.onItemDropped = [this] (const LibraryPanel::Drag& item, int trackId, bool isNewTrack) { putOnTrack (item, trackId, isNewTrack); };
   #if SOL_PERSONAL_VOICE
    arrangement.onSpeakPhrase = [this] (int trackId, double beat) { openSolVoice (trackId, beat); };
   #endif
    arrangement.onInstrumentMenu = [this] (int trackId) { showInstrumentMenu (trackId); };
    arrangement.onChooseInstrument = [this] (int trackId, AudioEngine::InstrumentKind kind) { withInstrument (trackId, kind, false, nullptr); };
    arrangement.onChoosePluginInstrument = [this] (int trackId, const juce::PluginDescription& chosen) { choosePluginInstrument (trackId, chosen); };
    arrangement.onFindPlugins = [this] { openSettings (SettingsWindow::Page::plugins); };

    // "Write BLEND" dal quadrato di Sol Pad: le corsie X e Y della sua traccia scrivono insieme
    SolPadProcessor::onWriteBlend = [this] (SolPadProcessor& pad)
    {
        for (int i = 0; i < engine.getNumTracks(); ++i)
            if (auto& track = engine.getTrack (i); &track.pad == &pad)
                arrangement.writeBlend (track.midi.getId());
    };
    arrangement.onInputMenu = [this] (int trackId) { showInputMenu (trackId); };
    library.onSearchFinished = [this]
    {
        activeView = ActiveView::library;
        grabKeyboardFocus();
        repaint();
    };
    library.addMouseListener (this, true);
    library.loadFolders();

    SolSamplerProcessor::onCreateSliceClip = [this] (SolSamplerProcessor& sampler) { createSliceClip (sampler); };
    addChildComponent (library);

    libraryWidth = settings.getUserSettings()->getIntValue (libraryWidthKey, -1);
    libraryDivider.onDragStarted = [this] { libraryWidthAtDragStart = library.getWidth(); };
    libraryDivider.onDragged = [this] (int distanceX)
    {
        libraryWidth = libraryWidthAtDragStart + distanceX;
        resized();
    };
    libraryDivider.onDragEnded = [this]
    {
        libraryWidth = library.getWidth(); // la misura vera, dopo i limiti
        settings.getUserSettings()->setValue (libraryWidthKey, libraryWidth);
        settings.saveIfNeeded();
    };
    libraryDivider.onDoubleClicked = [this]
    {
        libraryWidth = -1;
        settings.getUserSettings()->removeValue (libraryWidthKey);
        settings.saveIfNeeded();
        resized();
    };
    addChildComponent (libraryDivider);

    showLibraryButton.setWantsKeyboardFocus (false);
    showLibraryButton.setTooltip ("Show the Library (Ctrl+Alt+B)");
    showLibraryButton.onClick = [this] { setLibraryOpen (true); };
    addChildComponent (showLibraryButton);

    libraryOpen = ! forPicture && settings.getUserSettings()->getBoolValue (libraryOpenKey, true); // nelle foto chiusa
    library.setVisible (libraryOpen);
    libraryDivider.setVisible (libraryOpen);
    showLibraryButton.setVisible (! libraryOpen);
    addAndMakeVisible (arrangement);

    openClip.onNotesChanged = [this]
    {
        arrangement.repaint();
        pianoRoll.repaint();
        tracker.repaint();
    };

    // Le note di prova suonano con il synth della traccia del clip aperto
    pianoRoll.onPreviewNote = [this] (int pitch, bool isNoteOn)
    {
        auto* track = openClip.getTrack();
        engine.previewNote (track != nullptr ? track->getId() : engine.getSelectedTrackId(), pitch, isNoteOn);
    };
    tracker.onPreviewNote = pianoRoll.onPreviewNote;
    tracker.onSetTempo = [this] (double beat, double bpm, bool remember) { arrangement.setTempoChange (beat, bpm, remember); };
    tracker.onRemoveTempo = [this] (double beat) { arrangement.removeTempoChange (beat); };

    // Sulle tracce con Sol Drum il Tracker scrive il nome corto del pad (CAS, RUL, CHH...) al posto della nota
    tracker.nameForNote = [this] (int pitch)
    {
        auto* clipTrack = openClip.getTrack();
        auto* track = clipTrack != nullptr ? engine.findTrack (clipTrack->getId()) : nullptr;

        if (track == nullptr || track->getInstrumentKind() != AudioEngine::InstrumentKind::drum)
            return juce::String();

        const auto pad = DrumKit::padForNote (pitch);
        return pad >= 0 ? track->drum.getPadShortName (pad) : juce::String();
    };

    lastNoteLabel.setText ("Last MIDI note received: none", juce::dontSendNotification);
    lastNoteLabel.setFont (juce::FontOptions (12.0f));
    lastNoteLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addAndMakeVisible (lastNoteLabel);

    projects.onProjectLoaded = [this]
    {
        refreshControls();
        warnAboutMissingSamples();
    };
    projects.onTitleChanged = [this] (const juce::String& title)
    {
        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            if (window->getName() != title)
            {
                window->setName (title);
                library.refreshSongs(); // un brano salvato o aperto: la lista dei Brani si aggiorna
            }
    };

    pianoRoll.refresh();
    tracker.refresh();

    // Grande al massimo quanto lo schermo (meno la barra del titolo)
    setWantsKeyboardFocus (true);
    const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto available = screen != nullptr ? screen->userBounds.toNearestInt() : juce::Rectangle<int> (1280, 900);
    setSize (std::min (1280, available.getWidth()), std::min (900, available.getHeight() - 40));

    startTimerHz (timerHz);

    applyGeneralSettings (AppSettings::readGeneral (*settings.getUserSettings()));

    // A finestra aperta: prima l'introduzione (se accesa), poi il recupero dopo un crash o l'ultimo progetto
    if (forPicture)
        return;

    if (AppSettings::readGeneral (*settings.getUserSettings()).showIntro)
        playIntro (true);
    else
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safeThis != nullptr)
                safeThis->restoreAtStartup();
        });
}

AudioEngine::Track* MainComponent::trackNamed (const juce::String& name)
{
    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (engine.getTrack (i).midi.name.equalsIgnoreCase (name))
            return &engine.getTrack (i);

    return nullptr;
}

SolSynthProcessor* MainComponent::chooseTrackNamed (const juce::String& name)
{
    auto* track = trackNamed (name);

    if (track == nullptr)
        return nullptr;

    arrangement.selectTrack (track->midi.getId());
    detail.showPage (DetailPanel::Page::instrument);
    return &track->synth;
}

juce::Rectangle<int> MainComponent::toggleMuteForRecording (const juce::String& name)
{
    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (engine.getTrack (i).midi.name.equalsIgnoreCase (name))
            return getLocalArea (&arrangement, arrangement.toggleMute (i));

    return {};
}

juce::Rectangle<int> MainComponent::trackNameArea (const juce::String& name)
{
    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (engine.getTrack (i).midi.name.equalsIgnoreCase (name))
            return getLocalArea (&arrangement, arrangement.trackName (i));

    return {};
}

void MainComponent::recordOutputTo (const juce::File& wav)
{
    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return;

    wav.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();

    if (stream == nullptr)
        return;

    juce::WavAudioFormat format;
    auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (device->getCurrentSampleRate())
                                                                                   .withNumChannels (2)
                                                                                   .withBitsPerSample (24));
    if (writer == nullptr)
        return;

    outputRecordingThread.startThread();
    outputRecording = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), outputRecordingThread, 1 << 17);
    outputWriter = outputRecording.get();
}

void MainComponent::showDetailPage (const juce::String& name)
{
    using Page = DetailPanel::Page;
    const std::pair<const char*, Page> pages[] = { { "notes", Page::notes }, { "tracker", Page::tracker },
                                                   { "instrument", Page::instrument }, { "mixer", Page::mixer },
                                                   { "reference", Page::reference }, { "effects", Page::effects },
                                                   { "sequencer", Page::sequencer }, { "plugins", Page::plugins } };

    for (const auto& [pageName, page] : pages)
        if (name.equalsIgnoreCase (pageName))
            detail.showPage (page);
}

MainComponent::~MainComponent()
{
    PluginWindow::onAutomate = nullptr;
    PluginWindow::closeAll(); // i pannelli dei plugin via prima delle tracce
    SolPadProcessor::onWriteBlend = nullptr;
    stopTimer();
    menuBar.setModel (nullptr);
    SolSamplerProcessor::onCreateSliceClip = nullptr;
    DrillProcessor::describePrint = nullptr;
    DrillProcessor::onPrint = nullptr;
    MorphProcessor::describeRender = nullptr;
    MorphProcessor::onRender = nullptr;
    arrangement.removeMouseListener (this);
    detail.removeMouseListener (this);
    library.removeMouseListener (this);
    tunerWindow.reset();
   #if SOL_PERSONAL_VOICE
    voiceWindow.reset();
   #endif
    synthWindows.clear();

    SettingsWindow::close();

    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    outputWriter = nullptr;
    shutdownAudio();
    outputRecording = nullptr; // finisce di scrivere il WAV del video
}

// La scheda audio chiede il suono: lo fa il motore
void MainComponent::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    // Quello che suoni arriva al motore un blocco dopo, e il suono esce dalla scheda con un suo ritardo
    // L'audio che entra, invece, arriva in ritardo del tempo dell'ingresso più quello dell'uscita
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        engine.setRecordingLatency (samplesPerBlockExpected + device->getOutputLatencyInSamples());
        engine.setInputLatency (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples());
        engine.setActiveInputs (device->getActiveInputChannels());
    }

    engine.prepareToPlay (samplesPerBlockExpected, sampleRate);
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill)
{
    engine.getNextAudioBlock (bufferToFill);

    if (auto* writer = outputWriter.load(); writer != nullptr && bufferToFill.buffer->getNumChannels() >= 2)
    {
        const float* channels[] { bufferToFill.buffer->getReadPointer (0, bufferToFill.startSample),
                                  bufferToFill.buffer->getReadPointer (1, bufferToFill.startSample) };
        writer->write (channels, bufferToFill.numSamples);
    }
}

void MainComponent::releaseResources()
{
    engine.releaseResources();
}

void MainComponent::requestQuit (std::function<void()> quit)
{
    projects.requestQuit (std::move (quit));
}

void MainComponent::paint (juce::Graphics& g)
{
    g.setGradientFill (SolColours::verticalShade (SolColours::window, getLocalBounds().toFloat(), 0.04f));
    g.fillAll();
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    menuBar.setBounds (area.removeFromTop (menuBarHeight));
    logo.setBounds (juce::Rectangle<int> (SolLogo::widthFor (menuBarHeight - 6), menuBarHeight - 6).withCentre (menuBar.getBounds().getCentre()));

    if (intro != nullptr)
        intro->setBounds (getLocalBounds());
    area.reduce (8, 8);

    // Barra in alto, stretta abbastanza per uno schermo largo 1024: la posizione prende il resto
    auto bar = area.removeFromTop (28);
    startButton.setBounds (bar.removeFromLeft (28));
    bar.removeFromLeft (2);
    playButton.setBounds (bar.removeFromLeft (58));
    bar.removeFromLeft (2);
    endButton.setBounds (bar.removeFromLeft (28));
    bar.removeFromLeft (8);
    recordButton.setBounds (bar.removeFromLeft (64));
    bar.removeFromLeft (50); // spazio per la scritta "BPM"
    bpmSlider.setBounds (bar.removeFromLeft (120));
    bar.removeFromLeft (12);
    metronomeToggle.setBounds (bar.removeFromLeft (108));
    countInToggle.setBounds (bar.removeFromLeft (92));
    loopToggle.setBounds (bar.removeFromLeft (60));
    loopBarsSlider.setBounds (bar.removeFromLeft (96));
    loopBarsLabel.setBounds (bar.removeFromLeft (56));
    referenceSwitch.setBounds (bar.removeFromRight (100));
    bar.removeFromRight (8);
    positionLabel.setBounds (bar.withTrimmedLeft (4));

    lastNoteLabel.setBounds (area.removeFromBottom (18));

    area.removeFromTop (8);
    area.removeFromBottom (4);

    if (libraryOpen)
    {
        library.setBounds (area.removeFromLeft (libraryWidthFor (area.getWidth())));
        libraryDivider.setBounds (area.removeFromLeft (dividerHeight));
    }
    else
    {
        showLibraryButton.setBounds (area.removeFromLeft (libraryStripWidth));
        area.removeFromLeft (6);
    }

    if (! detailOpen)
    {
        reopenDetailButton.setBounds (area.removeFromBottom (reopenBarHeight).removeFromLeft (110));
        area.removeFromBottom (4);
        arrangement.setBounds (area);
        return;
    }

    arrangement.setBounds (area.removeFromTop (arrangementHeightFor (area.getHeight())));
    divider.setBounds (area.removeFromTop (dividerHeight));
    detail.setBounds (area);
}

void MainComponent::setDetailOpen (bool shouldBeOpen)
{
    detailOpen = shouldBeOpen;
    detail.setVisible (detailOpen);
    divider.setVisible (detailOpen);
    reopenDetailButton.setVisible (! detailOpen);

    if (! detailOpen && activeView == ActiveView::detail)
        activeView = ActiveView::arrangement; // i tasti vanno alla vista tracce

    settings.getUserSettings()->setValue (detailOpenKey, detailOpen);
    settings.saveIfNeeded();
    resized();
    repaint();
}

void MainComponent::setLibraryOpen (bool shouldBeOpen)
{
    libraryOpen = shouldBeOpen;
    library.setVisible (libraryOpen);
    libraryDivider.setVisible (libraryOpen);
    showLibraryButton.setVisible (! libraryOpen);

    if (! libraryOpen && activeView == ActiveView::library)
        activeView = ActiveView::arrangement;

    settings.getUserSettings()->setValue (libraryOpenKey, libraryOpen);
    settings.saveIfNeeded();
    resized();
    repaint();
}

// Un preset (del Synth o del Sampler), un campione (va nel Sampler) o uno strumento: la traccia prende lo
// strumento giusto e poi il suono. Il pannello dello strumento (finestra o pagina Strumento) si aggiorna da sé.
void MainComponent::putOnTrack (const LibraryPanel::Drag& item, int trackId, bool isNewTrack)
{
    using Kind = LibraryPanel::Drag::Kind;
    using Instrument = AudioEngine::InstrumentKind;

    if (item.kind == Kind::synth || item.kind == Kind::sampler || item.kind == Kind::drum)
    {
        withInstrument (trackId, item.kind == Kind::sampler ? Instrument::sampler : item.kind == Kind::drum ? Instrument::drum : Instrument::synth,
                        isNewTrack, nullptr);
        return;
    }

    if (item.kind == Kind::audio)
    {
        const auto file = item.file;

        withInstrument (trackId, Instrument::sampler, isNewTrack, [this, file, isNewTrack] (AudioEngine::Track& track)
        {
            juce::String error;

            if (! track.sampler.loadSample (file, &error))
            {
                showWarning ("Sample not loaded", "\"" + file.getFileName() + "\": " + error);
                return;
            }

            if (isNewTrack)
            {
                track.midi.name = file.getFileNameWithoutExtension().substring (0, 60);
                arrangement.repaint();
            }
        });
        return;
    }

    // Un suono di fabbrica di Sol Synth, dal cassetto LIBRARY di ENGINE
    if (item.kind == Kind::synthSound)
    {
        if (const auto* preset = SynthLibrary::factoryPreset (item.name))
        {
            const auto values = preset->values;
            const auto name = preset->name, category = preset->category;
            withInstrument (trackId, Instrument::synth, isNewTrack, [values, name, category] (AudioEngine::Track& track)
            {
                SynthDesign::apply (track.synth, values, name, category);
            });
        }

        return;
    }

    if (item.kind != Kind::preset)
        return;

    std::shared_ptr<juce::XmlElement> state (SynthPresets::load (item.file).release());
    const auto forSampler = state != nullptr && state->hasTagName (SolSamplerProcessor::stateType);
    const auto forDrum = state != nullptr && state->hasTagName (SolDrumProcessor::stateType);
    const auto forSynth = state != nullptr && state->hasTagName (engine.findTrack (trackId) != nullptr
                                                                     ? engine.findTrack (trackId)->synth.parameters.state.getType().toString()
                                                                     : juce::String ("SolSynth1"));

    if (! forSampler && ! forSynth && ! forDrum)
    {
        showWarning ("Preset not loaded",
                     "\"" + item.file.getFileNameWithoutExtension() + "\" is not a valid Sol DAW preset.");
        return;
    }

    const auto kitName = item.file.getFileNameWithoutExtension();
    const auto kind = forSampler ? Instrument::sampler : forDrum ? Instrument::drum : Instrument::synth;

    withInstrument (trackId, kind, isNewTrack, [this, state, forSampler, forDrum, kitName] (AudioEngine::Track& track)
    {
        if (forDrum)
        {
            track.drum.setStateXml (*state);
            track.drum.setKitName (kitName);

            if (const auto missing = track.drum.getMissingSamples(); ! missing.isEmpty())
                showWarning ("Samples not found",
                             "The kit uses samples that are no longer there: those pads are silent.\n\n" + missing.joinIntoString ("\n"));
            return;
        }

        if (! forSampler)
        {
            track.synth.setStateXml (*state);
            return;
        }

        track.sampler.setStateXml (*state);

        if (track.sampler.isSampleMissing())
            showWarning ("Sample not found",
                         "The preset uses a sample that is no longer there:\n" + track.sampler.getSampleFile().getFullPathName());
    });
}

void MainComponent::withInstrument (int trackId, AudioEngine::InstrumentKind kind, bool isNewTrack,
                                    std::function<void (AudioEngine::Track&)> then)
{
    auto* track = engine.findTrack (trackId);

    if (track == nullptr)
        return;

    auto finish = [this, trackId, kind, then]
    {
        auto* target = engine.findTrack (trackId);

        if (target == nullptr)
            return;

        setInstrument (trackId, kind);

        if (then != nullptr)
            then (*target);

        // Si vede subito il pannello dello strumento, se il pannello Dettaglio è aperto
        if (detailOpen && synthWindows.count (trackId) == 0)
            detail.showPage (DetailPanel::Page::instrument);
    };

    // Uno strumento già usato non si perde senza chiedere (una traccia nuova o mai toccata: niente domanda)
    if (track->getInstrumentKind() == kind || isNewTrack || track->isInstrumentAtDefaults())
    {
        finish();
        return;
    }

    const auto oldName = track->instrument().getName(), newName = track->instrumentFor (kind).getName();

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Change instrument?")
                                      .withMessage ("The track \"" + track->midi.name + "\" plays with " + oldName
                                                    + ". Do you want to put " + newName + " in its place?")
                                      .withButton ("Replace", 1)
                                      .withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [safeThis = juce::Component::SafePointer<MainComponent> (this), finish] (int result)
    {
        if (safeThis != nullptr && result == 1)
            finish();
    });
}

// Il pannello dello strumento di prima si chiude (finestra o pagina Strumento), poi si apre quello nuovo
void MainComponent::setInstrument (int trackId, AudioEngine::InstrumentKind kind)
{
    auto* track = engine.findTrack (trackId);

    // Lo stesso strumento già scelto: niente da fare. Una traccia senza strumento è segnata come Sol Synth, ma sceglierlo
    // lo deve accendere lo stesso (prima il primo clic su Sol Synth non faceva niente)
    if (track == nullptr || track->plays (kind))
        return;

    const auto hadWindow = synthWindows.count (trackId) > 0;
    closeSynthWindow (trackId);
    detail.releaseSynth (trackId);
    engine.setInstrument (trackId, kind);

    if (hadWindow)
        openSynthWindow (trackId);

    detail.refreshInstrument();
    arrangement.repaint();
}

void MainComponent::showInstrumentMenu (int trackId)
{
    auto* track = engine.findTrack (trackId);

    if (track == nullptr || track->isAudio)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader (track->hasInstrument() ? "Track instrument" : "Choose the track's instrument");

    for (auto kind : { AudioEngine::InstrumentKind::synth, AudioEngine::InstrumentKind::sampler, AudioEngine::InstrumentKind::drum,
                       AudioEngine::InstrumentKind::pad })
    {
        menu.addItem (track->instrumentFor (kind).getName(), true, track->plays (kind),
                      [safeThis = juce::Component::SafePointer<MainComponent> (this), trackId, kind]
        {
            if (safeThis != nullptr)
                safeThis->withInstrument (trackId, kind, false, nullptr);
        });
    }

    // I synth degli altri (Surge XT, OB-Xd...)
    const auto playsPlugin = track->plays (AudioEngine::InstrumentKind::plugin);
    menu.addSeparator();
    menu.addSubMenu ("Plugin", plugins->instrumentMenu (playsPlugin ? &track->pluginInstrument.getDescription() : nullptr,
                                                        [safeThis = juce::Component::SafePointer<MainComponent> (this), trackId] (const juce::PluginDescription& chosen)
    {
        if (safeThis != nullptr)
            safeThis->choosePluginInstrument (trackId, chosen);
    }, [this] { openSettings (SettingsWindow::Page::plugins); }), true, nullptr, playsPlugin);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void MainComponent::choosePluginInstrument (int trackId, const juce::PluginDescription& description)
{
    withInstrument (trackId, AudioEngine::InstrumentKind::plugin, false, [this, trackId, description] (AudioEngine::Track& track)
    {
        // Un altro plugin al posto di quello di prima: la sua finestra si chiude prima
        PluginWindow::closeFor (track.pluginInstrument);
        juce::String error;

        if (track.pluginInstrument.getPlugin() == nullptr || ! track.pluginInstrument.getDescription().isDuplicateOf (description))
        {
            if (! track.pluginInstrument.load (description, error))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Plugins",
                                                        description.name + " could not be loaded: " + error);
                detail.refreshInstrument();
                return;
            }
        }

        // Si vede subito, nella sua finestra
        PluginWindow::show (track.pluginInstrument, engine.shareTrack (trackId), "Track \"" + track.midi.name + "\"");
        detail.refreshInstrument();
        arrangement.repaint();
    });
}

// "Crea clip dalle fette": dopo l'ultimo clip della traccia (a battuta intera), aperto nel Tracker
void MainComponent::createSliceClip (SolSamplerProcessor& sampler)
{
    const auto sample = sampler.getSample();

    for (int i = 0; i < engine.getNumTracks() && sample != nullptr; ++i)
    {
        auto& track = engine.getTrack (i);

        if (&track.sampler != &sampler)
            continue;

        auto clip = Slices::makeClip (sampler.getSlices(), sample->lengthInSeconds(), engine.transport.getBpm(),
                                      sampler.getSampleFile().getFileNameWithoutExtension());
        auto lastEnd = 0.0;

        for (const auto& existing : track.midi.getClips())
            lastEnd = std::max (lastEnd, existing.end());

        clip.start = std::ceil (lastEnd / Transport::beatsPerBar - 1.0e-9) * Transport::beatsPerBar;
        arrangement.addClip (track.midi.getId(), std::move (clip));

        if (detailOpen)
            detail.showPage (DetailPanel::Page::tracker);

        return;
    }
}

// Dopo aver aperto un brano: i campioni che non ci sono più (spostati o cancellati)
void MainComponent::warnAboutMissingSamples()
{
    juce::StringArray missing;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        auto& track = engine.getTrack (i);

        if (track.getInstrumentKind() == AudioEngine::InstrumentKind::sampler && track.sampler.isSampleMissing())
            missing.add (track.midi.name + ": " + track.sampler.getSampleFile().getFullPathName());

        if (track.getInstrumentKind() == AudioEngine::InstrumentKind::drum)
            for (const auto& sample : track.drum.getMissingSamples())
                missing.add (track.midi.name + ", " + sample);
    }

    if (referenceView.isFileMissing())
        missing.add ("Reference track: " + engine.reference.getFile().getFullPathName());

    if (! missing.isEmpty())
        showWarning ("Samples not found",
                     juce::String ("These samples are no longer where they were (moved or deleted?). ")
                     + "The tracks stay silent until you choose the sample again:\n\n"
                     + missing.joinIntoString ("\n"));
}

void MainComponent::showWarning (const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle (title)
                                      .withMessage (message)
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

int MainComponent::libraryWidthFor (int availableWidth) const
{
    const auto wanted = libraryWidth >= 0 ? libraryWidth : defaultLibraryWidth;
    const auto maximum = std::max (minimumLibraryWidth, std::min (maximumLibraryWidth, availableWidth - dividerHeight - minimumTracksWidth));
    return juce::jlimit (minimumLibraryWidth, maximum, wanted);
}

int MainComponent::arrangementHeightFor (int availableHeight) const
{
    const auto wanted = arrangementHeight >= 0 ? arrangementHeight : availableHeight * 35 / 100;
    const auto maximum = std::max (minimumArrangementHeight, availableHeight - dividerHeight - minimumPianoRollHeight);
    return juce::jlimit (minimumArrangementHeight, maximum, wanted);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto ctrl = juce::ModifierKeys::commandModifier;
    const auto ctrlShift = juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier;

    if (intro != nullptr) { intro->finish(); return true; } // un tasto salta l'introduzione

    if (key == juce::KeyPress::spaceKey)               { togglePlayStop();          return true; }
    if (key == juce::KeyPress (juce::KeyPress::F1Key)) { ManualWindow::show (*this, Manual::chapterFor (manualPlace())); return true; }
    if (key == juce::KeyPress (juce::KeyPress::F2Key)) { toggleSol(); return true; }

    // Alt + la lettera apre il menu (prima del tracker, che altrimenti scriverebbe una nota)
    if (key.getModifiers() == juce::ModifierKeys::altModifier)
    {
        const std::array<juce::juce_wchar, 5> letters { 'f', 'e', 'v', 's', 'h' };

        for (size_t i = 0; i < letters.size(); ++i)
        {
            if (key == juce::KeyPress ((int) letters[i], juce::ModifierKeys::altModifier, 0))
            {
                menuBar.showMenu ((int) i);
                return true;
            }
        }
    }

    // Il tracker per primo: scrivendo, anche R e gli altri tasti diventano note
    if (trackerHasKeys() && tracker.keyPressed (key))
        return true;

    if (key == juce::KeyPress ('r', {}, 0))            { toggleRecording();         return true; }
    if (key == juce::KeyPress (juce::KeyPress::homeKey)) { arrangement.goToStart();  return true; }
    if (key == juce::KeyPress (juce::KeyPress::endKey))  { arrangement.goToEnd();    return true; }
    if (key == juce::KeyPress ('t', ctrl, 0))          { arrangement.addTrack();    return true; }
    if (key == juce::KeyPress ('t', ctrlShift, 0))     { arrangement.addTrack (true); return true; }
    if (key == juce::KeyPress ('n', ctrl, 0))          { projects.newProject();     return true; }
    if (key == juce::KeyPress ('o', ctrl, 0))          { projects.openProject();    return true; }
    if (key == juce::KeyPress ('s', ctrlShift, 0))     { projects.saveProjectAs();  return true; }
    if (key == juce::KeyPress ('s', ctrl, 0))          { projects.saveProject();    return true; }
    if (key == juce::KeyPress (',', ctrl, 0))          { openSettings();            return true; }
    if (key == juce::KeyPress ('r', ctrl, 0))          { referenceSwitch.toggle();  return true; }
    if (key == juce::KeyPress ('i', ctrl, 0))          { importMidi();              return true; }
    if (key == juce::KeyPress ('e', ctrlShift, 0))     { exportAudio();             return true; }
    if (key == juce::KeyPress ('q', ctrl, 0))          { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); return true; }

    // Libreria: Ctrl+Alt+B apre e chiude, Ctrl+F va alla ricerca
    if (key == juce::KeyPress ('b', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0))
    {
        setLibraryOpen (! libraryOpen);
        return true;
    }

    if (key == juce::KeyPress ('f', ctrl, 0))
    {
        setLibraryOpen (true);
        activeView = ActiveView::library;
        library.focusSearch();
        repaint();
        return true;
    }

    // Pannello Dettaglio: Ctrl+Alt+L apre e chiude, Ctrl+Alt+M va al Mixer, Shift+Tab cambia pagina
    if (key == juce::KeyPress ('l', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0))
    {
        setDetailOpen (! detailOpen);
        return true;
    }

    if (key == juce::KeyPress ('m', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0))
    {
        detail.showPage (DetailPanel::Page::mixer);
        setDetailOpen (true);
        return true;
    }

    if (key == juce::KeyPress (juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0) && detailOpen)
    {
        detail.showNextPage();
        return true;
    }

    if (activeView == ActiveView::library && library.keyPressed (key))
        return true;

    // La pagina Audio: i tasti dei comandi sul tratto; Annulla e Ripeti più sotto
    if (activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::notes && audioPageShown())
    {
        const std::array<std::pair<juce::KeyPress, EditCommand>, 8> keys {{
            { juce::KeyPress ('x', ctrl, 0), EditCommand::cut }, { juce::KeyPress ('c', ctrl, 0), EditCommand::copy },
            { juce::KeyPress ('v', ctrl, 0), EditCommand::paste }, { juce::KeyPress ('d', ctrl, 0), EditCommand::duplicate },
            { juce::KeyPress ('e', ctrl, 0), EditCommand::split }, { juce::KeyPress ('a', ctrl, 0), EditCommand::selectAll },
            { juce::KeyPress (juce::KeyPress::deleteKey), EditCommand::remove }, { juce::KeyPress (juce::KeyPress::backspaceKey), EditCommand::remove }
        }};

        for (const auto& [press, command] : keys)
        {
            if (key == press)
            {
                edit (command);
                return true;
            }
        }
    }
    else if (activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::notes)
    {
        return pianoRoll.keyPressed (key); // modifica delle note
    }

    // Canc, Ctrl+D... sui clip solo se la vista attiva è quella delle tracce (non la pagina Strumento)
    if (activeView == ActiveView::arrangement && arrangement.keyPressed (key))
        return true;

    // Annulla e Ripeti valgono per tutto il brano, anche dalla vista tracce
    const auto undo = key == juce::KeyPress ('z', ctrl, 0);
    const auto redo = key == juce::KeyPress ('y', ctrl, 0) || key == juce::KeyPress ('z', ctrlShift, 0);

    if ((undo || redo) && ! engine.isRecording())
    {
        undoOrRedo (redo);
        return true;
    }

    return false;
}

void MainComponent::undoOrRedo (bool redo)
{
    if (redo)
        openClip.redo();
    else
        openClip.undo();

    arrangement.refresh();
    pianoRoll.refresh();
    tracker.refresh();
}

void MainComponent::toggleSol()
{
    if (solWindow == nullptr)
    {
        solWindow = std::make_unique<SolWindow> (engine, settings, [this]
        {
            SolBridge::Context context;
            context.artist = engine.solArtist;
            context.listening = referenceView.listening();

            if (const auto* clip = openClip.getClip())
                context.openClipId = clip->id;

            return context;
        },
        [this] (const SolBridge::Proposal& proposal) { return acceptSolProposal (proposal); });
        return;
    }

    if (solWindow->isVisible())
    {
        solWindow->closeButtonPressed();
    }
    else
    {
        solWindow->setVisible (true);
        solWindow->toFront (true);
    }
}

// La proposta accettata va su una traccia nuova "AI – titolo", con lo stesso suono che si è sentito in Ascolta.
// Le note sono un clip normale: Ctrl+Z le toglie.
juce::String MainComponent::acceptSolProposal (const SolBridge::Proposal& proposal)
{
    const auto sound = SolBridge::soundFor (engine, proposal.instrument); // prima di aggiungere la traccia nuova
    auto& track = engine.addTrack();
    const auto trackId = track.midi.getId();
    track.midi.name = juce::String::fromUTF8 ("AI \xe2\x80\x93 ") + proposal.title;
    setInstrument (trackId, proposal.instrument);

    if (sound != nullptr)
    {
        if (proposal.instrument == AudioEngine::InstrumentKind::sampler)
            track.sampler.setStateXml (*sound);
        else if (proposal.instrument == AudioEngine::InstrumentKind::drum)
            track.drum.setStateXml (*sound);
        else
            track.synth.setStateXml (*sound);
    }

    arrangement.addClip (trackId, SolBridge::clipOf (proposal));
    arrangement.selectTrack (trackId);
    arrangement.refresh();
    detail.refreshInstrument();
    return track.midi.name;
}

void MainComponent::askWhatToDoWithAudio (const juce::File& file, int trackIndex, double beat)
{
    // Su una traccia audio non c'è niente da chiedere: diventa un clip
    if (juce::isPositiveAndBelow (trackIndex, engine.getNumTracks()) && engine.getTrack (trackIndex).isAudio)
    {
        putAudioClip (file, trackIndex, beat);
        return;
    }

    const auto where = juce::Desktop::getMousePosition(); // il menu compare dove hai lasciato il file
    juce::MouseCursor::showWaitCursor();

    juce::Thread::launch ([safeThis = juce::Component::SafePointer<MainComponent> (this), file, trackIndex, beat, where]
    {
        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        juce::String error;
        std::shared_ptr<const AudioSample> sample = AudioSample::load (file, formats, &error);
        const auto guess = sample != nullptr ? AudioToMidi::guess (*sample) : AudioToMidi::Guess {};

        juce::MessageManager::callAsync ([safeThis, file, trackIndex, beat, where, sample, guess, error]
        {
            juce::MouseCursor::hideWaitCursor();

            if (safeThis == nullptr)
                return;

            if (sample == nullptr)
            {
                safeThis->showWarning ("Audio file not read", "\"" + file.getFileName() + "\": " + error);
                return;
            }

            using Kind = AudioToMidi::Kind;
            const auto suggested = guess.suggested;
            juce::String heard = suggested == Kind::drums ? juce::String ("Sounds like drums")
                               : suggested == Kind::melody ? juce::String ("Sounds like a single line (bass, synth, voice)")
                                                           : juce::String ("Sounds like several notes together (chords, pads)");
            const auto label = [suggested] (const juce::String& name, Kind kind) { return name + (kind == suggested ? "   (recommended)" : ""); };

            if (guess.bpm.has_value())
                heard << juce::String::fromUTF8 ("  \xc2\xb7  about ") << juce::roundToInt (*guess.bpm) << " BPM";

            const auto songBpm = safeThis->engine.transport.getBpm();
            const auto bpm = guess.bpm.has_value() ? *guess.bpm : songBpm;
            const auto self = safeThis;

            juce::PopupMenu menu;
            menu.addSectionHeader ("What do I do with \"" + file.getFileName() + "\"?");
            menu.addItem (heard, false, false, nullptr);
            menu.addSeparator();
            menu.addItem ("Play it in Sol Sampler", [self, file, trackIndex]
            {
                if (self == nullptr)
                    return;

                const auto isNewTrack = trackIndex < 0;

                if (isNewTrack)
                    self->arrangement.addTrack();
                else
                    self->arrangement.selectTrack (self->engine.getTrack (trackIndex).midi.getId());

                self->putOnTrack ({ LibraryPanel::Drag::Kind::audio, file }, self->engine.getSelectedTrackId(), isNewTrack);
            });
            menu.addItem ("Put it on a new audio track", [self, file, beat]
            {
                if (self != nullptr)
                    self->putAudioClip (file, -1, beat);
            });
            menu.addSeparator();
            menu.addSectionHeader ("Convert to MIDI");
            for (auto [name, kind] : { std::pair { "Drums", Kind::drums }, std::pair { "Melody", Kind::melody }, std::pair { "Harmony", Kind::harmony } })
            {
                menu.addItem (label (name, kind), [self, kind = kind, sample, bpm, trackIndex, beat]
                {
                    if (self != nullptr)
                        self->convertToMidi (kind, sample, bpm, trackIndex, beat);
                });
            }
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ where.x, where.y, 1, 1 }));
        });
    });
}

void MainComponent::exportAudio()
{
    if (engine.isRecording())
        return;

    // I clip che seguono il tempo devono essere già stirati: l'esportazione suona più veloce del tempo reale
    juce::MouseCursor::showWaitCursor();
    stretchWorker.finishNow (engine);
    juce::MouseCursor::hideWaitCursor();

    const auto song = projects.getProjectFile();
    const auto folder = (song != juce::File() ? song.getParentDirectory() : ProjectFile::songsFolder()).getChildFile ("Exports");
    RenderPanel::showExport (*this, engine, settings, song != juce::File() ? song.getFileNameWithoutExtension() : juce::String ("Untitled"), folder);
}

void MainComponent::putAetherOnMaster (int program)
{
    juce::String why;

    if (AetherLink::addToMaster (engine, why) && program > 0)
        if (auto* host = AetherLink::hostOf (engine); host != nullptr && host->getPlugin() != nullptr)
            host->getPlugin()->setCurrentProgram (program);
}

// Master in the Aether app: il mix intero (con la coda) in un WAV a 32 bit nella cartella Exports del brano, senza
// Aether sul Master (lo fa l'app), poi l'app Aether si apre con quel file. Se Aether non c'è: il riquadro del sito
void MainComponent::masterInAetherApp()
{
    if (engine.isRecording())
        return;

    const auto app = AetherLink::findApp();

    if (app == juce::File())
    {
        AetherLink::showNotInstalled (this);
        return;
    }

    juce::MouseCursor::showWaitCursor();
    stretchWorker.finishNow (engine);
    juce::MouseCursor::hideWaitCursor();

    OfflineRender::Job job;
    job.startBeat = 0.0;
    job.endBeat = OfflineRender::songEnd (engine);
    job.sampleRate = engine.getSampleRate();
    job.format = OfflineRender::Format::wav32;

    if (job.endBeat <= job.startBeat)
    {
        showWarning ("Nothing to master", "The song has no clips yet.");
        return;
    }

    const auto song = projects.getProjectFile();
    const auto folder = (song != juce::File() ? song.getParentDirectory() : ProjectFile::songsFolder()).getChildFile ("Exports");
    const auto name = song != juce::File() ? song.getFileNameWithoutExtension() : juce::String ("Untitled");
    const auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (name + " (mix for Aether)"), ".wav", true);
    folder.createDirectory();
    job.outputs.push_back ({ file, -1 });

    // Aether sul Master si spegne per il tempo dell'esportazione: il master lo fa l'app
    const auto aether = AetherLink::slotOf (engine);
    const auto wasOn = aether != nullptr && aether->on.load();

    if (wasOn)
        aether->on.store (false);

    RenderPanel::showBounce (*this, engine, "Exporting the mix for Aether", job, [this, app, file, aether, wasOn] (juce::Result result)
    {
        if (wasOn)
            aether->on.store (true);

        if (result.failed())
        {
            if (result.getErrorMessage() != "Cancelled.")
                showWarning ("Export failed", result.getErrorMessage());

            return;
        }

        if (! app.startAsProcess ("\"" + file.getFullPathName() + "\""))
            showWarning ("Aether", "Aether could not be started. The mix is here: " + file.getFullPathName());
    });
}

// Export MIDI: ogni traccia MIDI con delle note diventa una traccia del file (Sol Drum sul canale 10), dall'inizio del
// brano alla fine dell'ultimo clip, con i cambi di tempo
void MainComponent::exportMidi()
{
    std::vector<MidiExport::Part> parts;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        auto& track = engine.getTrack (i);

        if (track.isAudio)
            continue;

        auto notes = MidiTrack::notesOnTimeline (track.midi.getClips(), true); // con i comandi FX del Tracker, come si sente

        if (! notes.empty())
            parts.push_back ({ track.midi.name, std::move (notes),
                               track.getInstrumentKind() == AudioEngine::InstrumentKind::drum ? 10 : 1 });
    }

    const auto song = projects.getProjectFile();
    saveMidi ("Export MIDI", song != juce::File() ? song.getFileNameWithoutExtension() : juce::String ("Untitled"),
              std::move (parts), 0.0, OfflineRender::songEnd (engine));
}

// Un clip solo: le sue note come suonano (i giri ripetuti diventano note), dal suo inizio, con il tempo che c'è lì
void MainComponent::exportClipMidi (int trackId, int clipId)
{
    auto* track = engine.findTrack (trackId);
    const auto* clip = track != nullptr ? ClipEditing::find (track->midi.getClips(), clipId) : nullptr;

    if (clip == nullptr)
        return;

    const auto name = clip->name.isNotEmpty() ? clip->name : track->midi.name;
    saveMidi ("Export clip as MIDI", name,
              { { name, MidiTrack::notesOnTimeline ({ *clip }, true), track->getInstrumentKind() == AudioEngine::InstrumentKind::drum ? 10 : 1 } },
              clip->start, clip->end());
}

void MainComponent::saveMidi (const juce::String& title, const juce::String& name, std::vector<MidiExport::Part> parts,
                              double fromBeat, double toBeat)
{
    if (parts.empty() || toBeat <= fromBeat)
    {
        showWarning (title, "There are no MIDI notes to export.");
        return;
    }

    const auto song = projects.getProjectFile();
    const auto folder = (song != juce::File() ? song.getParentDirectory() : ProjectFile::songsFolder()).getChildFile ("Exports");
    folder.createDirectory();

    midiExportChooser = FileDialogs::make (title, folder.getChildFile (juce::File::createLegalFileName (name) + ".mid"), "*.mid;*.midi", this);
    midiExportChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                        | juce::FileBrowserComponent::warnAboutOverwriting,
                                    [safeThis = juce::Component::SafePointer<MainComponent> (this), title, parts = std::move (parts),
                                     fromBeat, toBeat] (const juce::FileChooser& chooser)
    {
        auto file = chooser.getResult();

        if (safeThis == nullptr || file == juce::File())
            return;

        if (! file.hasFileExtension ("mid;midi"))
            file = file.getSiblingFile (file.getFileName() + ".mid");

        const auto midiFile = MidiExport::make (parts, *safeThis->engine.transport.getTempoMap(), fromBeat, toBeat);

        if (! MidiExport::write (midiFile, file))
            safeThis->showWarning (title, "I can't write \"" + file.getFullPathName() + "\".");
    });
}

void MainComponent::bounceTrack (int trackId)
{
    if (const auto* track = engine.findTrack (trackId); track != nullptr && ! track->isAudio)
        printTrack (trackId, false, " (audio)", "Converting \"" + track->midi.name + "\" to audio");
}

// La traccia suona da sola, di nascosto, prima del volume (con tutti i suoi effetti), in un WAV nella cartella Audio
// del brano; sotto nasce una traccia audio con quel suono e lo stesso volume, pan e mandate (senza effetti). Converti
// in audio: quella di partenza resta, muta ("Back to MIDI"). Il Print del Drill (keepOriginal): la stampa è una
// traccia a sé (print, print 2...) e quella di partenza continua a suonare e a trapanare, per stampare altre
// variazioni (Franco: "l'audio rimanga e l'origine continui a funzionare"). Il RENDER di Sol Morph (muteOriginal): la
// stampa è una traccia a sé, quella di partenza si zittisce e tiene Morph, per rifarla. Tutta la traccia con la coda,
// oppure solo le battute del loop, lunghe esatte
void MainComponent::printTrack (int trackId, bool loopOnly, const juce::String& suffix, const juce::String& title, bool keepOriginal,
                                bool muteOriginal)
{
    const auto* track = engine.findTrack (trackId);

    if (track == nullptr || engine.isRecording())
        return;

    juce::MouseCursor::showWaitCursor();
    stretchWorker.finishNow (engine);
    juce::MouseCursor::hideWaitCursor();

    OfflineRender::Job job;
    job.startBeat = loopOnly ? engine.transport.getLoopStart() : OfflineRender::songStart (engine, trackId);
    job.endBeat = loopOnly ? engine.transport.getLoopEnd() : OfflineRender::songEnd (engine, trackId);
    job.withTail = ! loopOnly;
    job.sampleRate = engine.getSampleRate();
    job.format = OfflineRender::Format::wav32;
    job.preFader = true;

    if (job.endBeat <= job.startBeat)
    {
        showWarning ("Nothing to print", "The track \"" + track->midi.name + "\" has no clips.");
        return;
    }

    const auto song = projects.getProjectFile();
    const auto folder = song != juce::File() ? AudioClips::folderFor (song) : ProjectFile::songsFolder().getChildFile ("Audio");
    const auto name = track->midi.name;
    auto label = name + suffix;

    // Le stampe che si accumulano: "(drill print)", "(drill print 2)"...
    if (keepOriginal)
    {
        auto taken = [this] (const juce::String& candidate)
        {
            for (int i = 0; i < engine.getNumTracks(); ++i)
                if (engine.getTrack (i).midi.name == candidate.substring (0, 100))
                    return true;

            return false;
        };

        const auto base = suffix.trimEnd().trimCharactersAtEnd (")");

        for (int n = 2; taken (label); ++n)
            label = name + base + " " + juce::String (n) + ")";
    }

    const auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (label), ".wav", true);
    job.outputs.push_back ({ file, trackId });

    RenderPanel::showBounce (*this, engine, title, job,
                             [this, trackId, file, label, keepOriginal, muteOriginal, start = job.startBeat, end = job.endBeat] (juce::Result result)
    {
        if (result.failed())
        {
            if (result.getErrorMessage() != "Cancelled.")
                showWarning ("Print failed", result.getErrorMessage());

            return;
        }

        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        juce::String error;
        auto sample = AudioSample::load (file, formats, &error);
        auto* source = engine.findTrack (trackId);

        if (sample == nullptr || source == nullptr)
        {
            showWarning ("Print failed", "\"" + file.getFileName() + "\": " + error);
            return;
        }

        auto& audio = engine.addTrack (true, engine.indexOfTrack (trackId) + 1);
        audio.midi.name = label.substring (0, 100);
        audio.midi.colour = source->midi.colour;
        audio.group.store (source->group.load()); // accanto a quella di partenza, nello stesso gruppo
        engine.copyMixerSettings (trackId, audio.midi.getId());

        if (! keepOriginal)
            audio.bouncedFromId = trackId;

        if (! keepOriginal || muteOriginal)
            source->channel.setMuted (true);

        // Il clip finisce dove finiva la parte suonata; la coda resta nel file e si scopre allungando il bordo destro
        auto clip = AudioClips::makeClip (sample, start, *engine.transport.getTempoMap());
        clip.length = std::min (clip.length, end - start);
        arrangement.addClip (audio.midi.getId(), clip);
        arrangement.refresh();
    });
}

// Il Print del Drill e il RENDER di Sol Morph: la traccia che ha quell'effetto (sulle tracce, non su gruppi e ritorni)
void MainComponent::setUpDrillPrint()
{
    const auto trackOf = [this] (const juce::AudioProcessor& effect) -> const AudioEngine::Track*
    {
        for (int i = 0; i < engine.getNumTracks(); ++i)
            for (const auto& slot : engine.getTrack (i).effects.getSlots())
                if (slot->processor.get() == &effect)
                    return &engine.getTrack (i);

        return nullptr;
    };

    // Il nome della traccia, le battute di tutta la traccia (vuote se non ha clip) e quelle del loop
    const auto describe = [this, trackOf] (const juce::AudioProcessor& effect, auto choice)
    {
        const auto bars = [] (double from, double to)
        {
            const auto first = (int) std::floor (from / Transport::beatsPerBar + 1.0e-9) + 1;
            const auto last = std::max (first, (int) std::ceil (to / Transport::beatsPerBar - 1.0e-9));
            return first == last ? "bar " + juce::String (first) : "bars " + juce::String (first) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (last);
        };

        if (const auto* track = trackOf (effect))
        {
            choice.onTrack = true;
            choice.trackName = track->midi.name;
            const auto id = track->midi.getId();
            const auto start = OfflineRender::songStart (engine, id), end = OfflineRender::songEnd (engine, id);
            choice.wholeBars = end > start ? bars (start, end) : juce::String();
            choice.loopBars = bars (engine.transport.getLoopStart(), engine.transport.getLoopEnd());
        }

        return choice;
    };

    DrillProcessor::describePrint = [describe] (DrillProcessor& drill) { return describe (drill, DrillProcessor::PrintChoice()); };
    MorphProcessor::describeRender = [describe] (MorphProcessor& morph) { return describe (morph, MorphProcessor::RenderChoice()); };

    DrillProcessor::onPrint = [this, trackOf] (DrillProcessor& drill, bool loopOnly)
    {
        if (const auto* track = trackOf (drill))
            printTrack (track->midi.getId(), loopOnly, " (drill print)", "Printing \"" + track->midi.name + "\" with the Drill", true);
    };

    MorphProcessor::onRender = [this, trackOf] (MorphProcessor& morph, bool loopOnly)
    {
        if (const auto* track = trackOf (morph))
            printTrack (track->midi.getId(), loopOnly, " (morph)", "Rendering \"" + track->midi.name + "\" with Sol Morph", true, true);
    };
}

// Trasforma in MIDI: ascolta i clip della traccia audio (in sottofondo: una registrazione lunga ci mette un po')
// e mette le note su una traccia MIDI nuova sotto, un clip sopra ogni clip audio, con Sol Drum o Sol Synth.
// I clip sono già a tempo con il brano: i colpi non si spostano
void MainComponent::trackToMidi (int trackId, AudioToMidi::Kind kind)
{
    const auto* track = engine.findTrack (trackId);

    if (track == nullptr || ! track->isAudio || engine.isRecording())
        return;

    std::vector<Clip> audioClips;

    for (const auto& clip : track->midi.getClips())
        if (clip.audio != nullptr)
            audioClips.push_back (clip);

    if (audioClips.empty())
        return;

    juce::MouseCursor::showWaitCursor();
    const auto drums = kind == AudioToMidi::Kind::drums;

    juce::Thread::launch ([safeThis = juce::Component::SafePointer<MainComponent> (this), trackId, kind, drums, audioClips,
                           name = track->midi.name, colour = track->midi.colour]
    {
        // Lo stesso file (un giro registrato più volte) si ascolta una volta sola
        std::map<std::pair<const AudioSample*, double>, AudioToMidi::Result> heard;
        std::vector<Clip> midiClips;

        for (const auto& audioClip : audioClips)
        {
            const auto bpm = AudioToMidi::bpmOf (audioClip);
            const auto key = std::pair { audioClip.audio.get(), bpm };

            if (heard.find (key) == heard.end())
                heard[key] = drums ? AudioToMidi::drums (*audioClip.audio, bpm, false)
                           : kind == AudioToMidi::Kind::melody ? AudioToMidi::melody (*audioClip.audio, bpm)
                                                               : AudioToMidi::harmony (*audioClip.audio, bpm);

            auto clip = AudioToMidi::clipOver (heard[key], audioClip, drums);

            if (! clip.notes.empty())
                midiClips.push_back (std::move (clip));
        }

        juce::MessageManager::callAsync ([safeThis, trackId, kind, drums, midiClips, name, colour]
        {
            juce::MouseCursor::hideWaitCursor();

            if (safeThis == nullptr)
                return;

            if (midiClips.empty())
            {
                safeThis->showWarning (drums ? "No hits found" : kind == AudioToMidi::Kind::melody ? "No notes found" : "No chords found",
                                       "In \"" + name
                                           + (drums ? "\" I found no drum hits to convert."
                                                    : kind == AudioToMidi::Kind::melody ? "\" I found no notes to convert: it needs a pitched sound (bass, synth, voice)."
                                                                                        : "\" I found no chords to convert: it needs several notes together (a pad, a chord progression)."));
                return;
            }

            auto& audioEngine = safeThis->engine;
            const auto* source = audioEngine.findTrack (trackId);
            auto& midi = audioEngine.addTrack (false, source != nullptr ? audioEngine.indexOfTrack (trackId) + 1 : -1);
            midi.midi.name = (name + " MIDI").substring (0, 100);
            midi.midi.colour = colour;

            if (source != nullptr)
                midi.group.store (source->group.load()); // sotto quella audio, nello stesso gruppo

            const auto midiId = midi.midi.getId();
            safeThis->arrangement.selectTrack (midiId);

            safeThis->withInstrument (midiId, drums ? AudioEngine::InstrumentKind::drum : AudioEngine::InstrumentKind::synth, true,
                                      [self = safeThis, midiId, midiClips] (AudioEngine::Track&)
            {
                if (self == nullptr)
                    return;

                for (const auto& clip : midiClips)
                    self->arrangement.addClip (midiId, clip);

                self->arrangement.refresh();
                self->showClipPage();
            });
        });
    });
}

// Un file audio come clip su una traccia audio (trackIndex -1: una traccia audio nuova, con il nome del file),
// dal battito beat. Il file si legge in sottofondo
void MainComponent::putAudioClip (const juce::File& file, int trackIndex, double beat)
{
    juce::MouseCursor::showWaitCursor();
    const auto trackId = trackIndex >= 0 ? engine.getTrack (trackIndex).midi.getId() : -1;

    juce::Thread::launch ([safeThis = juce::Component::SafePointer<MainComponent> (this), file, trackId, beat]
    {
        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        juce::String error;
        std::shared_ptr<const AudioSample> sample = AudioSample::load (file, formats, &error);

        // Il tempo del file: quello scritto nel nome ("... (90 bpm)"), se no Sol DAW lo ascolta (il primo minuto
        // basta); e se sembra una batteria (allora conviene che segua il brano)
        auto guessed = AudioClips::tempoFromName (file.getFileNameWithoutExtension());
        const auto fromName = guessed.has_value();
        auto drums = false;

        if (sample != nullptr)
        {
            auto start = sample;

            if (sample->lengthInSeconds() > 60.0)
            {
                juce::AudioBuffer<float> firstMinute (sample->audio.getNumChannels(), (int) (60.0 * sample->sampleRate));

                for (int c = 0; c < firstMinute.getNumChannels(); ++c)
                    firstMinute.copyFrom (c, 0, sample->audio, c, 0, firstMinute.getNumSamples());

                start = AudioSample::fromBuffer (sample->file, std::move (firstMinute), sample->sampleRate);
            }

            const auto guess = AudioToMidi::guess (*start);
            drums = guess.suggested == AudioToMidi::Kind::drums;

            if (! guessed.has_value())
                guessed = guess.bpm;
        }

        juce::MessageManager::callAsync ([safeThis, file, trackId, beat, sample, error, guessed, fromName, drums]
        {
            juce::MouseCursor::hideWaitCursor();

            if (safeThis == nullptr)
                return;

            if (sample == nullptr)
            {
                safeThis->showWarning ("Audio file not read", "\"" + file.getFileName() + "\": " + error);
                return;
            }

            // Si chiede se il file segue il tempo del brano (un loop, una batteria), resta com'è (una voce, un effetto)
            // o se è il brano a prendere il tempo del file
            const auto songBpm = safeThis->engine.transport.tempoAt (std::max (0.0, beat));
            const auto fileBpm = ! guessed.has_value() ? songBpm
                               : fromName ? *guessed
                                          : AudioClips::fileTempo (sample->lengthInSeconds(), *guessed, songBpm);
            const auto adapted = std::abs (fileBpm - songBpm) > 0.05;
            const auto recommended = juce::String ("   (recommended)");
            const auto tempoText = juce::String (fileBpm, std::abs (fileBpm - std::round (fileBpm)) < 0.05 ? 0 : 1);

            juce::PopupMenu menu;
            menu.addSectionHeader ("How do I place \"" + file.getFileName() + "\"?");
            menu.addItem (1, "Follow the song tempo"
                                 + (adapted ? " (it is at " + juce::String (fileBpm, 1) + " BPM, goes to " + juce::String (songBpm, 1) + ")"
                                            : juce::String())
                                 + (drums ? recommended : juce::String()));
            menu.addItem (2, juce::String ("As it is, at its own speed (vocals, effects)") + (drums ? juce::String() : recommended));

            if (adapted)
                menu.addItem (3, "Set the song to " + tempoText + " BPM (the file tempo)");

            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                [safeThis, file, trackId, beat, sample, fileBpm, songBpm] (int result)
            {
                if (safeThis == nullptr || result <= 0)
                    return;

                auto id = trackId;

                if (safeThis->engine.findTrack (id) == nullptr)
                {
                    safeThis->arrangement.addTrack (true);

                    if (! safeThis->engine.getSelectedTrack().isAudio)
                        return; // non si poteva aggiungere (stai registrando)

                    id = safeThis->engine.getSelectedTrackId();
                    safeThis->engine.getSelectedTrack().midi.name = file.getFileNameWithoutExtension().substring (0, 60);
                }

                // Il brano prende il tempo del file: il file suona com'è e da lì segue il brano
                if (result == 3)
                {
                    safeThis->engine.transport.setBpm (fileBpm);
                    safeThis->bpmSlider.setValue (fileBpm, juce::dontSendNotification);
                }

                const auto follow = result != 2;
                const auto start = std::round (std::max (0.0, beat));
                auto clip = follow ? AudioClips::makeClip (sample, start, fileBpm)
                                   : AudioClips::makeClip (sample, start, *safeThis->engine.transport.getTempoMap());
                clip.followTempo = follow;
                safeThis->arrangement.addClip (id, clip);
            });
        });
    });
}

// Le registrazioni audio appena chiuse: un clip sulla loro traccia, dove le hai suonate (Annulla le toglie)
void MainComponent::placeRecordedAudio()
{
    for (const auto& recorded : engine.collectRecordedAudio())
    {
        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        juce::String error;
        auto sample = AudioSample::load (recorded.file, formats, &error);

        if (sample == nullptr || engine.findTrack (recorded.trackId) == nullptr)
        {
            showWarning ("Recording not read", "\"" + recorded.file.getFileName() + "\": " + error);
            continue;
        }

        const auto tempo = engine.transport.getTempoMap();
        auto clip = AudioClips::makeClip (sample, recorded.clip.start, *tempo);
        clip.start = std::max (0.0, recorded.clip.start);
        clip.offset = recorded.clip.offset;

        // Non oltre la fine del file: offset e giro sono al tempo dove comincia, la lunghezza segue i cambi di tempo
        const auto fileLeft = (clip.loopLength - clip.offset) * 60.0 / tempo->bpmAt (clip.start);
        clip.length = std::max (1.0 / 16.0, std::min (recorded.clip.length, tempo->beatsAfter (clip.start, fileLeft)));

        for (const auto& [offset, length] : recorded.clip.takes)
            clip.takes.push_back ({ offset, std::max (1.0 / 16.0, std::min (length, clip.loopLength - offset)) });

        clip.take = recorded.clip.take;
        arrangement.addClip (recorded.trackId, clip);
    }
}

// Il pulsante dell'ingresso di una traccia audio: da quale ingresso della scheda registra, e se lo ascolti
void MainComponent::showInputMenu (int trackId)
{
    auto* track = engine.findTrack (trackId);

    if (track == nullptr || ! track->isAudio)
        return;

    auto* device = deviceManager.getCurrentAudioDevice();
    const auto hasInputDevice = device != nullptr && deviceManager.getAudioDeviceSetup().inputDeviceName.isNotEmpty();
    const auto numInputs = hasInputDevice ? std::min (AudioEngine::maxInputs, device->getInputChannelNames().size()) : 0;
    const auto left = track->inputLeft.load(), right = track->inputRight.load();
    static constexpr int monoId = 1, stereoId = 100, listenId = 500, tunerId = 600, settingsId = 1000;

    juce::PopupMenu menu;
    menu.addSectionHeader ("Record from input");

    if (numInputs == 0)
        menu.addItem (-1, "No input interface: choose one in Settings", false);

    for (int i = 0; i < numInputs; ++i)
        menu.addItem (monoId + i, juce::String (i + 1) + " (mono)", true, left == i && right < 0);

    for (int i = 0; i + 1 < numInputs; i += 2)
        menu.addItem (stereoId + i, juce::String (i + 1) + "+" + juce::String (i + 2) + " (stereo)", true, left == i && right == i + 1);

    menu.addSeparator();
    menu.addItem (listenId, "Monitor the input (in headphones, with the track effects)", numInputs > 0, track->monitoring.load());
    menu.addItem (tunerId, "Tuner...", numInputs > 0);
    menu.addItem (settingsId, "Audio settings...");

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, trackId] (int result)
    {
        auto* chosen = engine.findTrack (trackId);

        if (chosen == nullptr || result <= 0)
            return;

        if (result == settingsId)
        {
            openSettings (SettingsWindow::Page::audio);
            return;
        }

        if (result == tunerId)
        {
            openTuner (trackId);
            return;
        }

        if (result == listenId)
        {
            chosen->monitoring.store (! chosen->monitoring.load());
            switchOnInputs (chosen->inputLeft.load(), chosen->inputRight.load());
        }
        else
        {
            const auto stereo = result >= stereoId;
            const auto first = result - (stereo ? stereoId : monoId);
            chosen->inputLeft.store (first);
            chosen->inputRight.store (stereo ? first + 1 : -1);
            switchOnInputs (first, stereo ? first + 1 : -1);
        }

        arrangement.repaint();
    });
}

// L'accordatore ascolta l'ingresso di una traccia audio: quella chiesta, se no quella scelta, se no la prima.
// Ce n'è uno solo: aperto su un'altra traccia, passa a questa
void MainComponent::openTuner (int trackId)
{
    if (trackId < 0)
    {
        if (const auto* selected = engine.findTrack (engine.getSelectedTrackId()); selected != nullptr && selected->isAudio)
            trackId = selected->midi.getId();

        for (int i = 0; i < engine.getNumTracks() && trackId < 0; ++i)
            if (engine.getTrack (i).isAudio)
                trackId = engine.getTrack (i).midi.getId();
    }

    const auto* track = engine.findTrack (trackId);

    if (track == nullptr || ! track->isAudio)
    {
        showWarning ("An audio track is needed",
                     "The tuner listens to the input of an audio track: add one with + Audio and choose its input.");
        return;
    }

    if (deviceManager.getAudioDeviceSetup().inputDeviceName.isEmpty())
    {
        showWarning ("No input interface",
                     juce::String::fromUTF8 ("Choose the input interface in Settings \xe2\x86\x92 Audio, then reopen the tuner."));
        return;
    }

    if (tunerWindow != nullptr && tunerWindow->getTrackId() == trackId)
    {
        tunerWindow->toFront (true);
        return;
    }

    tunerWindow.reset();
    switchOnInputs (track->inputLeft.load(), track->inputRight.load());
    tunerWindow = std::make_unique<TunerWindow> (engine, trackId, *settings.getUserSettings(), *this);

    // La finestra non si elimina da sola dentro il suo pulsante: lo fa il giro successivo
    tunerWindow->onCloseRequested = [safeThis = juce::Component::SafePointer<MainComponent> (this)]
    {
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->tunerWindow.reset();
        });
    };
}

// Gli ingressi che servono a una traccia si accendono anche sulla scheda (la scheda riparte un attimo)
void MainComponent::switchOnInputs (int left, int right)
{
    auto setup = deviceManager.getAudioDeviceSetup();

    if (setup.inputDeviceName.isEmpty() || (setup.inputChannels[left] && (right < 0 || setup.inputChannels[right])))
        return;

    setup.useDefaultInputChannels = false;
    setup.inputChannels.setBit (left);

    if (right >= 0)
        setup.inputChannels.setBit (right);

    deviceManager.setAudioDeviceSetup (setup, true);
}

// La batteria su Sol Drum (i colpi sui pad, in un clip che si apre nel Tracker), la melodia o gli accordi
// su Sol Synth (nel piano roll). Su una traccia che ha già uno strumento con un suono di Francesco, prima si chiede
// (withInstrument).
void MainComponent::convertToMidi (AudioToMidi::Kind kind, const std::shared_ptr<const AudioSample>& sample, double bpm, int trackIndex, double beat)
{
    const auto drums = kind == AudioToMidi::Kind::drums;
    juce::MouseCursor::showWaitCursor();
    const auto result = drums ? AudioToMidi::drums (*sample, bpm)
                      : kind == AudioToMidi::Kind::melody ? AudioToMidi::melody (*sample, bpm)
                                                          : AudioToMidi::harmony (*sample, bpm);
    juce::MouseCursor::hideWaitCursor();

    if (result.notes.empty())
    {
        showWarning (drums ? "No hits found" : kind == AudioToMidi::Kind::melody ? "No notes found" : "No chords found",
                     "In \"" + sample->file.getFileName()
                         + (drums ? "\" I found no drum hits to convert."
                                  : kind == AudioToMidi::Kind::melody ? "\" I found no notes to convert: it needs a pitched sound (bass, synth, voice)."
                                                                      : "\" I found no chords to convert: it needs several notes together (a pad, a chord progression)."));
        return;
    }

    const auto isNewTrack = trackIndex < 0;

    if (isNewTrack)
        arrangement.addTrack();
    else
        arrangement.selectTrack (engine.getTrack (trackIndex).midi.getId());

    const auto trackId = engine.getSelectedTrackId();
    const auto name = sample->file.getFileNameWithoutExtension();
    const auto instrument = drums ? AudioEngine::InstrumentKind::drum : AudioEngine::InstrumentKind::synth;

    withInstrument (trackId, instrument, isNewTrack, [this, result, name, beat, isNewTrack, trackId, drums] (AudioEngine::Track& track)
    {
        if (isNewTrack)
            track.midi.name = name.substring (0, 60);

        arrangement.addClip (trackId, AudioToMidi::clipOf (result, name, beat, drums));
        arrangement.repaint();
        showClipPage();
    });
}

Manual::Place MainComponent::manualPlace()
{
    using Place = Manual::Place;

    if (activeView == ActiveView::library)
        return Place::library;

    if (activeView == ActiveView::arrangement || ! detailOpen)
        return Place::arrangement;

    switch (detail.getPage())
    {
        case DetailPanel::Page::notes:   return Place::pianoRoll;
        case DetailPanel::Page::tracker: return Place::tracker;
        case DetailPanel::Page::sequencer: return Place::sequencer;
        case DetailPanel::Page::mixer:   return Place::mixer;
        case DetailPanel::Page::reference: return Place::reference;
        case DetailPanel::Page::effects: return Place::mixer;
        case DetailPanel::Page::plugins: return Place::settings; // il manuale dei plugin sta in Settings → Plugins

        case DetailPanel::Page::instrument:
            if (const auto* track = engine.findTrack (engine.getSelectedTrackId()))
                return track->getInstrumentKind() == AudioEngine::InstrumentKind::drum      ? Place::drum
                     : track->getInstrumentKind() == AudioEngine::InstrumentKind::sampler   ? Place::sampler
                                                                                            : Place::synth;
            return Place::synth;
    }

    return Place::arrangement;
}

bool MainComponent::trackerHasKeys() const
{
    return activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::tracker;
}

void MainComponent::mouseDown (const juce::MouseEvent& event)
{
    const auto* clicked = event.eventComponent;

    // Tasto destro sulla casella BPM: la corsia TEMPO
    if (event.mods.isPopupMenu() && (clicked == &bpmSlider || bpmSlider.isParentOf (clicked) || clicked == &bpmLabel))
    {
        const auto playhead = std::max (0.0, engine.transport.getPositionInBeats());
        juce::PopupMenu menu;
        menu.addItem ("Show the tempo lane (tempo changes)", ! engine.tempoLaneVisible, false, [this] { arrangement.showTempoLane(); });
        menu.addItem ("Add a tempo change where the song is now", playhead > 0.0, false, [this, playhead] { arrangement.addTempoChange (playhead); });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }

    // La casella di ricerca della Libreria tiene il focus per scriverci; il resto lo lascia alla finestra
    const auto inTextEditor = dynamic_cast<const juce::TextEditor*> (clicked) != nullptr
                           || clicked->findParentComponentOfClass<juce::TextEditor>() != nullptr;

    if (! inTextEditor)
        grabKeyboardFocus();

    auto clickedView = activeView;

    if (clicked == &arrangement || arrangement.isParentOf (clicked))
        clickedView = ActiveView::arrangement;
    else if (clicked == &detail || detail.isParentOf (clicked))
        clickedView = ActiveView::detail;
    else if (clicked == &library || library.isParentOf (clicked))
        clickedView = ActiveView::library;

    if (clickedView != activeView)
    {
        activeView = clickedView;
        repaint();
    }
}

// Una cornice sottile attorno a Libreria, tracce e pannello Dettaglio; quella della vista attiva è rossa
void MainComponent::paintOverChildren (juce::Graphics& g)
{
    if (intro != nullptr && intro->isVisible())
        return; // i bordi delle parti non si disegnano sopra l'introduzione

    // Né sopra le finestrelle aperte dentro la finestra (domande, avvisi, finestre per i file)
    auto& modals = *juce::ModalComponentManager::getInstance();

    for (int i = 0; i < modals.getNumModalComponents(); ++i)
        if (auto* modal = modals.getModalComponent (i); modal != nullptr && modal->getParentComponent() == this)
            g.excludeClipRegion (modal->getBounds());

    const std::array<std::pair<juce::Component*, ActiveView>, 3> views {{
        { &arrangement, ActiveView::arrangement }, { &detail, ActiveView::detail }, { &library, ActiveView::library }
    }};

    for (auto [view, which] : views)
    {
        if (! view->isVisible())
            continue;

        g.setColour (which == activeView ? SolColours::accent : SolColours::outline);
        g.drawRect (view->getBounds().expanded (1), 1);
    }
}

void MainComponent::SkipButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    // Una sbarra e un triangolo: |◀ all'inizio, ▶| alla fine
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (12.0f, 11.0f);
    const auto barX = end ? area.getRight() - 2.0f : area.getX();
    juce::Path triangle;

    if (end)
        triangle.addTriangle (area.getX(), area.getY(), area.getRight() - 3.5f, area.getCentreY(), area.getX(), area.getBottom());
    else
        triangle.addTriangle (area.getRight(), area.getY(), area.getX() + 3.5f, area.getCentreY(), area.getRight(), area.getBottom());

    g.setColour (highlighted || down ? SolColours::accentLight : SolColours::text);
    g.fillRect (barX, area.getY(), 2.0f, area.getHeight());
    g.fillPath (triangle);
}

void MainComponent::togglePlayStop()
{
    if (engine.transport.isPlaying())
    {
        engine.stopRecording();
        engine.transport.stop();
    }
    else
    {
        engine.transport.play (engine.transport.getCue()); // dal punto scelto sul righello
    }

    updateTransportButtons();
}

void MainComponent::toggleRecording()
{
    // Le tracce audio armate hanno bisogno di una scheda d'ingresso, con i loro ingressi accesi
    if (! engine.isRecording())
    {
        for (int i = 0; i < engine.getNumTracks(); ++i)
        {
            const auto& track = engine.getTrack (i);

            if (! track.isAudio || ! track.audioArmed.load())
                continue;

            if (deviceManager.getAudioDeviceSetup().inputDeviceName.isEmpty())
            {
                showWarning ("No input interface",
                             juce::String::fromUTF8 ("To record an audio track, choose the interface the sound comes in from: "
                                                     "Settings \xe2\x86\x92 Audio \xe2\x86\x92 Input."));
                return;
            }

            switchOnInputs (track.inputLeft.load(), track.inputRight.load());
        }
    }

    if (engine.isRecording())
    {
        engine.stopRecording(); // la musica continua: Stop ferma tutto
    }
    else if (const auto song = projects.getProjectFile();
             ! engine.startRecording (countInToggle.getToggleState(),
                                      song != juce::File() ? AudioClips::folderFor (song) : ProjectFile::songsFolder().getChildFile ("Audio")))
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle ("No armed track")
                                          .withMessage ("Arm a track to record: click the dot next to its name "
                                                        "(Ctrl+click arms more than one).")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (this),
                                      nullptr);
    }

    updateTransportButtons();
}

void MainComponent::updateTransportButtons()
{
    const auto recording = engine.isRecording();

    playButton.setButtonText (engine.transport.isPlaying() ? "Stop" : "Play");
    recordButton.setToggleState (recording, juce::dontSendNotification);
    loopToggle.setEnabled (! recording); // cambiare il loop a metà confonderebbe la registrazione
    loopBarsSlider.setEnabled (! recording);
    pianoRoll.setEditingEnabled (! recording);
    audioEditor.setEditingEnabled (! recording);
    tracker.setEditingEnabled (! recording);
    arrangement.setEditingEnabled (! recording);

    // Dopo una registrazione su una traccia senza clip aperto: apre il clip appena creato
    if (! recording && ! openClip.isOpen())
        arrangement.selectTrack (engine.getSelectedTrackId());

    pianoRoll.repaint();
    tracker.repaint();
    arrangement.repaint();
}

void MainComponent::updateLoop()
{
    engine.transport.setLoop (loopToggle.getToggleState(), loopBarsSlider.getValue() * Transport::beatsPerBar);
    arrangement.repaint();
}

void MainComponent::selectionChanged()
{
    effectsView.showTrack (engine.getSelectedTrackId());
    pianoRoll.refresh();
    tracker.refresh();
    showClipPage();
    detail.refreshInstrument(); // la pagina Strumento segue la traccia scelta
}

bool MainComponent::audioPageShown() const
{
    const auto* selected = engine.findTrack (engine.getSelectedTrackId());
    return selected != nullptr && selected->isAudio;
}

// Aprendo un clip, il pannello passa a Note o Tracker come l'hai guardato l'ultima volta.
// Un clip ancora vuoto resta nella pagina che stai guardando (e se la ricorda).
void MainComponent::showClipPage()
{
    const auto* clip = openClip.getClip();

    // Un clip audio si vede nella pagina Audio (la prima, quella delle note)
    if (clip != nullptr && clip->isAudio())
    {
        if (detail.getPage() == DetailPanel::Page::tracker)
            detail.showPage (DetailPanel::Page::notes);

        return;
    }

    if (clip == nullptr || detail.getPage() == DetailPanel::Page::instrument || detail.getPage() == DetailPanel::Page::mixer
        || detail.getPage() == DetailPanel::Page::reference)
        return;

    if (clip->notes.empty())
    {
        openClip.setShowInTracker (detail.getPage() == DetailPanel::Page::tracker);
        return;
    }

    const auto wanted = clip->showInTracker ? DetailPanel::Page::tracker : DetailPanel::Page::notes;

    if (detail.getPage() != wanted)
        detail.showPage (wanted);
}

// Ogni traccia può avere aperta la finestra del suo synth; se è già aperta torna davanti
void MainComponent::openSynthWindow (int trackId)
{
    // Ancora nessuno strumento: prima si sceglie quale
    if (const auto* chosen = engine.findTrack (trackId); chosen != nullptr && ! chosen->hasInstrument())
    {
        showInstrumentMenu (trackId);
        return;
    }

    if (auto existing = synthWindows.find (trackId); existing != synthWindows.end())
    {
        existing->second->toFront (true);
        return;
    }

    auto* track = engine.findTrack (trackId);

    if (track == nullptr || track->isAudio)
        return;

    // Un synth degli altri ha la sua finestra di plugin
    if (track->getInstrumentKind() == AudioEngine::InstrumentKind::plugin)
    {
        PluginWindow::show (track->pluginInstrument, engine.shareTrack (trackId), "Track \"" + track->midi.name + "\"");
        return;
    }

    detail.releaseSynth (trackId); // un synth ha un pannello aperto in un posto solo
    auto window = std::make_unique<SynthWindow> (track->midi.name, track->instrument(), *this);

    // La finestra non si elimina da sola dentro il suo pulsante: lo fa il giro successivo
    window->onCloseRequested = [safeThis = juce::Component::SafePointer<MainComponent> (this), trackId]
    {
        juce::MessageManager::callAsync ([safeThis, trackId]
        {
            if (safeThis != nullptr)
                safeThis->closeSynthWindow (trackId);
        });
    };

    synthWindows[trackId] = std::move (window);
    detail.refreshInstrument();
}

void MainComponent::closeSynthWindow (int trackId)
{
    synthWindows.erase (trackId);
    detail.refreshInstrument();
}

//==============================================================================
// La barra dei menu

namespace
{
    juce::PopupMenu::Item menuItem (const juce::String& text, const juce::String& shortcut, bool enabled, std::function<void()> action,
                                    bool ticked = false)
    {
        juce::PopupMenu::Item item (text);
        item.shortcutKeyDescription = shortcut;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        item.action = std::move (action);
        return item;
    }
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "View", "Settings", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int topLevelMenuIndex, const juce::String&)
{
    switch (topLevelMenuIndex)
    {
        case 0: return makeFileMenu();
        case 1: return makeEditMenu();
        case 2: return makeViewMenu();

        case 3:
        {
            using Page = SettingsWindow::Page;
            juce::PopupMenu menu;
            menu.addItem (menuItem ("Settings...", "Ctrl+,", true, [this] { openSettings(); }));
            menu.addSeparator();
            menu.addItem (menuItem ("Audio", {}, true, [this] { openSettings (Page::audio); }));
            menu.addItem (menuItem ("MIDI", {}, true, [this] { openSettings (Page::midi); }));
           #if SOL_VR
            menu.addItem (menuItem ("Bluetooth MIDI keyboard...", {}, true, [this] { connectBluetoothKeyboard(); }));
            menu.addItem (menuItem ("File access...", {}, true, [this]
            {
                if (filesAllowed)
                    showWarning ("File access", "Sol DAW VR can already open and save your files.");
                else
                    showFilesNotice();
            }));
           #endif
            menu.addItem (menuItem ("AI", {}, true, [this] { openSettings (Page::sol); }));
            menu.addItem (menuItem ("General", {}, true, [this] { openSettings (Page::general); }));
            menu.addItem (menuItem ("Plugins", {}, true, [this] { openSettings (Page::plugins); }));
            return menu;
        }

        case 4:
        {
            juce::PopupMenu menu;
            menu.addItem (menuItem ("Manual", "F1", true, [this] { ManualWindow::show (*this); }));
            menu.addItem (menuItem ("Keyboard shortcuts", {}, true, [this] { HelpWindows::showShortcuts (*this); }));
            menu.addSeparator();
            menu.addItem (menuItem ("Play the intro", {}, true, [this] { playIntro (false); }));
            menu.addItem (menuItem ("About Sol DAW", {}, true, [this] { HelpWindows::showAbout (*this); }));
            return menu;
        }

        default: break;
    }

    return {};
}

juce::PopupMenu MainComponent::makeFileMenu()
{
    const auto free = ! engine.isRecording();
    juce::PopupMenu recent;

    for (const auto& file : projects.getRecentProjects())
        recent.addItem (menuItem (file.getFileNameWithoutExtension(), {}, free, [this, file] { projects.openProjectFile (file); }));

    if (recent.getNumItems() == 0)
        recent.addItem (menuItem ("No recent songs", {}, false, nullptr));
    else
    {
        recent.addSeparator();
        recent.addItem (menuItem ("Clear the list", {}, true, [this] { projects.clearRecentProjects(); }));
    }

    juce::PopupMenu menu;
    menu.addItem (menuItem ("New", "Ctrl+N", free, [this] { projects.newProject(); }));

   #if ! SOL_VR
    // I template: un brano nuovo per genere, che suona subito (non nel visore: pieni di strumenti ed effetti, il
    // processore del Quest non ce la fa)
    juce::PopupMenu templates;

    for (int i = 0; i < (int) SongTemplates::genres().size(); ++i)
    {
        const auto& genre = SongTemplates::genres()[(size_t) i];
        templates.addItem (menuItem (genre.name + "  (" + juce::String ((int) genre.bpm) + " BPM)", {}, free, [this, i]
        {
            projects.newFromTemplate ([i] { return SongTemplates::make (i, (juce::uint32) juce::Random::getSystemRandom().nextInt()); });
        }));
    }

    menu.addSubMenu ("New from template", templates, free);
   #endif
    menu.addItem (menuItem ("Open...", "Ctrl+O", free, [this] { projects.openProject(); }));
    menu.addSubMenu ("Open recent", recent);
    menu.addSeparator();
    menu.addItem (menuItem ("Save", "Ctrl+S", true, [this] { projects.saveProject(); }));
    menu.addItem (menuItem ("Save as...", "Ctrl+Shift+S", true, [this] { projects.saveProjectAs(); }));
    menu.addSeparator();
    menu.addItem (menuItem ("Import MIDI file...", "Ctrl+I", free, [this] { importMidi(); }));
    menu.addItem (menuItem ("Import video...", {}, free, [this] { importVideo(); }));
    menu.addItem (menuItem ("Export audio...", "Ctrl+Shift+E", free, [this] { exportAudio(); }));
    menu.addItem (menuItem (juce::String::fromUTF8 ("\xe2\x9c\xa6 Master in the Aether app..."), {}, free, [this] { masterInAetherApp(); }));
    menu.addItem (menuItem ("Export MIDI...", {}, free, [this] { exportMidi(); }));
    menu.addItem (menuItem ("Export video with the mix...", {}, free && ! engine.picture.isEmpty(), [this] { exportVideo(); }));
   #if SOL_PERSONAL_VOICE
    menu.addSeparator();
    menu.addItem (menuItem ("Sol Voice (speak a phrase)...", {}, free, [this] { openSolVoice (engine.getSelectedTrackId(), -1.0); }));
   #endif
    menu.addSeparator();
    menu.addItem (menuItem ("Quit", "Ctrl+Q", true, [] { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); }));
    return menu;
}

juce::PopupMenu MainComponent::makeEditMenu()
{
    juce::PopupMenu menu;
    auto add = [this, &menu] (const juce::String& text, const juce::String& shortcut, EditCommand command)
    {
        menu.addItem (menuItem (text, shortcut, canEdit (command), [this, command] { edit (command); }));
    };

    add ("Undo", "Ctrl+Z", EditCommand::undo);
    add ("Redo", "Ctrl+Y", EditCommand::redo);
    menu.addSeparator();
    add ("Cut", "Ctrl+X", EditCommand::cut);
    add ("Copy", "Ctrl+C", EditCommand::copy);
    add ("Paste", "Ctrl+V", EditCommand::paste);
    add ("Duplicate", "Ctrl+D", EditCommand::duplicate);
    add ("Delete", "Del", EditCommand::remove);
    add ("Select all", "Ctrl+A", EditCommand::selectAll);
    menu.addSeparator();
    add ("Split clip", "Ctrl+E", EditCommand::split);
    add ("Quantize", "Q", EditCommand::quantize);
    return menu;
}

juce::PopupMenu MainComponent::makeViewMenu()
{
    using Page = DetailPanel::Page;
    const auto pageShown = [this] (Page page) { return detailOpen && detail.getPage() == page; };

    juce::PopupMenu menu;
    menu.addItem (menuItem ("Library", "Ctrl+Alt+B", true, [this] { setLibraryOpen (! libraryOpen); }, libraryOpen));
    menu.addItem (menuItem ("Bottom panel", "Ctrl+Alt+L", true, [this] { setDetailOpen (! detailOpen); }, detailOpen));
    menu.addSeparator();
    menu.addItem (menuItem ("Notes (piano roll)", {}, true, [this] { showDetailPage (Page::notes); }, pageShown (Page::notes)));
    menu.addItem (menuItem ("Tracker", {}, true, [this] { showDetailPage (Page::tracker); }, pageShown (Page::tracker)));
    menu.addItem (menuItem ("Instrument", {}, true, [this] { showDetailPage (Page::instrument); }, pageShown (Page::instrument)));
    menu.addItem (menuItem ("Effects", {}, true, [this] { showDetailPage (Page::effects); }, pageShown (Page::effects)));
    menu.addItem (menuItem ("Plugins", {}, true, [this] { showDetailPage (Page::plugins); }, pageShown (Page::plugins)));
    menu.addItem (menuItem ("Mixer", "Ctrl+Alt+M", true, [this] { showDetailPage (Page::mixer); }, pageShown (Page::mixer)));
    menu.addItem (menuItem ("Reference", {}, true, [this] { showDetailPage (Page::reference); }, pageShown (Page::reference)));
    menu.addSeparator();
    menu.addItem (menuItem ("Tuner", {}, true, [this] { openTuner (-1); }, tunerWindow != nullptr));
    menu.addItem (menuItem ("Video monitor", {}, true, [this]
    {
        if (videoMonitor != nullptr)
            videoMonitor.reset();
        else
            showVideoMonitor();
    }, videoMonitor != nullptr));
    menu.addItem (menuItem ("AI", "F2", true, [this] { toggleSol(); }, solWindow != nullptr && solWindow->isVisible()));
    return menu;
}

void MainComponent::showDetailPage (DetailPanel::Page page)
{
    detail.showPage (page);
    setDetailOpen (true);
}

// Il piano roll lavora sulle note quando è la vista attiva; nella vista tracce si lavora sui clip
bool MainComponent::canEdit (EditCommand command)
{
    if (engine.isRecording())
        return false;

    const auto notesActive = activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::notes;

    if (notesActive && audioPageShown())
        return audioEditor.canPerform (command);

    if (notesActive)
        return pianoRoll.canPerform (command);

    if (command == EditCommand::undo)
        return openClip.canUndo();

    if (command == EditCommand::redo)
        return openClip.canRedo();

    return activeView == ActiveView::arrangement && arrangement.canPerform (command);
}

void MainComponent::edit (EditCommand command)
{
    if (! canEdit (command))
        return;

    if (activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::notes && audioPageShown())
        audioEditor.perform (command);
    else if (activeView == ActiveView::detail && detailOpen && detail.getPage() == DetailPanel::Page::notes)
        pianoRoll.perform (command);
    else if (command == EditCommand::undo || command == EditCommand::redo)
        undoOrRedo (command == EditCommand::redo);
    else
        arrangement.perform (command);
}

// Il video originale con il mix al posto del suo audio (FFmpeg; il video non si ricomprime)
void MainComponent::exportVideo()
{
    if (engine.isRecording() || engine.picture.isEmpty())
        return;

    if (! Video::isAvailable())
    {
        Video::showMissingWindow (this, [safeThis = juce::Component::SafePointer<MainComponent> (this)] { if (safeThis != nullptr) safeThis->exportVideo(); });
        return;
    }

    // I clip che seguono il tempo devono essere già stirati: l'esportazione suona più veloce del tempo reale
    juce::MouseCursor::showWaitCursor();
    stretchWorker.finishNow (engine);
    juce::MouseCursor::hideWaitCursor();

    const auto song = projects.getProjectFile();
    const auto folder = (song != juce::File() ? song.getParentDirectory() : ProjectFile::songsFolder()).getChildFile ("Exports");
    VideoExportPanel::show (*this, engine, settings, song != juce::File() ? song.getFileNameWithoutExtension() : juce::String ("Untitled"), folder);
}

// Il MONITOR: il video che si muove con la musica (una finestra sola: se c'è già, viene davanti)
void MainComponent::showVideoMonitor()
{
    if (videoMonitor != nullptr)
    {
        videoMonitor->toFront (true);
        return;
    }

    // Il ritardo dell'uscita della scheda: l'immagine va con quello che si sente
    const auto latency = [this]
    {
        if (auto* device = deviceManager.getCurrentAudioDevice(); device != nullptr && device->getCurrentSampleRate() > 0.0)
            return (double) (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples()) / device->getCurrentSampleRate();

        return 0.0;
    };

    videoMonitor = std::make_unique<VideoMonitorWindow> (engine, latency, settings.getUserSettings(), *this);
    videoMonitor->onCloseRequested = [this]
    {
        const juce::Component::SafePointer<MainComponent> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->videoMonitor.reset();
        });
    };
}

// Il video su cui comporre: la corsia PICTURE (FFmpeg prepara la copia leggera)
void MainComponent::importVideo()
{
    if (engine.isRecording())
        return;

    videoChooser = FileDialogs::make ("Import a video", juce::File::getSpecialLocation (juce::File::userMoviesDirectory),
                                      "*.mp4;*.mov;*.mkv;*.webm;*.avi;*.m4v;*.mpg;*.mpeg;*.mxf;*.wmv", this);
    videoChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safeThis = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult().existsAsFile())
            safeThis->arrangement.importVideo (chooser.getResult());
    });
}

void MainComponent::importMidi()
{
    if (engine.isRecording())
        return;

    midiChooser = FileDialogs::make ("Import a MIDI file", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                     "*.mid;*.midi", this);
    midiChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult().existsAsFile())
            safeThis->arrangement.importMidi (chooser.getResult());
    });
}

void MainComponent::refreshControls()
{
    updateTransportButtons();
    bpmSlider.setValue (engine.transport.getBpm(), juce::dontSendNotification);
    metronomeToggle.setToggleState (engine.metronome.isEnabled(), juce::dontSendNotification);
    loopToggle.setToggleState (engine.transport.isLooping(), juce::dontSendNotification);
    loopBarsSlider.setValue (engine.transport.getLoopLengthBeats() / Transport::beatsPerBar, juce::dontSendNotification);
    arrangement.refresh();
    arrangement.selectTrack (engine.getSelectedTrackId()); // apre un clip della traccia scelta
}

void MainComponent::openSettings (std::optional<SettingsWindow::Page> page)
{
    SettingsWindow::Context context { deviceManager, settings,
                                      [this] { usingFallbackDevice = false; },
                                      [this] (const AppSettings::General& general) { applyGeneralSettings (general); } };
    SettingsWindow::show (context, *this, page);
}

#if SOL_VR
// Le tastiere Bluetooth il visore non le passa da solo alle app: si cercano e si accoppiano qui (la finestra di JUCE).
// Serve il permesso "dispositivi nelle vicinanze", che chiede Sol DAW VR (Godot): poi si torna qui
void MainComponent::connectBluetoothKeyboard()
{
    if (! juce::BluetoothMidiDevicePairingDialogue::isAvailable())
    {
        showWarning ("Bluetooth MIDI keyboard", "Bluetooth MIDI keyboards can be connected in the headset.");
        return;
    }

    if (! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::bluetoothMidi))
    {
        if (askForBluetoothPermission != nullptr)
            askForBluetoothPermission();

        return;
    }

    auto area = getLocalBounds().withSizeKeepingCentre (640, 460);
    juce::BluetoothMidiDevicePairingDialogue::open (nullptr, &area);
}

void MainComponent::bluetoothPermissionAnswered (bool granted)
{
    if (granted)
        connectBluetoothKeyboard();
    else
        showWarning ("Bluetooth MIDI keyboard",
                     "Without the \"Nearby devices\" permission the headset cannot look for Bluetooth keyboards.\n\n"
                     "You can allow it in the Quest settings: Apps, Sol DAW VR, Permissions.");
}

// I brani (Music/Sol DAW), i campioni e gli audio stanno nei file del visore: senza "accesso a tutti i file" le
// cartelle sembrano vuote. Il permesso non si chiede con una finestrella: il Quest apre la sua pagina delle impostazioni
void MainComponent::filesAccessChanged (bool allowed)
{
    const bool gained = allowed && ! filesAllowed, lost = ! allowed && filesAllowed;
    filesAllowed = allowed;

    if (gained)
    {
        // Le cartelle già aperte si rileggono: la Libreria e una finestra per i file rimasta aperta
        library.loadFolders();
        std::function<void (juce::Component&)> refresh = [&refresh] (juce::Component& c)
        {
            if (auto* browser = dynamic_cast<juce::FileBrowserComponent*> (&c))
                browser->refresh();

            for (auto* child : c.getChildren())
                refresh (*child);
        };

        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            refresh (*juce::Desktop::getInstance().getComponent (i));
    }
    else if (lost && startupDone) // solo quando cambia: ogni volta che l'app riprende sarebbe una seccatura
    {
        showFilesNotice();
    }
}

void MainComponent::showFilesNotice()
{
    if (filesAllowed || filesNoticeOpen || askForFilesPermission == nullptr)
        return;

    filesNoticeOpen = true;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Sol DAW VR needs your files")
                                      .withMessage ("To open and save songs and to load samples and audio files, the headset must let "
                                                    "Sol DAW VR use its files.\n\n"
                                                    "Press Allow: the Quest opens its settings page. Turn on "
                                                    "\"Allow access to manage all files\", then come back here.\n\n"
                                                    "You can do it later from Settings, File access.")
                                      .withButton ("Allow", 1)
                                      .withButton ("Later", 0)
                                      .withAssociatedComponent (this),
                                  [safeThis = juce::Component::SafePointer<MainComponent> (this)] (int answer)
    {
        if (safeThis == nullptr)
            return;

        safeThis->filesNoticeOpen = false;

        if (answer == 1 && safeThis->askForFilesPermission != nullptr)
            safeThis->askForFilesPermission();
    });
}

void MainComponent::enableNewMidiInputs()
{
    juce::StringArray names;

    for (const auto& info : juce::MidiInput::getAvailableDevices())
    {
        names.add (info.name);

        if (! deviceManager.isMidiInputDeviceEnabled (info.identifier))
            deviceManager.setMidiInputDeviceEnabled (info.identifier, true);
    }

    juce::Logger::writeToLog ("MIDI keyboards: " + (names.isEmpty() ? juce::String ("none") : names.joinIntoString (", ")));
}

namespace
{
    // La pagina che la traccia ricorda (la prima se non c'è più: effetto tolto, strumento cambiato)
    int deskIndexOf (const std::vector<ControllerPages::Page>& pages, const juce::String& wanted)
    {
        const auto found = std::find_if (pages.begin(), pages.end(), [&wanted] (const ControllerPages::Page& p) { return p.name == wanted; });
        return found != pages.end() ? (int) std::distance (pages.begin(), found) : 0;
    }
}

MainComponent::DeskPage MainComponent::deskPage()
{
    auto& track = engine.getSelectedTrack();
    const auto pages = ControllerPages::pagesOf (engine, track);
    DeskPage result;
    result.track = track.midi.name + "  -  " + (track.isAudio ? juce::String ("Audio")
                                              : track.hasInstrument() ? track.instrument().getName() : juce::String ("no instrument"));
    result.count = (int) pages.size();

    if (pages.empty())
        return result;

    result.index = deskIndexOf (pages, deskPageOfTrack[track.midi.getId()]);
    const auto& page = pages[(size_t) result.index];
    const auto target = Automation::of (engine, track);
    result.page = page.name;

    for (const auto& knob : page.knobs)
    {
        const auto value = Automation::read (target, knob.id).value_or (0.0f);
        result.knobs.push_back ({ knob.name, Automation::text (target, knob.id, value), value });
    }

    return result;
}

void MainComponent::turnDeskKnob (int knob, float value)
{
    auto& track = engine.getSelectedTrack();
    const auto pages = ControllerPages::pagesOf (engine, track);

    if (pages.empty())
        return;

    const auto& page = pages[(size_t) deskIndexOf (pages, deskPageOfTrack[track.midi.getId()])];

    if (juce::isPositiveAndBelow (knob, (int) page.knobs.size()))
        Automation::apply (Automation::of (engine, track), page.knobs[(size_t) knob].id, value);
}

void MainComponent::changeDeskPage (int direction)
{
    auto& track = engine.getSelectedTrack();
    const auto pages = ControllerPages::pagesOf (engine, track);

    if (! pages.empty())
        deskPageOfTrack[track.midi.getId()] = pages[(size_t) juce::jlimit (0, (int) pages.size() - 1,
                                                                           deskIndexOf (pages, deskPageOfTrack[track.midi.getId()]) + direction)].name;
}
#endif

void MainComponent::restoreAtStartup()
{
    projects.restoreAtStartup();

   #if SOL_VR
    // Finché non si preme OK: nel visore i brani devono essere leggeri (se il visore si spegne prima, la volta dopo
    // ricompare)
    if (! settings.getUserSettings()->getBoolValue ("vrLightSongsNoticeSeen", false))
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Keep your songs light")
                                          .withMessage ("Sol DAW VR runs on the headset's own processor, which is much less powerful than a PC.\n\n"
                                                        "Use a few instruments and a few effects: big songs made on the PC may crackle here. "
                                                        "The genre templates are only in Sol DAW for the PC.\n\n"
                                                        "Watch CPU under the screen: when it turns red, the sound is about to crackle.")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (this),
                                      [safeThis = juce::Component::SafePointer<MainComponent> (this)] (int)
        {
            if (safeThis != nullptr)
                safeThis->settings.getUserSettings()->setValue ("vrLightSongsNoticeSeen", true);
        });
    }

    startupDone = true;
    showFilesNotice(); // senza l'accesso ai file: sopra l'avviso dei brani leggeri
   #endif

    if (usingFallbackDevice)
    {
        const auto current = deviceManager.getAudioDeviceSetup().outputDeviceName;
        showWarning ("Audio interface not found",
                     "\"" + AppSettings::savedOutputName (savedAudioState.get()) + "\" is not there (unplugged?).\n"
                     + "For now Sol DAW plays through \"" + (current.isNotEmpty() ? current : juce::String ("no interface")) + "\".\n\n"
                     + "When you plug it back in and reopen Sol DAW, it goes back to it by itself. "
                     + "To choose another one: Settings, Audio.");
    }
}

void MainComponent::playIntro (bool thenRestore)
{
    if (intro != nullptr)
        return;

    const auto general = AppSettings::readGeneral (*settings.getUserSettings());
    logo.setVisible (false); // il logo vero lo prende il logo che vola
    intro = std::make_unique<IntroOverlay> (engine.samplePreview, general.introSound, general.introSound && general.introVoice,
                                            [this] { return logo.getBounds().toFloat(); },
                                            [this, thenRestore]
                                            {
                                                intro.reset();
                                                logo.setVisible (true);
                                                grabKeyboardFocus();

                                                if (thenRestore)
                                                    restoreAtStartup();
                                            });
    addAndMakeVisible (*intro);
    intro->setBounds (getLocalBounds());
}

void MainComponent::applyGeneralSettings (const AppSettings::General& general)
{
    ProjectFile::setSongsFolder (general.songsFolder);
    projects.setAutosaveMinutes (general.autosaveMinutes);
    projects.setOpenLastProject (general.openLastProject);
    library.refreshSongs();
}

void MainComponent::timerCallback()
{
    placeRecordedAudio();

    // Il time-stretching: le versioni stirate per il tempo del brano, calcolate in sottofondo
    if (stretchWorker.update (engine))
    {
        arrangement.repaint();
        audioEditor.repaint();
    }

    if (engine.updateRecording())
    {
        pianoRoll.repaint();
        tracker.repaint();
        arrangement.repaint();
    }

    positionLabel.setText (formatPosition (engine.transport.getPositionInBeats()), juce::dontSendNotification);

    // Con i cambi di tempo la casella BPM dice il tempo di dove sei, e la scritta diventa AUTO
    const auto changing = ! engine.transport.getTempoMap()->isConstant();

    if (changing && ! bpmSlider.isMouseButtonDown (true))
        bpmSlider.setValue (engine.transport.getBpm(), juce::dontSendNotification);

    if (const auto label = juce::String (changing ? "AUTO" : "BPM"); bpmLabel.getText() != label)
    {
        bpmLabel.setText (label, juce::dontSendNotification);
        bpmLabel.setColour (juce::Label::textColourId, changing ? SolColours::violet : SolColours::text);
    }
}

// Chiamata dal thread MIDI: la scritta va aggiornata sul thread della finestra.
void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    engine.addMidiMessage (message); // note, pitch bend, pedale: tutto al synth

    // Con il Tracker in scrittura le note della tastiera si scrivono nel cursore
    if (message.isNoteOnOrOff())
    {
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<MainComponent> (this),
                                          pitch = message.getNoteNumber(), velocity = (int) message.getVelocity(), isOn = message.isNoteOn()]
        {
            if (safeThis == nullptr || ! safeThis->detailOpen || safeThis->detail.getPage() != DetailPanel::Page::tracker)
                return;

            if (isOn)
                safeThis->tracker.midiNoteOn (pitch, velocity);
            else
                safeThis->tracker.midiNoteOff (pitch);
        });
    }

    if (! message.isNoteOn())
        return;

    auto text = "Last MIDI note received: "
              + juce::MidiMessage::getMidiNoteName (message.getNoteNumber(), true, true, 4)
              + ", velocity " + juce::String (message.getVelocity());

    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<MainComponent> (this), text]
    {
        if (safeThis != nullptr)
            safeThis->lastNoteLabel.setText (text, juce::dontSendNotification);
    });
}

// Ogni modifica nelle impostazioni audio/MIDI viene salvata subito.
void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto state = deviceManager.createStateXml())
    {
        // Con la scheda di ripiego si salvano le tastiere MIDI, ma la scheda resta quella scelta da Franco
        if (usingFallbackDevice)
            state = AppSettings::keepSavedDevice (*state, savedAudioState.get());

        settings.getUserSettings()->setValue (audioSettingsKey, state.get());
        settings.saveIfNeeded();
    }
}

#if SOL_PERSONAL_VOICE
//==============================================================================
// Sol Voice: la finestra resta aperta; ogni "Speak a phrase" sposta solo il posto dove va la prossima frase
void MainComponent::openSolVoice (int trackId, double beat)
{
    voiceTrackId = trackId;
    voiceBeat = beat;

    if (voiceWindow == nullptr)
    {
        voiceWindow = std::make_unique<SolVoiceWindow> (engine.samplePreview, *settings.getUserSettings(), *this);
        voiceWindow->onCloseRequested = [safeThis = juce::Component::SafePointer<MainComponent> (this)]
        {
            juce::MessageManager::callAsync ([safeThis]
            {
                if (safeThis != nullptr)
                    safeThis->voiceWindow.reset();
            });
        };
        voiceWindow->onSaved = [this] { library.loadFolders(); };
        voiceWindow->onPutOnTrack = [this] (const juce::File& file, const juce::String& phrase, int colour) { putVoiceClip (file, phrase, colour); };
        voiceWindow->listMelodies = [this] { return listSingMelodies(); };
        voiceWindow->onSung = [this] (const juce::File& wav, const SolSing::Melody& melody) { putSungClip (wav, melody); };
    }

    voiceWindow->setTarget (describeVoiceTarget());
    voiceWindow->toFront (true);
}

juce::String MainComponent::describeVoiceTarget() const
{
    const auto* track = engine.findTrack (voiceTrackId);
    const auto where = voiceBeat < 0.0 ? juce::String ("at the play position")
                                       : "at bar " + juce::String (voiceBeat / Transport::beatsPerBar + 1.0, 2);

    if (track == nullptr || ! track->isAudio)
        return "a new audio track, " + where;

    return juce::String::fromUTF8 ("\xe2\x80\x9c") + track->midi.name + juce::String::fromUTF8 ("\xe2\x80\x9d ") + where;
}

// La frase come clip audio, così com'è (non segue il tempo del brano); il COLOR mette i suoi effetti sulla traccia
// (una volta sola: se la traccia ha già quell'effetto resta il suo). La frase dopo va subito dopo questa
void MainComponent::putVoiceClip (const juce::File& file, const juce::String& phrase, int colour)
{
    juce::AudioFormatManager formats;
    AudioSample::registerFormats (formats);
    juce::String error;
    const auto sample = AudioSample::load (file, formats, &error);

    if (sample == nullptr)
    {
        showWarning ("Sol Voice", "\"" + file.getFileName() + "\": " + error);
        return;
    }

    auto* track = engine.findTrack (voiceTrackId);

    if (track == nullptr || ! track->isAudio)
    {
        arrangement.addTrack (true, track != nullptr ? engine.indexOfTrack (voiceTrackId) : -1);

        if (! engine.getSelectedTrack().isAudio)
            return; // non si poteva aggiungere (stai registrando)

        engine.getSelectedTrack().midi.name = "Sol Voice";
        voiceTrackId = engine.getSelectedTrackId();
        track = engine.findTrack (voiceTrackId);
    }

    const auto beat = std::max (0.0, voiceBeat >= 0.0 ? voiceBeat : engine.transport.getPositionInBeats());
    auto clip = AudioClips::makeClip (sample, beat, *engine.transport.getTempoMap());
    clip.start = beat;
    clip.followTempo = false;
    clip.name = phrase.replace ("\n", " ").substring (0, 60);
    arrangement.addClip (voiceTrackId, clip);

    for (const auto& wanted : SolVoice::effectsFor (colour))
    {
        const auto& slots = track->effects.getSlots();

        if (std::none_of (slots.begin(), slots.end(), [&wanted] (const auto& slot) { return slot->type == wanted.type; }))
            if (auto* slot = track->effects.add (wanted.type))
                SolVoice::applyStartingPoint (*slot->processor, wanted.startingPoint);
    }

    if (engine.getSelectedTrackId() == voiceTrackId)
        effectsView.showTrack (voiceTrackId);

    voiceBeat = clip.start + clip.length;
    voiceWindow->setTarget (describeVoiceTarget());
    arrangement.repaint();
}

// SING: ogni clip MIDI con note è una melodia possibile (le note in fila, una alla volta, dall'inizio della clip)
std::vector<SolSing::Melody> MainComponent::listSingMelodies() const
{
    std::vector<SolSing::Melody> melodies;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        const auto& track = engine.getTrack (i);

        if (track.isAudio)
            continue;

        auto number = 0;

        for (const auto& clip : track.midi.getClips())
        {
            ++number;

            if (clip.isAudio() || clip.notes.empty())
                continue;

            SolSing::Melody melody;
            melody.trackId = track.midi.getId();
            melody.startBeat = clip.start;
            melody.bpm = engine.transport.getTempoMap()->bpmAt (clip.start);
            melody.name = track.midi.name + juce::String::fromUTF8 (" âº ")
                        + (clip.name.isNotEmpty() ? clip.name : "clip " + juce::String (number) + " (bar " + juce::String ((int) (clip.start / Transport::beatsPerBar) + 1) + ")");
            std::vector<SolSing::Note> notes;

            for (const auto& note : MidiTrack::notesOnTimeline ({ clip }))
                if (note.start >= clip.start - 1.0e-9 && note.start < clip.start + clip.length)
                    notes.push_back ({ note.start - clip.start, std::min (note.length, clip.start + clip.length - note.start), note.pitch });

            melody.notes = SolSing::monophonic (notes);

            if (! melody.notes.empty())
                melodies.push_back (std::move (melody));
        }
    }

    return melodies;
}

// Il canto di OpenUtau sulla traccia audio "Sol Sing" (sotto quella della melodia; se c'è già, la stessa). Il WAV
// comincia una battuta prima della melodia (SolSing::leadBeats): la clip parte dalla melodia e quella battuta resta
// nascosta a sinistra (si scopre tirando il bordo, se il brano lo permette)
void MainComponent::putSungClip (const juce::File& wav, const SolSing::Melody& melody)
{
    juce::AudioFormatManager formats;
    AudioSample::registerFormats (formats);
    juce::String error;
    const auto sample = AudioSample::load (wav, formats, &error);

    if (sample == nullptr)
    {
        showWarning ("Sol Voice SING", "\"" + wav.getFileName() + "\": " + error);
        return;
    }

    auto* target = static_cast<AudioEngine::Track*> (nullptr);

    for (int i = 0; i < engine.getNumTracks() && target == nullptr; ++i)
        if (engine.getTrack (i).isAudio && engine.getTrack (i).midi.name == "Sol Sing")
            target = &engine.getTrack (i);

    if (target == nullptr)
    {
        const auto below = engine.findTrack (melody.trackId) != nullptr ? engine.indexOfTrack (melody.trackId) + 1 : -1;
        arrangement.addTrack (true, below);

        if (! engine.getSelectedTrack().isAudio)
            return; // non si poteva aggiungere (stai registrando)

        engine.getSelectedTrack().midi.name = "Sol Sing";
        target = &engine.getSelectedTrack();
    }

    const auto hidden = std::min (SolSing::leadBeats, melody.startBeat); // quanto della battuta vuota resta prima
    auto clip = AudioClips::makeClip (sample, melody.startBeat - hidden, melody.bpm);
    clip.followTempo = false;
    clip.offset = SolSing::leadBeats - hidden;
    clip.length = std::max (1.0 / 16.0, clip.length - clip.offset);
    clip.name = wav.getFileNameWithoutExtension().upToLastOccurrenceOf ("_Voice", false, false);
    arrangement.addClip (target->midi.getId(), clip);
    arrangement.refresh();
}
#endif
