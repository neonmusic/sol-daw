#include "DetailPanel.h"
#include "SolColours.h"
#include "PluginLibrary.h"
#include "PluginWindow.h"

DetailPanel::DetailPanel (AudioEngine& engineToShow, PianoRoll& pianoRollToShow, AudioClipEditor& audioEditorToShow, TrackerView& trackerToShow,
                          MixerView& mixerToShow, ReferenceView& referenceToShow, EffectsView& effectsToShow)
    : engine (engineToShow), pianoRoll (pianoRollToShow), audioEditor (audioEditorToShow), tracker (trackerToShow), mixer (mixerToShow),
      referenceView (referenceToShow), effectsView (effectsToShow), sequencerView (engineToShow), pluginsView (engineToShow)
{
    addChildComponent (effectsView);
    addChildComponent (pluginsView);
    pluginsView.onFindPlugins = [this] { if (onFindPlugins != nullptr) onFindPlugins(); };
    pluginsView.onChoosePluginInstrument = [this] (int trackId, const juce::PluginDescription& chosen)
    {
        if (onChoosePluginInstrument != nullptr)
            onChoosePluginInstrument (trackId, chosen);
    };
    addChildComponent (sequencerView);
    sequencerView.onPrint = [this] (int trackId, Clip clip, bool onNewTrack)
    {
        if (onPrintSequencer != nullptr)
            onPrintSequencer (trackId, std::move (clip), onNewTrack);
    };
    addAndMakeVisible (pianoRoll);
    addChildComponent (audioEditor);
    addChildComponent (tracker);
    addChildComponent (mixer);
    addChildComponent (referenceView);

    const std::array<std::pair<juce::TextButton*, Page>, 8> tabs {{
        { &notesTab, Page::notes }, { &trackerTab, Page::tracker }, { &sequencerTab, Page::sequencer }, { &instrumentTab, Page::instrument }, { &effectsTab, Page::effects },
        { &pluginsTab, Page::plugins }, { &mixerTab, Page::mixer }, { &referenceTab, Page::reference }
    }};

    for (auto [tab, tabPage] : tabs)
    {
        tab->setWantsKeyboardFocus (false);
        tab->setTooltip ("Shift+Tab: next page");
        tab->onClick = [this, p = tabPage] { showPage (p); };
        addAndMakeVisible (*tab);
    }

    closeButton.setWantsKeyboardFocus (false);
    closeButton.setTooltip ("Close the panel (Ctrl+Alt+L)");
    closeButton.onClick = [this] { if (onCloseRequested != nullptr) onCloseRequested(); };
    addAndMakeVisible (closeButton);

    addReturnButton.setWantsKeyboardFocus (false);
    addReturnButton.setTooltip ("Add a return track (up to 4: A, B, C, D)");
    addReturnButton.onClick = [this] { mixer.addReturn(); };
    addChildComponent (addReturnButton);

    inWindowLabel.setText ("This track's instrument is open in a separate window", juce::dontSendNotification);
    inWindowLabel.setJustificationType (juce::Justification::centred);
    inWindowLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addChildComponent (inWindowLabel);

    chooseLabel.setText ("Choose an instrument for this track\nThe track stays silent until you choose one", juce::dontSendNotification);
    chooseLabel.setJustificationType (juce::Justification::centred);
    chooseLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    chooseLabel.setFont (juce::FontOptions (14.0f, juce::Font::italic));
    addChildComponent (chooseLabel);

    audioLabel.setText ("It's an audio track: it has no notes and no instrument.\n"
                        "The large waveform, the cuts and the fades are on the Audio page (the first one).",
                        juce::dontSendNotification);
    audioLabel.setJustificationType (juce::Justification::centred);
    audioLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addChildComponent (audioLabel);

    bringBackButton.setWantsKeyboardFocus (false);
    bringBackButton.onClick = [this]
    {
        if (onBringSynthBack != nullptr)
            onBringSynthBack (engine.getSelectedTrackId());
    };
    addChildComponent (bringBackButton);

    playsLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    playsLabel.setFont (juce::FontOptions (12.0f));
    playsLabel.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (playsLabel);

    const std::array<AudioEngine::InstrumentKind, 5> kinds { AudioEngine::InstrumentKind::synth, AudioEngine::InstrumentKind::sampler,
                                                             AudioEngine::InstrumentKind::drum, AudioEngine::InstrumentKind::pad,
                                                             AudioEngine::InstrumentKind::plugin };
    const std::array<juce::String, 5> names { "Sol Synth", "Sol Sampler", "Sol Drum", "Sol Pad", juce::String::fromUTF8 ("Plugin \xe2\x96\xbe") };
    const std::array<const char*, 5> tips { "Sol Synth: the synthesizer", "Sol Sampler: plays one sample of yours on the keyboard",
                                            "Sol Drum: the drum machine, 16 pads (seven machines, ready-made kits, or your samples)",
                                            "Sol Pad: deep, dark pads (four layers, blend, slow motion, huge space)",
                                            "A synth made by others (VST3 or LV2): Surge XT, OB-Xd... (the ones found in Settings > Plugins)" };

    for (size_t i = 0; i < instrumentButtons.size(); ++i)
    {
        auto& button = instrumentButtons[i];
        button.setButtonText (names[i]);
        button.setTooltip (tips[i]);
        button.setWantsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonOnColourId, SolColours::accent);
        button.onClick = [this, kind = kinds[i]]
        {
            if (kind == AudioEngine::InstrumentKind::plugin)
                showPluginInstrumentMenu();
            else if (onChooseInstrument != nullptr)
                onChooseInstrument (engine.getSelectedTrackId(), kind);
        };
        addChildComponent (button);
    }

    pluginLabel.setColour (juce::Label::textColourId, SolColours::text);
    pluginLabel.setFont (juce::FontOptions (14.0f));
    pluginLabel.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (pluginLabel);

    openPluginButton.setWantsKeyboardFocus (false);
    openPluginButton.onClick = [this]
    {
        const auto trackId = engine.getSelectedTrackId();

        if (auto* track = engine.findTrack (trackId))
            PluginWindow::show (track->pluginInstrument, engine.shareTrack (trackId), "Track \"" + track->midi.name + "\"");
    };
    addChildComponent (openPluginButton);

    audioInButton.setTooltip ("Audio in: another track, group or return plays into the plugin's input (BESSEL's AUDIO PLANET)");
    audioInButton.setWantsKeyboardFocus (false);
    audioInButton.onClick = [this] { showAudioInMenu (audioInButton); };
    addChildComponent (audioInButton);
    pluginLabel.addMouseListener (this, false); // tasto destro sul nome del plugin: lo stesso menu

    editorViewport.setScrollBarThickness (8);
    editorViewport.setWantsKeyboardFocus (false);
    addChildComponent (editorViewport);

    showPage (Page::notes);
}

