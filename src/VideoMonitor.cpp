#include "VideoMonitor.h"
#include "SolColours.h"

namespace
{
    constexpr int headerHeight = 28, footerHeight = 40;
    constexpr auto placeKey = "videoMonitorPlace", onTopKey = "videoMonitorOnTop";
    const juce::Colour glass { 0xff0b0c0f };

    juce::FontOptions mono (float size, bool bold = false)
    {
        return juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain);
    }
}

VideoMonitor::VideoMonitor (AudioEngine& engineToUse, std::function<double()> outputLatencySeconds)
    : engine (engineToUse), latency (std::move (outputLatencySeconds))
{
    for (auto* button : { &fitButton, &guidesButton, &topButton })
    {
        button->setWantsKeyboardFocus (false);
        button->setClickingTogglesState (button != &fitButton);
        button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
        addAndMakeVisible (*button);
    }

    fitButton.setTooltip ("Fit: the whole picture, with black bands. Fill: the screen full, the edges cut");
    fitButton.onClick = [this]
    {
        fill = ! fill;
        fitButton.setButtonText (fill ? "Fill" : "Fit");
        repaint();
    };
    guidesButton.setTooltip ("The safe areas: what stays visible on every screen (action) and where titles are safe");
    guidesButton.onClick = [this] { guides = guidesButton.getToggleState(); repaint(); };
    topButton.setTooltip ("Keep the monitor above the other windows");
    topButton.onClick = [this] { if (onTopChanged != nullptr) onTopChanged (topButton.getToggleState()); };

    frames.onLoaded = [this] { update(); };
    startTimerHz (60);
}

VideoMonitor::~VideoMonitor()
{
    stopTimer();
}

void VideoMonitor::setOnTop (bool shouldBeOnTop)
{
    topButton.setToggleState (shouldBeOnTop, juce::dontSendNotification);
}

void VideoMonitor::update()
{
    const auto& picture = engine.picture;

    // Un altro video: la cartella dei suoi fotogrammi (si calcola solo quando il file cambia)
    if (picture.file != shownFile)
    {
        shownFile = picture.file;
        folder = picture.isEmpty() ? juce::File() : Video::cacheFolderFor (picture.file);
        frames.setFolder (folder);
        image = {};
        imageFrame = -1;
        repaint();
    }

    // Dove siamo nel brano. Mentre suona, l'immagine va con quello che si sente: meno il ritardo della scheda
    auto seconds = engine.transport.secondsAt (std::max (0.0, engine.transport.getPositionInBeats()));

    if (engine.transport.isPlaying() && latency != nullptr)
        seconds = std::max (0.0, seconds - latency());

    std::array<Video::Layer, 3> now;
    const auto count = picture.layersAt (seconds, now);
    const auto wanted = count > 0 ? now[(size_t) count - 1].frame : -1;
    const auto moved = std::abs (seconds - songSeconds) > 1.0e-4;
    songSeconds = seconds;

    // Gli strati sotto (dissolvenze): i loro fotogrammi si chiedono anche loro
    auto layersChanged = count != layerCount;

    for (int i = 0; i < count; ++i)
    {
        layersChanged = layersChanged || now[(size_t) i].frame != layers[(size_t) i].frame
                        || std::abs (now[(size_t) i].opacity - layers[(size_t) i].opacity) > 0.004f;

        if (i < count - 1)
            frames.get (now[(size_t) i].frame);
    }

    layers = now;
    layerCount = count;

    if (layersChanged)
        repaint (screen);

    // Il fotogramma di adesso, e (mentre suona) i prossimi: chiesti al contrario, così arriva prima quello di adesso
    if (wanted >= 0)
    {
        if (engine.transport.isPlaying())
            for (int ahead = 6; ahead >= 1; --ahead)
                if (wanted + ahead < picture.info.frameCount())
                    frames.get (wanted + ahead);

        if (const auto loaded = frames.get (wanted); loaded.isValid() && wanted != imageFrame)
        {
            image = loaded;
            imageFrame = wanted;
            repaint();
        }
    }
    else if (imageFrame >= 0)
    {
        image = {};
        imageFrame = -1;
        repaint();
    }

    if (wanted != frame || moved)
    {
        frame = wanted;
        repaint (footer);
    }
}

juce::Rectangle<float> VideoMonitor::imageArea() const
{
    const auto area = screen.toFloat();
    const auto& info = engine.picture.info;

    if (info.width <= 0 || info.height <= 0)
        return area;

    const auto aspect = (float) info.width / (float) info.height;
    auto width = area.getWidth(), height = width / aspect;

    if ((height > area.getHeight()) != fill)
    {
        height = area.getHeight();
        width = height * aspect;
    }

    return area.withSizeKeepingCentre (width, height);
}

