#include "RenderPanel.h"
#include "FileDialogs.h"
#include "SolColours.h"

namespace
{
    constexpr auto formatKey = "exportFormat", rateKey = "exportRate", loopKey = "exportLoop", perTrackKey = "exportPerTrack", ditherKey = "exportDither";
    constexpr int labelWidth = 90, rowHeight = 26;

    constexpr std::array<OfflineRender::Format, 7> formats {
        OfflineRender::Format::wav16, OfflineRender::Format::wav24, OfflineRender::Format::wav32,
        OfflineRender::Format::flac16, OfflineRender::Format::flac24, OfflineRender::Format::ogg, OfflineRender::Format::mp3
    };

    constexpr std::array<int, 3> rates { 44100, 48000, 96000 };
}

RenderPanel::RenderPanel (AudioEngine& engineToUse, juce::ApplicationProperties* appSettings, const juce::String& panelTitle)
    : engine (engineToUse), settings (appSettings), title (panelTitle),
      progress (std::make_shared<OfflineRender::Progress>())
{
    message.setJustificationType (juce::Justification::centredLeft);
    message.setColour (juce::Label::textColourId, SolColours::textDim);
    addAndMakeVisible (message);

    cancelButton.onClick = [this]
    {
        if (running)
        {
            progress->cancelled.store (true);
            cancelButton.setEnabled (false);
            message.setText ("Cancelling...", juce::dontSendNotification);
        }
        else
        {
            close();
        }
    };
    addAndMakeVisible (cancelButton);

    openFolder.onClick = [this] { (written.isDirectory() ? written : written.getParentDirectory()).startAsProcess(); };
    addChildComponent (openFolder);
    setWantsKeyboardFocus (true);
}

RenderPanel::~RenderPanel()
{
    // Il thread usa il motore e la barra: la finestra si chiude solo quando ha finito (Annulla aspetta)
    jassert (! running);
}

void RenderPanel::place (juce::Component& near)
{
    FileDialogs::placeInside (*this, &near);

    if (getParentComponent() == nullptr) // finestra troppo piccola: a parte, sopra
    {
        addToDesktop (juce::ComponentPeer::windowIsTemporary);
        setCentrePosition (near.getTopLevelComponent()->getScreenBounds().getCentre());
    }

    setVisible (true);
    enterModalState (true, nullptr, true); // si elimina da sola quando si chiude
}

//==============================================================================
void RenderPanel::showBounce (juce::Component& near, AudioEngine& engine, const juce::String& title,
                              OfflineRender::Job job, std::function<void (juce::Result)> done)
{
    auto* panel = new RenderPanel (engine, nullptr, title);
    panel->onDone = std::move (done);
    panel->setSize (420, 130);
    panel->place (near);
    panel->start (std::move (job));
}