DetailPanel::~DetailPanel()
{
    closeDockedEditor();
}

void DetailPanel::showPage (Page newPage)
{
    page = newPage;

    notesTab.setToggleState (page == Page::notes, juce::dontSendNotification);
    trackerTab.setToggleState (page == Page::tracker, juce::dontSendNotification);
    sequencerTab.setToggleState (page == Page::sequencer, juce::dontSendNotification);
    sequencerView.setVisible (page == Page::sequencer);
    instrumentTab.setToggleState (page == Page::instrument, juce::dontSendNotification);
    mixerTab.setToggleState (page == Page::mixer, juce::dontSendNotification);
    referenceTab.setToggleState (page == Page::reference, juce::dontSendNotification);
    effectsTab.setToggleState (page == Page::effects, juce::dontSendNotification);
    effectsView.setVisible (page == Page::effects);
    pluginsTab.setToggleState (page == Page::plugins, juce::dontSendNotification);
    pluginsView.setVisible (page == Page::plugins);

    mixer.setVisible (page == Page::mixer);
    referenceView.setVisible (page == Page::reference);
    addReturnButton.setVisible (page == Page::mixer);

    refreshInstrument();
    resized();
    repaint();

    if (onPageChanged != nullptr)
        onPageChanged (page);
}

void DetailPanel::showNextPage()
{
    showPage (page == Page::notes ? Page::tracker : page == Page::tracker ? Page::sequencer : page == Page::sequencer ? Page::instrument
            : page == Page::instrument ? Page::effects : page == Page::effects ? Page::plugins : page == Page::plugins ? Page::mixer
            : page == Page::mixer ? Page::reference : Page::notes);
}

