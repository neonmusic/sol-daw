#include "VideoExport.h"
#include "FileDialogs.h"
#include "OfflineRender.h"
#include "SolColours.h"
#include "Video.h"
#include <thread>

namespace VideoExport
{
    juce::Range<double> beatsOf (const AudioEngine& engine)
    {
        const auto& picture = engine.picture;
        return { engine.transport.beatAt (picture.startSeconds), engine.transport.beatAt (picture.endSeconds()) };
    }

    std::vector<int> muteGuides (AudioEngine& engine)
    {
        std::vector<int> muted;

        for (int i = 0; i < engine.getNumTracks(); ++i)
        {
            auto& track = engine.getTrack (i);

            if (! track.isAudio || track.channel.isMuted())
                continue;

            const auto clips = track.midi.getClips();

            if (std::any_of (clips.begin(), clips.end(), [] (const Clip& c) { return c.name == Video::guideClipName; }))
            {
                track.channel.setMuted (true);
                muted.push_back (track.midi.getId());
            }
        }

        return muted;
    }

    void unmute (AudioEngine& engine, const std::vector<int>& trackIds)
    {
        for (auto id : trackIds)
            if (auto* track = engine.findTrack (id))
                track->channel.setMuted (false);
    }

    juce::Result run (AudioEngine& engine, const Settings& settings, Progress& progress)
    {
        const auto& picture = engine.picture;
        const auto ffmpeg = Video::findProgram ("ffmpeg");

        if (picture.isEmpty() || ! picture.file.existsAsFile())
            return juce::Result::fail ("The video file isn't there any more.");

        if (! ffmpeg.existsAsFile())
            return juce::Result::fail ("FFmpeg is not installed.");

        // 1. Il mix in un WAV a parte (24 bit, 48 kHz), dall'inizio del brano: così le note tenute da prima e le code
        // dei riverberi ci sono già quando comincia il video (FFmpeg poi ne prende solo il pezzo del video). I primi
        // quattro quinti della barra
        const auto mix = Video::cacheFolderFor (picture.file).getChildFile ("mix-for-export.wav");
        mix.getParentDirectory().createDirectory();

        OfflineRender::Job job;
        const auto range = beatsOf (engine);
        job.startBeat = 0.0;
        job.endBeat = range.getEnd();
        job.sampleRate = 48000.0;
        job.format = OfflineRender::Format::wav24;
        job.withTail = false;
        job.outputs.push_back ({ mix, -1 });

        OfflineRender::Progress rendering;
        std::atomic<bool> finished { false };

        // La barra della prima parte segue quella del motore
        std::thread watcher ([&rendering, &progress, &finished]
        {
            while (! finished.load())
            {
                progress.done.store (0.8f * rendering.done.load());

                if (progress.cancelled.load())
                    rendering.cancelled.store (true);

                juce::Thread::sleep (30);
            }
        });

        const auto rendered = OfflineRender::render (engine, job, rendering);
        finished.store (true);
        watcher.join();

        if (rendered.failed() || progress.cancelled.load())
        {
            mix.deleteFile();
            return progress.cancelled.load() ? juce::Result::fail ("Cancelled.") : rendered;
        }

        // 2. FFmpeg: il video com'è (o, con il montaggio, ricomposto), il mix come audio
        juce::String errors;
        const auto total = picture.endSeconds() - picture.startSeconds;
        const auto arguments = picture.isEdited()
                                   ? Video::editArguments (ffmpeg, picture, mix, settings.output, settings.uncompressedAudio, Video::hasEncoder ("libx264"),
                                                          settings.smoothSlowMotion)
                                   : Video::muxArguments (ffmpeg, picture.file, mix, settings.output, settings.uncompressedAudio,
                                                          picture.info.durationSeconds, picture.startSeconds);
        const auto ok = Video::runFFmpeg (arguments, total,
                                          [&progress] (float part) { progress.done.store (0.8f + 0.2f * part); },
                                          [&progress] { return progress.cancelled.load(); }, &errors);
        mix.deleteFile();

        if (! ok)
        {
            settings.output.deleteFile(); // niente file a metà
            return juce::Result::fail (progress.cancelled.load() ? juce::String ("Cancelled.")
                                                                 : "FFmpeg couldn't write the video" + (errors.isNotEmpty() ? ": " + errors : juce::String (".")));
        }

        progress.done.store (1.0f);
        return juce::Result::ok();
    }
}

