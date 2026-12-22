#include "PreviewBox.h"
#include "SolColours.h"

namespace
{
    constexpr auto autoPreviewKey = "libraryAutoPreview";
}

PreviewBox::PreviewBox (SamplePreview& player, juce::ApplicationProperties& appSettings)
    : preview (player), settings (appSettings)
{
    // I pulsanti non prendono il focus: la barra spaziatrice resta a Play/Stop
    playButton.setTooltip ("Listen to the sample (also: right-click in the Library, Listen)");
    playButton.onClick = [this] { if (preview.isPlaying()) stop(); else play(); };

    autoButton.setTooltip ("On: the sample plays as soon as you select it, also with the arrows");
    autoButton.setClickingTogglesState (true);
    autoButton.setColour (juce::TextButton::buttonOnColourId, SolColours::accentDark);
    autoButton.setColour (juce::TextButton::textColourOnId, SolColours::accentLight);
    autoButton.setToggleState (true, juce::dontSendNotification);
    autoButton.onClick = [this]
    {
        settings.getUserSettings()->setValue (autoPreviewKey, autoButton.getToggleState());
        settings.saveIfNeeded();
    };

    for (auto* button : { &playButton, &autoButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    startTimerHz (30);
}

PreviewBox::~PreviewBox()
{
    stopTimer();
    preview.stop();
}

void PreviewBox::loadSettings()
{
    autoButton.setToggleState (settings.getUserSettings()->getBoolValue (autoPreviewKey, true), juce::dontSendNotification);
}

void PreviewBox::showFile (const juce::File& newFile, bool allowAutoPlay)
{
    const auto autoPlay = allowAutoPlay && autoButton.getToggleState();

    if (newFile == file)
    {
        if (autoPlay)
            play();

        return;
    }

    preview.stop();
    file = newFile;
    sample = nullptr;
    message = "Reading...";
    playWhenLoaded = autoPlay;
    loader.request (file);
    repaint();
}

void PreviewBox::play()
{
    if (sample != nullptr)
        preview.play (sample);
    else if (file != juce::File())
        playWhenLoaded = true;

    updatePlayButton();
}

void PreviewBox::stop()
{
    playWhenLoaded = false;
    preview.stop();
    updatePlayButton();
}

void PreviewBox::timerCallback()
{
    juce::File loadedFile;
    std::shared_ptr<const AudioSample> loaded;
    juce::String error;

    if (loader.takeResult (loadedFile, loaded, error) && loadedFile == file)
    {
        sample = std::move (loaded);
        message = sample != nullptr ? juce::String() : error;

        if (sample != nullptr && playWhenLoaded)
            preview.play (sample);

        playWhenLoaded = false;
        repaint();
    }

    const auto playing = preview.isPlaying();

    if (playing || playing != wasPlaying)
    {
        wasPlaying = playing;
        updatePlayButton();
        repaint (waveArea);
    }
}

void PreviewBox::updatePlayButton()
{
    playButton.setToggleState (preview.isPlaying() || playWhenLoaded, juce::dontSendNotification);
    repaint (playButton.getBounds());
}

void PreviewBox::mouseDown (const juce::MouseEvent& event)
{
    // Clic sulla forma d'onda: suona da quel punto
    if (sample != nullptr && waveArea.contains (event.getPosition()))
    {
        preview.play (sample, (event.position.x - (float) waveArea.getX()) / (float) waveArea.getWidth());
        updatePlayButton();
    }
}

void PreviewBox::paint (juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat().reduced (4.0f, 3.0f);
    g.setColour (SolColours::raised);
    g.fillRect (box);
    g.setColour (SolColours::outline);
    g.drawRect (box, 1.0f);

    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (file.getFileName(), nameArea, juce::Justification::centredLeft, true);

    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (11.5f));
    const auto info = sample == nullptr ? message
                    : sample->shortened ? sample->describe() + " (only the first 10 min)" : sample->describe();
    g.drawText (info, infoArea, juce::Justification::centredLeft, true);

    const auto wave = waveArea.toFloat();
    g.setColour (SolColours::panel);
    g.fillRect (wave);

    if (sample == nullptr || wave.getWidth() < 2.0f)
        return;

    // Una colonna per pixel, presa dalle punte già calcolate
    const auto& peaks = sample->peaks;
    const auto middle = wave.getCentreY(), half = wave.getHeight() * 0.5f - 1.0f;
    g.setColour (juce::Colour (0xff9aa0aa));

    for (int x = 0; x < waveArea.getWidth(); ++x)
    {
        const auto from = (size_t) (x * (int) peaks.size() / waveArea.getWidth());
        const auto to = std::max (from + 1, (size_t) ((x + 1) * (int) peaks.size() / waveArea.getWidth()));
        auto low = 0.0f, high = 0.0f;

        for (auto i = from; i < std::min (to, peaks.size()); ++i)
        {
            low = std::min (low, peaks[i].first);
            high = std::max (high, peaks[i].second);
        }

        g.fillRect (wave.getX() + (float) x, middle - high * half, 1.0f, std::max (1.0f, (high - low) * half));
    }

    if (preview.isPlaying())
    {
        g.setColour (SolColours::playhead);
        g.fillRect (wave.getX() + (float) preview.getPosition() * wave.getWidth() - 0.75f, wave.getY(), 1.5f, wave.getHeight());
    }
}

void PreviewBox::paintOverChildren (juce::Graphics& g)
{
    // Il simbolo sul pulsante: triangolo per ascoltare, quadrato per fermare
    const auto icon = playButton.getBounds().toFloat().withSizeKeepingCentre (9.0f, 10.0f);
    g.setColour (playButton.getToggleState() ? juce::Colours::white : SolColours::text);

    if (playButton.getToggleState())
    {
        g.fillRect (icon.reduced (0.5f, 1.0f));
    }
    else
    {
        juce::Path triangle;
        triangle.addTriangle (icon.getX(), icon.getY(), icon.getX(), icon.getBottom(), icon.getRight(), icon.getCentreY());
        g.fillPath (triangle);
    }
}

void PreviewBox::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    nameArea = area.removeFromTop (16);
    infoArea = area.removeFromTop (14);
    area.removeFromTop (4);

    auto buttons = area.removeFromBottom (22);
    area.removeFromBottom (5);
    waveArea = area;

    playButton.setBounds (buttons.removeFromLeft (28));
    buttons.removeFromLeft (5);
    autoButton.setBounds (buttons);
}