// La pagina Strumento mostra il synth della traccia scelta, se non è già aperto in una finestra.
// Una traccia audio non ha note né strumento: Note, Tracker e Strumento lo dicono e basta.
void DetailPanel::refreshInstrument()
{
    const auto trackId = engine.getSelectedTrackId();
    const auto* selected = std::as_const (engine).findTrack (trackId);
    const auto audioTrack = selected != nullptr && selected->isAudio;
    const auto onInstrumentPage = page == Page::instrument && ! audioTrack;

    pianoRoll.setVisible (page == Page::notes && ! audioTrack);
    audioEditor.setVisible (page == Page::notes && audioTrack);
    notesTab.setButtonText (audioTrack ? "Audio" : "Notes");
    tracker.setVisible (page == Page::tracker && ! audioTrack);
    audioLabel.setVisible (audioTrack && (page == Page::tracker || page == Page::instrument));
    const auto inWindow = isSynthInWindow != nullptr && isSynthInWindow (trackId);
    const auto noInstrument = onInstrumentPage && selected != nullptr && ! selected->hasInstrument();

    // Un'altra traccia, o la stessa con un altro strumento: il pannello si rifà
    if (! onInstrumentPage || inWindow || noInstrument || dockedTrackId != trackId
        || (selected != nullptr && selected->getInstrumentKind() != dockedKind))
        closeDockedEditor();

    // La riga degli strumenti: acceso quello della traccia
    playsLabel.setVisible (onInstrumentPage);

    for (auto& button : instrumentButtons)
        button.setVisible (onInstrumentPage);

    if (onInstrumentPage && selected != nullptr)
    {
        playsLabel.setText ("Track \"" + selected->midi.name + "\" plays:", juce::dontSendNotification);

        for (size_t i = 0; i < instrumentButtons.size(); ++i)
            instrumentButtons[i].setToggleState (! noInstrument && (int) i == (int) selected->getInstrumentKind(), juce::dontSendNotification);
    }

    // Una traccia nuova senza strumento: la riga sopra e il vuoto sotto, con la scritta
    chooseLabel.setVisible (noInstrument && ! inWindow);

    // Un synth degli altri: niente pannello qui, il suo nome e la sua finestra
    const auto playsPlugin = onInstrumentPage && selected != nullptr && selected->plays (AudioEngine::InstrumentKind::plugin);

    if (playsPlugin)
    {
        const auto& host = selected->pluginInstrument;
        const auto& description = host.getDescription();
        pluginLabel.setText (host.isMissing()
                                 ? host.getName() + " is missing on this computer: the track is silent. Install it, scan in Settings > Plugins, "
                                   "then choose it again from Plugin."
                                 : host.getName() + "  (" + description.manufacturerName + ", " + description.pluginFormatName + ") plays this track.",
                             juce::dontSendNotification);
        pluginLabel.setColour (juce::Label::textColourId, host.isMissing() ? SolColours::accentLight : SolColours::text);
        openPluginButton.setEnabled (! host.isMissing());
        audioInButton.setButtonText (PluginWindow::audioInText (selected->pluginInstrument) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    }

    pluginLabel.setVisible (playsPlugin);
    openPluginButton.setVisible (playsPlugin);
    audioInButton.setVisible (playsPlugin && selected->pluginInstrument.hasAudioInput());

    if (onInstrumentPage && ! inWindow && ! noInstrument && dockedEditor == nullptr)
    {
        if (auto* track = engine.findTrack (trackId))
        {
            dockedEditor.reset (track->instrument().createEditorAndMakeActive());

            if (dockedEditor != nullptr)
            {
                dockedTrackId = trackId;
                dockedKind = track->getInstrumentKind();
                dockedHeight = dockedEditor->getHeight();
                editorViewport.setViewedComponent (dockedEditor.get(), false);
                editorViewport.setVisible (true);
            }
        }
    }

    inWindowLabel.setVisible (onInstrumentPage && inWindow);
    bringBackButton.setVisible (onInstrumentPage && inWindow);
    resized();
}

void DetailPanel::showPluginInstrumentMenu()
{
    const auto trackId = engine.getSelectedTrackId();
    const auto* track = std::as_const (engine).findTrack (trackId);

    if (track == nullptr || track->isAudio)
        return;

    juce::SharedResourcePointer<PluginLibrary> library;
    const auto* current = track->plays (AudioEngine::InstrumentKind::plugin) ? &track->pluginInstrument.getDescription() : nullptr;
    auto menu = library->instrumentMenu (current, [this, trackId] (const juce::PluginDescription& chosen)
    {
        if (onChoosePluginInstrument != nullptr)
            onChoosePluginInstrument (trackId, chosen);
    }, [this] { if (onFindPlugins != nullptr) onFindPlugins(); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&instrumentButtons.back()));
}

void DetailPanel::showAudioInMenu (juce::Component& target)
{
    auto* track = engine.findTrack (engine.getSelectedTrackId());

    if (track == nullptr || ! track->plays (AudioEngine::InstrumentKind::plugin))
        return;

    PluginWindow::audioInMenu (track->pluginInstrument, [safe = juce::Component::SafePointer<DetailPanel> (this)]
    {
        if (safe != nullptr)
            safe->refreshInstrument();
    }).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

void DetailPanel::mouseDown (const juce::MouseEvent& event)
{
    if (event.eventComponent == &pluginLabel && event.mods.isPopupMenu())
        showAudioInMenu (pluginLabel);
}

void DetailPanel::releaseSynth (int trackId)
{
    if (trackId == dockedTrackId)
        closeDockedEditor();
}

// Siamo noi il "programma ospite" del synth: chiudendo il pannello lo avvisiamo
void DetailPanel::closeDockedEditor()
{
    editorViewport.setViewedComponent (nullptr, false);
    editorViewport.setVisible (false);

    if (dockedEditor != nullptr)
    {
        dockedEditor->processor.editorBeingDeleted (dockedEditor.get());
        dockedEditor.reset();
    }

    dockedTrackId = -1;
}

void DetailPanel::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    g.setColour (SolColours::outline);
    g.drawHorizontalLine (tabBarHeight, 0.0f, (float) getWidth());
}

void DetailPanel::resized()
{
    auto area = getLocalBounds();

    auto tabBar = area.removeFromTop (tabBarHeight).reduced (2, 2);
    closeButton.setBounds (tabBar.removeFromRight (26));
    tabBar.removeFromRight (4);
    addReturnButton.setBounds (tabBar.removeFromRight (84));

    for (auto* tab : { &notesTab, &trackerTab, &sequencerTab, &instrumentTab, &effectsTab, &pluginsTab, &mixerTab, &referenceTab })
    {
        tab->setBounds (tabBar.removeFromLeft (tab == &referenceTab || tab == &sequencerTab ? 92 : 76));
        tabBar.removeFromLeft (2);
    }

    area.removeFromTop (1);
    pianoRoll.setBounds (area);
    audioEditor.setBounds (area);
    tracker.setBounds (area);
    mixer.setBounds (area);
    referenceView.setBounds (area);
    effectsView.setBounds (area);
    pluginsView.setBounds (area);
    sequencerView.setBounds (area);

    // La pagina Strumento: in cima la riga degli strumenti, sotto il pannello
    auto instrumentArea = area;
    auto bar = instrumentArea.removeFromTop (instrumentBarHeight).reduced (8, 3);

    playsLabel.setBounds (bar.removeFromLeft (std::min (260, bar.getWidth() / 2)));
    bar.removeFromLeft (8);

    for (auto& button : instrumentButtons)
    {
        button.setBounds (bar.removeFromLeft (104));
        bar.removeFromLeft (6);
    }

    auto pluginArea = instrumentArea.reduced (16, 12).removeFromTop (60);
    pluginLabel.setBounds (pluginArea.removeFromTop (26));
    pluginArea.removeFromTop (6);
    openPluginButton.setBounds (pluginArea.removeFromLeft (190).removeFromTop (28));
    pluginArea.removeFromLeft (8);
    audioInButton.setBounds (pluginArea.removeFromLeft (220).removeFromTop (28));

    // Un pannello che si allarga (il Sampler) prende tutto lo spazio, ma mai meno della sua misura:
    // se il pannello Dettaglio è più basso, si scorre. Gli altri restano della loro misura.
    editorViewport.setBounds (instrumentArea.reduced (8, 4));

    if (dockedEditor != nullptr)
    {
        const auto visible = editorViewport.getLocalBounds();
        const auto resizable = dockedEditor->isResizable();
        const auto height = resizable ? std::max (dockedHeight, visible.getHeight()) : dockedHeight;
        const auto scrollBar = height > visible.getHeight() ? editorViewport.getScrollBarThickness() : 0;
        dockedEditor->setSize (resizable ? std::max (600, visible.getWidth() - scrollBar)
                                         : dockedEditor->getWidth(),
                               height);
    }

    audioLabel.setBounds (area.withSizeKeepingCentre (std::min (area.getWidth(), 620), 60));

    chooseLabel.setBounds (instrumentArea.withSizeKeepingCentre (std::min (instrumentArea.getWidth(), 520), 60));

    auto message = instrumentArea.withSizeKeepingCentre (420, 60);
    inWindowLabel.setBounds (message.removeFromTop (26));
    bringBackButton.setBounds (message.removeFromTop (26).withSizeKeepingCentre (120, 24));
}