void RenderPanel::showExport (juce::Component& near, AudioEngine& engine, juce::ApplicationProperties& settings,
                              const juce::String& songName, const juce::File& folder)
{
    auto* panel = new RenderPanel (engine, &settings, "Export audio");
    panel->exporting = true;
    panel->songName = songName;
    panel->folder = folder;
    auto& p = *panel;
    auto* user = settings.getUserSettings();

    for (auto [label, text] : { std::pair { &p.nameLabel, "Name" }, std::pair { &p.whatLabel, "What" }, std::pair { &p.howLabel, "How" }, std::pair { &p.formatLabel, "Format" },
                                std::pair { &p.rateLabel, "Sample rate" }, std::pair { &p.whereLabel, "Where" } })
    {
        label->setText (text, juce::dontSendNotification);
        label->setColour (juce::Label::textColourId, SolColours::textDim);
        p.addAndMakeVisible (*label);
    }

    p.nameEditor.setText (songName.isNotEmpty() ? songName : juce::String ("Untitled"), false);
    p.nameEditor.setSelectAllWhenFocused (true);
    p.nameEditor.onReturnKey = [&p] { p.startExport(); };
    p.nameEditor.onTextChange = [&p] { p.replacing = juce::File(); p.message.setText ({}, juce::dontSendNotification); };
    p.addAndMakeVisible (p.nameEditor);
    p.extensionLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    p.addAndMakeVisible (p.extensionLabel);

    p.wholeSong.setRadioGroupId (1);
    p.loopOnly.setRadioGroupId (1);
    p.oneFile.setRadioGroupId (2);
    p.filePerTrack.setRadioGroupId (2);
    (user->getBoolValue (loopKey) ? p.loopOnly : p.wholeSong).setToggleState (true, juce::dontSendNotification);
    (user->getBoolValue (perTrackKey) ? p.filePerTrack : p.oneFile).setToggleState (true, juce::dontSendNotification);
    p.wholeSong.setTooltip ("From the start to the end of the last clip, with the tail (until the sound dies out)");
    p.loopOnly.setTooltip ("Only the loop bars, exact length: it repeats without clicks");
    p.oneFile.setTooltip ("The mixed song, with the Master");
    p.filePerTrack.setTooltip ("One file for each track you can hear, with its volume and pan (the stems): "
                               "to mix the song elsewhere. The return reverbs are not included.");

    for (auto* toggle : { &p.wholeSong, &p.loopOnly, &p.oneFile, &p.filePerTrack })
        p.addAndMakeVisible (*toggle);

    const auto canMakeMp3 = OfflineRender::lameProgram() != juce::File();

    for (size_t i = 0; i < formats.size(); ++i)
    {
        const auto missing = formats[i] == OfflineRender::Format::mp3 && ! canMakeMp3;
        p.formatBox.addItem (OfflineRender::formatName (formats[i]) + (missing ? " - the lame program is missing" : ""), (int) i + 1);
        p.formatBox.setItemEnabled ((int) i + 1, ! missing);
    }

    const auto savedFormat = juce::jlimit (0, (int) formats.size() - 1, user->getIntValue (formatKey, 1));
    p.formatBox.setSelectedItemIndex (p.formatBox.isItemEnabled (savedFormat + 1) ? savedFormat : 1, juce::dontSendNotification);
    p.formatBox.onChange = [&p] { p.showExtension(); };
    p.addAndMakeVisible (p.formatBox);

    p.ditherToggle.setToggleState (user->getBoolValue (ditherKey, true), juce::dontSendNotification);
    p.ditherToggle.setTooltip ("Dither: at 16 bit (WAV 16, FLAC 16, MP3) a tiny, even noise instead of cutting the extra bits, "
                               "so fades and reverb tails stay smooth. Keep it on. At 24 and 32 bit it is not needed");
    p.addAndMakeVisible (p.ditherToggle);

    for (auto* toggle : { &p.oneFile, &p.filePerTrack })
        toggle->onClick = [&p] { p.showExtension(); };

    p.rateBox.addItem ("Same as the interface (" + juce::String (engine.getSampleRate() / 1000.0, 1).replace (".0", "") + " kHz)", 1);

    for (size_t i = 0; i < rates.size(); ++i)
        p.rateBox.addItem (juce::String (rates[i] / 1000.0, 1).replace (".0", "") + " kHz", (int) i + 2);

    const auto savedRate = user->getIntValue (rateKey, 0);
    const auto rateIndex = std::find (rates.begin(), rates.end(), savedRate);
    p.rateBox.setSelectedId (rateIndex != rates.end() ? (int) (rateIndex - rates.begin()) + 2 : 1, juce::dontSendNotification);
    p.addAndMakeVisible (p.rateBox);

    p.folderLabel.setText (folder.getFullPathName(), juce::dontSendNotification);
    p.folderLabel.setMinimumHorizontalScale (0.6f);
    p.addAndMakeVisible (p.folderLabel);

    p.changeFolder.onClick = [&p]
    {
        p.chooser = FileDialogs::make ("Where to export", p.folder.isDirectory() ? p.folder : p.folder.getParentDirectory(), {}, &p);
        p.chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [safe = juce::Component::SafePointer<RenderPanel> (&p)] (const juce::FileChooser& chosen)
        {
            if (safe != nullptr && chosen.getResult() != juce::File())
            {
                safe->folder = chosen.getResult();
                safe->folderLabel.setText (safe->folder.getFullPathName(), juce::dontSendNotification);
            }
        });
    };
    p.addAndMakeVisible (p.changeFolder);

    p.goButton.onClick = [&p] { p.startExport(); };
    p.addAndMakeVisible (p.goButton);
    p.message.setText ({}, juce::dontSendNotification);
    p.showExtension();

    p.setSize (500, 330);
    p.place (near);
    p.nameEditor.grabKeyboardFocus();
}