//==============================================================================

namespace
{
    // La scelta sulla guida ha un nome nuovo: prima era spuntata all'inizio e Franco perdeva l'audio originale
    constexpr auto pcmKey = "videoExportPcm", guideKey = "videoExportLeaveOutGuideAsked";
    constexpr int labelWidth = 90, rowHeight = 26;
}

VideoExportPanel::VideoExportPanel (AudioEngine& engineToUse, juce::ApplicationProperties& appSettings)
    : engine (engineToUse), settings (appSettings)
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

    openFolder.onClick = [this] { written.getParentDirectory().startAsProcess(); };
    addChildComponent (openFolder);
    setWantsKeyboardFocus (true);
}

VideoExportPanel::~VideoExportPanel()
{
    jassert (! running); // il thread usa il motore: si chiude solo quando ha finito
}

void VideoExportPanel::show (juce::Component& near, AudioEngine& engine, juce::ApplicationProperties& settings,
                             const juce::String& songName, const juce::File& folder)
{
    auto* panel = new VideoExportPanel (engine, settings);
    auto& p = *panel;
    auto* user = settings.getUserSettings();
    const auto& picture = engine.picture;
    p.folder = folder;

    for (auto [label, text] : { std::pair { &p.nameLabel, "Name" }, std::pair { &p.audioLabel, "Audio" }, std::pair { &p.guideLabel, "Guide" },
                                std::pair { &p.whereLabel, "Where" } })
    {
        label->setText (text, juce::dontSendNotification);
        label->setColour (juce::Label::textColourId, SolColours::textDim);
        p.addAndMakeVisible (*label);
    }

    // Quale video, quanto dura, da che battuta: si sa subito cosa si esporta
    const auto range = VideoExport::beatsOf (engine);
    p.videoLabel.setText (picture.file.getFileName() + "  -  " + Video::timecode (picture.endSeconds() - picture.startSeconds, picture.info.fps)
                              + ", bars " + juce::String (range.getStart() / Transport::beatsPerBar + 1.0, 1) + " to "
                              + juce::String (range.getEnd() / Transport::beatsPerBar + 1.0, 1)
                              + (picture.isEdited() ? ". With your edit: the picture is rebuilt (H.264, high quality)." : ". The picture is copied as it is."),
                          juce::dontSendNotification);
    p.videoLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    p.videoLabel.setMinimumHorizontalScale (0.7f);
    p.addAndMakeVisible (p.videoLabel);

    p.nameEditor.setText ((songName.isNotEmpty() ? songName : juce::String ("Untitled")) + " - " + picture.file.getFileNameWithoutExtension(), false);
    p.nameEditor.setSelectAllWhenFocused (true);
    p.nameEditor.onReturnKey = [&p] { p.startExport(); };
    p.nameEditor.onTextChange = [&p] { p.replacing = juce::File(); p.message.setText ({}, juce::dontSendNotification); };
    p.addAndMakeVisible (p.nameEditor);
    p.extensionLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    p.addAndMakeVisible (p.extensionLabel);

    p.aac.setRadioGroupId (1);
    p.pcm.setRadioGroupId (1);
    (user->getBoolValue (pcmKey) ? p.pcm : p.aac).setToggleState (true, juce::dontSendNotification);
    p.aac.setTooltip ("Compressed audio, very good quality: the video plays everywhere (phones, YouTube, social networks)");
    p.pcm.setTooltip ("The audio exactly as Sol DAW makes it, not compressed: for a video editor or a mastering studio. Bigger file");
    p.pcm.setButtonText (juce::String ("Uncompressed (PCM, ") + Video::exportExtension (picture.file, true, picture.isEdited()) + ")");

    for (auto* toggle : { &p.aac, &p.pcm })
    {
        toggle->onClick = [&p] { p.showExtension(); };
        p.addAndMakeVisible (*toggle);
    }

    // Si esporta quello che si sente: la guida c'è se la sua traccia è accesa; la si toglie solo spuntando qui
    p.leaveOutGuide.setToggleState (user->getBoolValue (guideKey, false), juce::dontSendNotification);
    p.leaveOutGuide.setTooltip ("Ticked: the guide track (Picture audio) is muted while exporting, in the video there is only your music. "
                                "Not ticked: the video has what you hear, the original audio too (if its track is on)");
    p.addAndMakeVisible (p.leaveOutGuide);

    // Un pezzo rallentato: i fotogrammi si ripetono (a scatti), o FFmpeg inventa quelli in mezzo
    for (const auto& piece : picture.pieces)
        p.hasSlowMotion = p.hasSlowMotion || piece.speed < 1.0 - 1.0e-6;

    p.slowLabel.setText ("Slow motion", juce::dontSendNotification);
    p.slowLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    p.smooth.setTooltip ("Not ticked: in the slowed pieces every frame is shown longer (fast, can look a bit jerky). "
                         "Ticked: FFmpeg invents the frames in between, the movement is smooth, but the export takes much longer");
    p.addChildComponent (p.slowLabel);
    p.addChildComponent (p.smooth);
    p.slowLabel.setVisible (p.hasSlowMotion);
    p.smooth.setVisible (p.hasSlowMotion);

    p.folderLabel.setText (folder.getFullPathName(), juce::dontSendNotification);
    p.folderLabel.setMinimumHorizontalScale (0.6f);
    p.addAndMakeVisible (p.folderLabel);

    p.changeFolder.onClick = [&p]
    {
        p.chooser = FileDialogs::make ("Where to export", p.folder.isDirectory() ? p.folder : p.folder.getParentDirectory(), {}, &p);
        p.chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [safe = juce::Component::SafePointer<VideoExportPanel> (&p)] (const juce::FileChooser& chosen)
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
    p.showExtension();

    p.setSize (540, p.hasSlowMotion ? 330 : 300);
    FileDialogs::placeInside (p, &near);

    if (p.getParentComponent() == nullptr) // finestra troppo piccola: a parte, sopra
    {
        p.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        p.setCentrePosition (near.getTopLevelComponent()->getScreenBounds().getCentre());
    }

    p.setVisible (true);
    p.enterModalState (true, nullptr, true); // si elimina da sola quando si chiude
    p.nameEditor.grabKeyboardFocus();
}

void VideoExportPanel::showExtension()
{
    extensionLabel.setText (Video::exportExtension (engine.picture.file, pcm.getToggleState(), engine.picture.isEdited()), juce::dontSendNotification);
    replacing = juce::File();
}

void VideoExportPanel::startExport()
{
    auto* user = settings.getUserSettings();
    user->setValue (pcmKey, pcm.getToggleState());
    user->setValue (guideKey, leaveOutGuide.getToggleState());

    const auto extension = Video::exportExtension (engine.picture.file, pcm.getToggleState(), engine.picture.isEdited());
    auto name = nameEditor.getText().trim();

    if (name.endsWithIgnoreCase (extension)) // se l'estensione l'hai scritta tu, non si raddoppia
        name = name.dropLastCharacters (extension.length()).trimEnd();

    name = juce::File::createLegalFileName (name);

    if (name.isEmpty())
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("Type a name for the file.", juce::dontSendNotification);
        nameEditor.grabKeyboardFocus();
        return;
    }

    if (! folder.createDirectory().wasOk())
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("I can't write to " + folder.getFullPathName(), juce::dontSendNotification);
        return;
    }

    written = folder.getChildFile (name + extension);

    if (written == engine.picture.file)
    {
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("That is the original video: choose another name.", juce::dontSendNotification);
        return;
    }

    if (written.exists() && written != replacing)
    {
        replacing = written;
        message.setColour (juce::Label::textColourId, SolColours::accentLight);
        message.setText ("\"" + written.getFileName() + "\" already exists: press Export again to replace it.", juce::dontSendNotification);
        return;
    }

    for (auto* control : std::initializer_list<juce::Component*> { &nameEditor, &aac, &pcm, &leaveOutGuide, &smooth, &changeFolder, &goButton })
        control->setEnabled (false);

    if (leaveOutGuide.getToggleState())
        mutedGuides = VideoExport::muteGuides (engine);

    VideoExport::Settings chosen;
    chosen.output = written;
    chosen.uncompressedAudio = pcm.getToggleState();
    chosen.leaveOutGuide = leaveOutGuide.getToggleState();
    chosen.smoothSlowMotion = hasSlowMotion && smooth.getToggleState();

    running = true;
    message.setColour (juce::Label::textColourId, SolColours::textDim);
    message.setText ("Exporting...", juce::dontSendNotification);
    startTimerHz (20);

    juce::Thread::launch ([&engine = engine, chosen, progress = progress, safe = juce::Component::SafePointer<VideoExportPanel> (this)]
    {
        const auto result = VideoExport::run (engine, chosen, *progress);

        juce::MessageManager::callAsync ([safe, result]
        {
            if (safe != nullptr)
                safe->finished (result);
        });
    });
}