void VideoMonitor::paint (juce::Graphics& g)
{
    g.fillAll (glass);
    const auto& picture = engine.picture;

    // In alto: MONITOR e il nome
    g.setColour (SolColours::panel);
    g.fillRect (header);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("MONITOR", header.withTrimmedLeft (10).withWidth (70), juce::Justification::centredLeft, false);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (picture.file.getFileName(), header.withTrimmedLeft (80).withTrimmedRight (190), juce::Justification::centredLeft, true);

    // Lo schermo
    g.setColour (juce::Colours::black);
    g.fillRect (screen);

    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (screen);
        const auto area = imageArea();

        // Gli strati del montaggio sul nero, dal basso: dissolvenze dal nero, verso il nero e incrociate. Il pezzo solo
        // e pieno usa l'ultimo fotogramma arrivato (niente lampi neri mentre il prossimo si carica)
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        for (int i = 0; i < layerCount; ++i)
        {
            const auto& layer = layers[(size_t) i];
            auto shot = frames.get (layer.frame);

            if (! shot.isValid() && i == layerCount - 1 && layer.opacity > 0.99f)
                shot = image;

            if (! shot.isValid())
                continue;

            g.setOpacity (juce::jlimit (0.0f, 1.0f, layer.opacity));
            g.drawImage (shot, area, juce::RectanglePlacement::stretchToFit);
        }

        g.setOpacity (1.0f);

        if (layerCount == 0)
        {
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            const auto message = picture.isEmpty()           ? juce::String ("No video: File > Import video...")
                               : frame < 0 && songSeconds < picture.startSeconds ? juce::String ("The video starts at bar ")
                                                                                       + juce::String (engine.transport.beatAt (picture.startSeconds) / Transport::beatsPerBar + 1.0, 2)
                               : frame < 0 && songSeconds < picture.endSeconds() ? juce::String() // il nero fra due pezzi
                               : frame < 0                    ? juce::String ("The video is over")
                                                             : juce::String();
            g.drawText (message, screen, juce::Justification::centred, false);
        }

        // Le zone sicure: 90% (azione) e 80% (titoli), tratteggiate
        if (guides && ! picture.isEmpty())
        {
            const float dashes[] { 4.0f, 4.0f };

            for (auto [part, alpha] : { std::pair (0.9f, 0.35f), std::pair (0.8f, 0.22f) })
            {
                const auto safe = area.withSizeKeepingCentre (area.getWidth() * part, area.getHeight() * part);
                juce::Path outline;
                outline.addRectangle (safe);
                juce::Path dashed;
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
                g.setColour (juce::Colours::white.withAlpha (alpha));
                g.fillPath (dashed);
            }
        }
    }

    // In basso: il timecode grande del video (con un alone viola), il fotogramma, la battuta del brano
    g.setColour (SolColours::panel);
    g.fillRect (footer);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (footer.getY(), 0.0f, (float) getWidth());

    auto row = footer.reduced (12, 0);
    const auto videoSeconds = songSeconds - picture.startSeconds;
    const auto code = picture.isEmpty() || frame < 0 ? juce::String ("--:--:--:--") : Video::timecode (videoSeconds, picture.info.fps);
    const auto codeArea = row.removeFromLeft (168).toFloat();

    g.setFont (mono (21.0f, true));
    g.setColour (SolColours::violet.withAlpha (0.35f));

    for (auto [dx, dy] : { std::pair (-1.0f, 0.0f), std::pair (1.0f, 0.0f), std::pair (0.0f, -1.0f), std::pair (0.0f, 1.0f) })
        g.drawText (code, codeArea.translated (dx, dy), juce::Justification::centredLeft, false);

    g.setColour (juce::Colour (0xffe8e2ff));
    g.drawText (code, codeArea, juce::Justification::centredLeft, false);

    g.setFont (mono (11.0f));
    g.setColour (SolColours::textDim);
    g.drawText (frame >= 0 ? "F " + juce::String (frame) : juce::String(), row.removeFromLeft (80), juce::Justification::centredLeft, false);

    const auto beat = engine.transport.beatAt (songSeconds);
    const auto bar = (int) std::floor (beat / Transport::beatsPerBar) + 1;
    const auto beatInBar = (int) std::floor (std::fmod (beat, (double) Transport::beatsPerBar)) + 1;
    g.drawText ("BAR " + juce::String (bar) + "." + juce::String (beatInBar), row, juce::Justification::centredRight, false);
}

void VideoMonitor::resized()
{
    auto area = getLocalBounds();
    header = area.removeFromTop (headerHeight);
    footer = area.removeFromBottom (footerHeight);
    screen = area;

    auto buttons = header.reduced (6, 4);
    topButton.setBounds (buttons.removeFromRight (44));
    buttons.removeFromRight (4);
    guidesButton.setBounds (buttons.removeFromRight (60));
    buttons.removeFromRight (4);
    fitButton.setBounds (buttons.removeFromRight (44));
}

//==============================================================================

VideoMonitorWindow::VideoMonitorWindow (AudioEngine& engine, std::function<double()> outputLatencySeconds, juce::PropertiesFile* settingsToUse,
                                        juce::Component& placeNear)
    : juce::DocumentWindow ("Video monitor", SolColours::window, juce::DocumentWindow::closeButton),
      monitor (engine, std::move (outputLatencySeconds)), settings (settingsToUse)
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (320, 240, 4000, 3000);
    setContentNonOwned (&monitor, false);

    // Dov'era e com'era l'ultima volta; all'inizio accanto a Sol DAW, sopra le altre finestre
    const auto onTop = settings == nullptr || settings->getBoolValue (onTopKey, true);
    const auto place = settings != nullptr ? settings->getValue (placeKey) : juce::String();

    if (place.isNotEmpty())
        restoreWindowStateFromString (place);
    else
        centreAroundComponent (&placeNear, 560, 400);

    setAlwaysOnTop (onTop);
    monitor.setOnTop (onTop);
    monitor.onTopChanged = [this] (bool top)
    {
        setAlwaysOnTop (top);
        save();
    };

    setVisible (true);
}

VideoMonitorWindow::~VideoMonitorWindow()
{
    save();
    clearContentComponent();
}

void VideoMonitorWindow::save()
{
    if (settings == nullptr)
        return;

    settings->setValue (placeKey, getWindowStateAsString());
    settings->setValue (onTopKey, isAlwaysOnTop());
}

void VideoMonitorWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