void RenderPanel::showExtension()
{
    const auto format = formats[(size_t) juce::jlimit (0, (int) formats.size() - 1, formatBox.getSelectedItemIndex())];
    ditherToggle.setEnabled (OfflineRender::needsDither (format));
    extensionLabel.setText (oneFile.getToggleState() ? OfflineRender::extensionOf (format) : " - tracks (a folder)", juce::dontSendNotification);
    replacing = juce::File();
}

//==============================================================================
void RenderPanel::startExport()
{
    using namespace OfflineRender;
    auto* user = settings->getUserSettings();
    const auto format = formats[(size_t) juce::jlimit (0, (int) formats.size() - 1, formatBox.getSelectedItemIndex())];
    const auto rate = rateBox.getSelectedId() >= 2 ? rates[(size_t) rateBox.getSelectedId() - 2] : 0;

    user->setValue (formatKey, formatBox.getSelectedItemIndex());
    user->setValue (rateKey, rate);
    user->setValue (loopKey, loopOnly.getToggleState());
    user->setValue (perTrackKey, filePerTrack.getToggleState());
    user->setValue (ditherKey, ditherToggle.getToggleState());

    Job job;
    job.format = format;
    job.sampleRate = rate > 0 ? (double) rate : engine.getSampleRate();
    job.preFader = false;
    job.dither = ditherToggle.getToggleState();
    job.withTail = wholeSong.getToggleState();
    job.startBeat = loopOnly.getToggleState() ? engine.transport.getLoopStart() : 0.0;
    job.endBeat = loopOnly.getToggleState() ? engine.transport.getLoopEnd() : songEnd (engine);

    if (job.endBeat <= job.startBeat)
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("The song is empty: there is nothing to export.", juce::dontSendNotification);
        return;
    }

    const auto extension = extensionOf (format);
    auto name = nameEditor.getText().trim();

    for (auto known : { ".wav", ".flac", ".ogg", ".mp3" }) // se l'estensione l'hai scritta tu, non si raddoppia
        if (name.endsWithIgnoreCase (known))
            name = name.dropLastCharacters ((int) std::strlen (known)).trimEnd();

    name = juce::File::createLegalFileName (name);

    if (name.isEmpty())
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("Type a name for the file.", juce::dontSendNotification);
        nameEditor.grabKeyboardFocus();
        return;
    }

    written = oneFile.getToggleState() ? folder.getChildFile (name + extension) : folder.getChildFile (name + " - tracks");

    if (written.exists() && written != replacing)
    {
        replacing = written;
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("\"" + written.getFileName()
                             + "\" already exists: press Export again to replace it.",
                         juce::dontSendNotification);
        return;
    }

    if (oneFile.getToggleState())
    {
        job.outputs.push_back ({ written, -1 });
    }
    else
    {
        const auto anySolo = [this]
        {
            for (int t = 0; t < engine.getNumTracks(); ++t)
                if (engine.getTrack (t).channel.isSoloed())
                    return true;

            return false;
        }();

        for (int t = 0; t < engine.getNumTracks(); ++t)
        {
            auto& track = engine.getTrack (t);

            if (track.channel.isMuted() || (anySolo && ! track.channel.isSoloed()))
                continue; // non si sente: niente file

            const auto number = juce::String (t + 1).paddedLeft ('0', 2);
            job.outputs.push_back ({ written.getChildFile (juce::File::createLegalFileName (number + " " + track.midi.name) + extension),
                                     track.midi.getId() });
        }

        if (job.outputs.empty())
        {
            message.setColour (juce::Label::textColourId, SolColours::accentLight);
            message.setText ("No track can be heard (all muted?).", juce::dontSendNotification);
            return;
        }
    }

    for (auto* control : std::initializer_list<juce::Component*> { &nameEditor, &wholeSong, &loopOnly, &oneFile, &filePerTrack, &formatBox, &rateBox, &changeFolder, &goButton })
        control->setEnabled (false);

    start (std::move (job));
}