void VideoExportPanel::finished (juce::Result result)
{
    running = false;
    stopTimer();
    VideoExport::unmute (engine, mutedGuides);
    mutedGuides.clear();
    repaint();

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

void VideoExportPanel::close()
{
    if (! running)
        exitModalState (0); // si elimina da sola
}

void VideoExportPanel::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);
    g.setColour (SolColours::outline);
    g.drawRect (getLocalBounds(), 1);

    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText ("Export video with the mix", getLocalBounds().removeFromTop (34).reduced (14, 0), juce::Justification::centredLeft, true);

    // La barra, viola come la traccia video
    const auto bar = getLocalBounds().reduced (14, 0).withHeight (8).withY (getHeight() - 74).toFloat();
    g.setColour (SolColours::outline);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (SolColours::violet);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress->done.load())), 3.0f);
}

void VideoExportPanel::resized()
{
    auto area = getLocalBounds().reduced (14, 0);
    area.removeFromTop (34);
    videoLabel.setBounds (area.removeFromTop (20));
    area.removeFromTop (6);

    const auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (4); return r; };

    auto nameRow = row();
    nameLabel.setBounds (nameRow.removeFromLeft (labelWidth));
    nameEditor.setBounds (nameRow.removeFromLeft (300));
    extensionLabel.setBounds (nameRow.withTrimmedLeft (4));

    auto audioRow = row();
    audioLabel.setBounds (audioRow.removeFromLeft (labelWidth));
    aac.setBounds (audioRow.removeFromLeft (200));
    pcm.setBounds (audioRow);

    auto guideRow = row();
    guideLabel.setBounds (guideRow.removeFromLeft (labelWidth));
    leaveOutGuide.setBounds (guideRow);

    if (hasSlowMotion)
    {
        auto slowRow = row();
        slowLabel.setBounds (slowRow.removeFromLeft (labelWidth));
        smooth.setBounds (slowRow);
    }

    auto where = row();
    whereLabel.setBounds (where.removeFromLeft (labelWidth));
    changeFolder.setBounds (where.removeFromRight (80));
    folderLabel.setBounds (where.withTrimmedRight (6));

    auto bottom = getLocalBounds().reduced (14, 12).removeFromBottom (28);
    cancelButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (8);
    goButton.setBounds (bottom.removeFromRight (90));
    openFolder.setBounds (bottom.removeFromRight (130));

    message.setBounds (getLocalBounds().reduced (14, 0).withHeight (22).withY (getHeight() - 62));
}