void RenderPanel::start (OfflineRender::Job job)
{
    running = true;
    message.setColour (juce::Label::textColourId, SolColours::textDim);
    message.setText (exporting ? "Exporting..." : "Converting...", juce::dontSendNotification);
    startTimerHz (20);

    juce::Thread::launch ([&engine = engine, job = std::move (job), progress = progress, safe = juce::Component::SafePointer<RenderPanel> (this)]
    {
        const auto result = OfflineRender::render (engine, job, *progress);

        juce::MessageManager::callAsync ([safe, result]
        {
            if (safe != nullptr)
                safe->finished (result);
        });
    });
}

void RenderPanel::finished (juce::Result result)
{
    running = false;
    stopTimer();
    repaint();

    if (! exporting)
    {
        if (onDone != nullptr)
            onDone (result);

        close();
        return;
    }

    cancelButton.setEnabled (true);
    cancelButton.setButtonText ("Close");
    goButton.setVisible (false);

    if (result.wasOk())
    {
        message.setColour (juce::Label::textColourId, SolColours::text);
        message.setText ("Done: " + written.getFileName(), juce::dontSendNotification);
        openFolder.setVisible (true);
    }
    else
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText (result.getErrorMessage(), juce::dontSendNotification);
    }
}

void RenderPanel::close()
{
    if (! running)
        exitModalState (0); // si elimina da sola
}

void RenderPanel::timerCallback()
{
    repaint();
}

//==============================================================================
void RenderPanel::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);
    g.setColour (SolColours::outline);
    g.drawRect (getLocalBounds(), 1);

    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (title, getLocalBounds().removeFromTop (34).reduced (14, 0), juce::Justification::centredLeft, true);

    // La barra: rossa man mano che va avanti
    const auto bar = getLocalBounds().reduced (14, 0).withHeight (8).withY (getHeight() - 74).toFloat();
    g.setColour (SolColours::outline);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (SolColours::accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress->done.load())), 3.0f);
}

void RenderPanel::resized()
{
    auto area = getLocalBounds().reduced (14, 0);
    area.removeFromTop (38);

    if (exporting)
    {
        const auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (4); return r; };

        auto nameRow = row();
        nameLabel.setBounds (nameRow.removeFromLeft (labelWidth));
        nameEditor.setBounds (nameRow.removeFromLeft (240));
        extensionLabel.setBounds (nameRow.withTrimmedLeft (4));

        auto what = row();
        whatLabel.setBounds (what.removeFromLeft (labelWidth));
        wholeSong.setBounds (what.removeFromLeft (150));
        loopOnly.setBounds (what);

        auto how = row();
        howLabel.setBounds (how.removeFromLeft (labelWidth));
        oneFile.setBounds (how.removeFromLeft (150));
        filePerTrack.setBounds (how);

        auto formatRow = row();
        formatLabel.setBounds (formatRow.removeFromLeft (labelWidth));
        formatBox.setBounds (formatRow.removeFromLeft (240));
        ditherToggle.setBounds (formatRow.withTrimmedLeft (10));

        auto rateRow = row();
        rateLabel.setBounds (rateRow.removeFromLeft (labelWidth));
        rateBox.setBounds (rateRow.removeFromLeft (240));

        auto where = row();
        whereLabel.setBounds (where.removeFromLeft (labelWidth));
        changeFolder.setBounds (where.removeFromRight (80));
        folderLabel.setBounds (where.withTrimmedRight (6));
    }

    auto bottom = getLocalBounds().reduced (14, 12).removeFromBottom (28);
    cancelButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (8);

    if (exporting)
    {
        goButton.setBounds (bottom.removeFromRight (90));
        openFolder.setBounds (bottom.removeFromRight (130));
    }

    message.setBounds (getLocalBounds().reduced (14, 0).withHeight (22).withY (getHeight() - 62));
}
