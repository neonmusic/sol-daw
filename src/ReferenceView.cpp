#include "ReferenceView.h"
#include "FileDialogs.h"
#include "LibraryPanel.h"
#include "ProjectFile.h"
#include "SolColours.h"
#include "WaveformDrawing.h"

namespace
{
    constexpr int maxMixSteps = 300; // 30 secondi del tuo pezzo
    const juce::Colour pink { 0xffff9a9e };

    juce::String withComma (double value)
    {
        return juce::String (value, 1);
    }

    juce::String minutesAndSeconds (double seconds)
    {
        const auto total = (int) std::round (seconds);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }
}

ReferenceView::ReferenceView (AudioEngine& engineToUse) : engine (engineToUse)
{
    chooseButton.setTooltip ("Choose the reference song (wav, mp3, flac, ogg, aiff)");
    chooseButton.onClick = [this] { chooseFile(); };
    clearButton.setTooltip (juce::String ("Remove the reference from the song (the file stays where it is)"));
    clearButton.onClick = [this] { clear(); };

    for (auto* button : { &chooseButton, &clearButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    startTimerHz (30);
}

ReferenceView::~ReferenceView()
{
    stopTimer();

    if (measure != nullptr)
        measure->cancelled.store (true);
}

void ReferenceView::useFile (const juce::File& file)
{
    engine.reference.setFile (file);
    engine.reference.setStartSeconds (0.0);
    timerCallback();
}

void ReferenceView::chooseFile()
{
    const auto current = engine.reference.getFile();
    const auto folder = current.getParentDirectory().isDirectory() ? current.getParentDirectory()
                                                                   : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = FileDialogs::make ("Choose the reference song", folder, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safeThis = juce::Component::SafePointer<ReferenceView> (this)] (const juce::FileChooser& fileChooser)
    {
        if (safeThis != nullptr && fileChooser.getResult().existsAsFile())
            safeThis->useFile (fileChooser.getResult());
    });
}

void ReferenceView::clear()
{
    engine.reference.setListening (false);
    engine.reference.setFile ({});
    timerCallback();
}

SolBridge::Listening ReferenceView::listening() const
{
    SolBridge::Listening result;

    if (engine.reference.getFile() != juce::File())
        result.referenceName = engine.reference.getFile().getFileName();

    result.reference = referenceMeasures;
    result.referenceLufs = referenceLufs;
    result.mix = mixBalance;
    result.mixLufs = mixLufs;
    return result;
}

bool ReferenceView::isFileMissing() const
{
    const auto file = engine.reference.getFile();
    return file != juce::File() && ! file.existsAsFile();
}

//==============================================================================

void ReferenceView::timerCallback()
{
    // Il file che il brano vuole è cambiato (scelto qui, tolto, o un altro brano aperto)
    if (const auto wanted = engine.reference.getFile(); wanted != requested)
    {
        requested = wanted;
        loadError.clear();
        referenceLufs.reset();
        referenceMeasures.reset();
        mixLufs.reset();
        mixSteps.clear();
        mixFrames.clear();
        mixBalance = {};

        if (measure != nullptr)
            measure->cancelled.store (true);

        measure.reset();

        if (const auto sample = engine.reference.getSample(); sample != nullptr && sample->file == wanted)
        {
            startMeasuring (sample);
        }
        else
        {
            engine.reference.setSample (nullptr);

            if (wanted.existsAsFile())
                loader.request (wanted);
            else
                loader.cancel();
        }

        resized(); // con o senza riferimento i pulsanti cambiano posto
        repaint();
    }

    juce::File loadedFile;
    std::shared_ptr<const AudioSample> loaded;
    juce::String error;

    if (loader.takeResult (loadedFile, loaded, error) && loadedFile == requested)
    {
        if (loaded != nullptr)
        {
            engine.reference.setSample (loaded);
            startMeasuring (loaded);
        }
        else
        {
            loadError = error;
        }

        repaint();
    }

    if (measure != nullptr && measure->done.load())
    {
        referenceLufs = measure->lufs;
        referenceMeasures = measure->measures;
        measure.reset();
        repaint();
    }

    // Il tuo pezzo mentre suona: si tengono gli ultimi 30 secondi
    std::vector<double> steps;
    engine.mixLoudness.takeSteps (steps);
    mixSteps.insert (mixSteps.end(), steps.begin(), steps.end());

    while ((int) mixSteps.size() > maxMixSteps)
        mixSteps.pop_front();

    ++ticks;

    if (! steps.empty() && ticks % 10 == 0)
    {
        // Il silenzio non ha misura: resta quella di prima
        if (const auto measured = Loudness::integrated ({ mixSteps.begin(), mixSteps.end() }); measured.has_value())
        {
            if (! mixLufs.has_value() || std::abs (*mixLufs - *measured) >= 0.05)
                repaint (infoArea);

            mixLufs = measured;
        }
    }

    readMix();

    if (ticks % 30 == 0)
        updateMixKey();

    const auto gain = referenceLufs.has_value() && mixLufs.has_value() ? juce::jlimit (-30.0, 12.0, *mixLufs - *referenceLufs) : 0.0;
    engine.reference.setGainDecibels ((float) gain);

    if (isShowing())
    {
        const auto position = engine.reference.getPositionSeconds();

        if (std::abs (position - shownPosition) > 0.01)
        {
            shownPosition = position;
            repaint (waveArea);
        }
    }
}

void ReferenceView::startMeasuring (std::shared_ptr<const AudioSample> sample)
{
    auto job = std::make_shared<Measure>();
    job->file = sample->file;
    measure = job;

    juce::Thread::launch ([job, sample]
    {
        const auto cancelled = [job] { return job->cancelled.load(); };
        job->lufs = Loudness::integrated (Loudness::stepsOf (sample->audio, sample->sampleRate, cancelled));
        job->measures = Analysis::measureReference (sample->audio, sample->sampleRate, cancelled);
        job->done.store (true);
    });
}

juce::String ReferenceView::volumeText() const
{
    if (engine.reference.getSample() == nullptr)
        return {};

    if (! referenceLufs.has_value())
        return measure != nullptr ? juce::String ("Measuring the reference loudness...") : juce::String ("The reference seems silent");

    if (! mixLufs.has_value())
        return juce::String::fromUTF8 ("The loudness gets matched when your song plays: press Play  \xc2\xb7  reference ")
             + withComma (*referenceLufs) + " LUFS";

    const auto difference = juce::jlimit (-30.0, 12.0, *mixLufs - *referenceLufs);
    const auto numbers = "  (reference " + withComma (*referenceLufs) + " LUFS, your song " + withComma (*mixLufs) + " LUFS)";

    if (std::abs (difference) < 0.5)
        return juce::String ("Loudness matched: the reference is already as loud as your song") + numbers;

    return "Loudness matched: reference " + juce::String (difference < 0.0 ? "lowered" : "raised") + " by "
         + withComma (std::abs (difference)) + " dB" + numbers;
}

//==============================================================================

void ReferenceView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    const auto file = engine.reference.getFile();
    const auto sample = engine.reference.getSample();

    // Nessun riferimento: si spiega come metterlo
    if (file == juce::File())
    {
        const auto box = getLocalBounds().reduced (16, 12).toFloat();
        g.setColour (dropping ? SolColours::accent : SolColours::outline);
        g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, dropping ? 2.0f : 1.0f);

        auto text = box.withSizeKeepingCentre (std::min (box.getWidth() - 20.0f, 620.0f), 84.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText ("No reference track", text.removeFromTop (24.0f), juce::Justification::centred);
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText ("Drag a song you like here from the Library (wav, mp3, flac, ogg, aiff), or press Choose...\n"
                          "Then with A/B at the top (or Ctrl+R) you hear it instead of your song, at the same loudness.",
                          text.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    // Il nome e la durata
    auto header = headerArea;
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    const auto name = file.getFileName();
    const auto nameWidth = std::min (header.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)), name) + 12);
    g.drawText (name, header.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);

    juce::String detail;
    auto detailColour = SolColours::textDim;

    if (sample != nullptr)
    {
        detail = minutesAndSeconds (sample->lengthInSeconds()) + (sample->shortened ? " (only the first 10 minutes)" : "");
    }
    else if (! file.existsAsFile())
    {
        detail = "File not found: " + file.getFullPathName();
        detailColour = SolColours::accentLight;
    }
    else if (loadError.isNotEmpty())
    {
        detail = "I can't read it: " + loadError;
        detailColour = SolColours::accentLight;
    }
    else
    {
        detail = "Reading...";
    }

    g.setColour (detailColour);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (detail, header, juce::Justification::centredLeft, true);

    // La forma d'onda, con il punto della battuta 1 e la linea che suona
    const auto wave = waveArea.toFloat();
    g.setColour (SolColours::raised);
    g.fillRect (wave);
    g.setColour (dropping ? SolColours::accent : SolColours::outline);
    g.drawRect (wave, dropping ? 2.0f : 1.0f);

    if (sample != nullptr && sample->lengthInSeconds() > 0.0)
    {
        const auto length = sample->lengthInSeconds();
        const auto start = (float) juce::jlimit (0.0, 1.0, engine.reference.getStartSeconds() / length);
        WaveformDrawing::paintWave (g, *sample, wave.reduced (1.0f), 0.0, 1.0, start, 1.0f);

        const auto startX = wave.getX() + 1.0f + start * (wave.getWidth() - 2.0f);
        g.setColour (SolColours::accent);
        g.fillRect (startX - 1.0f, wave.getY(), 2.0f, wave.getHeight());
        g.setColour (pink);
        g.setFont (juce::FontOptions (11.0f));
        const auto label = juce::String ("bar 1 (") + minutesAndSeconds (engine.reference.getStartSeconds()) + ")";
        const auto labelLeft = startX + 110.0f < wave.getRight() ? startX + 4.0f : startX - 114.0f;
        g.drawText (label, juce::Rectangle<float> (labelLeft, wave.getY() + 2.0f, 110.0f, 14.0f),
                    labelLeft > startX ? juce::Justification::centredLeft : juce::Justification::centredRight);

        if (const auto position = engine.reference.getPositionSeconds(); position >= 0.0)
        {
            g.setColour (SolColours::playhead);
            g.fillRect (wave.getX() + 1.0f + (float) (position / length) * (wave.getWidth() - 2.0f), wave.getY(), 1.5f, wave.getHeight());
        }
    }

    // Il volume e, se c'è posto, come si usa
    auto info = infoArea;
    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (volumeText(), info.removeFromTop (18), juce::Justification::centredLeft, true);

    if (info.getHeight() >= 16)
    {
        g.setColour (SolColours::textDim);
        g.drawText (juce::String::fromUTF8 ("Click the waveform: the point that plays with bar 1 of your song  \xc2\xb7  A/B at the top or Ctrl+R: hear the reference"),
                    info, juce::Justification::centredLeft, true);
    }

    if (sample != nullptr)
        paintMeasures (g);
}

// Quattro riquadri (tempo, tonalità, stereo, dinamica) e le cinque fasce, sempre riferimento contro il tuo pezzo
void ReferenceView::paintMeasures (juce::Graphics& g)
{
    const auto& ref = referenceMeasures;
    const auto waiting = juce::String ("measuring...");
    const auto mixWaiting = juce::String ("press Play");
    const auto mixPlayed = mixBalance.valid;
    useTempoArea = {};

    auto area = measuresArea;
    auto cards = area.removeFromTop (46);
    const auto cardWidth = (cards.getWidth() - 18) / 4;

    const auto paintCard = [&] (juce::Rectangle<int> card, const juce::String& title, const juce::String& value, const juce::String& mine)
    {
        g.setColour (SolColours::raised);
        g.fillRect (card);
        card.reduce (8, 4);
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (title, card.removeFromTop (13), juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        g.drawText (value, card.removeFromTop (16), juce::Justification::centredLeft, true);
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (mine, card, juce::Justification::centredLeft, true);
        return card;
    };

    // Tempo, con "usa" se il tuo è diverso
    {
        const auto card = cards.removeFromLeft (cardWidth);
        cards.removeFromLeft (6);
        const auto bpm = ref.has_value() ? ref->bpm : std::optional<double>();
        const auto mine = engine.transport.getBpm();
        const auto value = ! ref.has_value() ? waiting : bpm.has_value() ? "~ " + juce::String (juce::roundToInt (*bpm)) + " BPM"
                                                                         : juce::String ("unclear");
        auto mineText = "yours " + juce::String (juce::roundToInt (mine));
        const auto line = paintCard (card, "Tempo", value, mineText);

        if (bpm.has_value() && juce::roundToInt (*bpm) != juce::roundToInt (mine))
        {
            const auto font = juce::Font (juce::FontOptions (11.0f));
            const auto left = line.getX() + juce::GlyphArrangement::getStringWidthInt (font, mineText + juce::String::fromUTF8 (" \xc2\xb7 "));
            const auto link = "use " + juce::String (juce::roundToInt (*bpm));
            g.setColour (SolColours::textDim);
            g.drawText (juce::String::fromUTF8 (" \xc2\xb7 "), line.withX (left - juce::GlyphArrangement::getStringWidthInt (font, juce::String::fromUTF8 (" \xc2\xb7 "))), juce::Justification::centredLeft, false);
            useTempoArea = juce::Rectangle<int> (left, line.getY(), juce::GlyphArrangement::getStringWidthInt (font, link) + 2, line.getHeight());
            g.setColour (pink);
            g.drawText (link, useTempoArea, juce::Justification::centredLeft, false);
            g.fillRect (useTempoArea.getX(), useTempoArea.getCentreY() + 6, useTempoArea.getWidth() - 2, 1);
        }
    }

    // Tonalità: la tua dalle note
    {
        const auto card = cards.removeFromLeft (cardWidth);
        cards.removeFromLeft (6);
        const auto key = ref.has_value() ? ref->key : std::optional<Analysis::Key>();
        const auto value = ! ref.has_value() ? waiting
                         : key.has_value() ? Analysis::keyName (*key) + (key->confidence < 0.03 ? " ?" : "") : juce::String ("unclear");
        paintCard (card, "Key", value,
                   "yours: " + (mixKey.has_value() ? Analysis::keyName (*mixKey) : juce::String ("no notes")));
    }

    // Stereo e dinamica: la tua mentre suona
    {
        const auto card = cards.removeFromLeft (cardWidth);
        cards.removeFromLeft (6);
        paintCard (card, "Stereo", ref.has_value() && ref->balance.valid ? Analysis::widthName (ref->balance.width) : waiting,
                   "yours: " + (mixPlayed ? Analysis::widthName (mixBalance.width) : mixWaiting));
    }
    {
        const auto refDynamics = ref.has_value() && ref->balance.valid && referenceLufs.has_value()
                               ? Analysis::dynamicsName (ref->balance.peakDb - *referenceLufs) : waiting;
        const auto mineDynamics = mixPlayed && mixLufs.has_value() ? Analysis::dynamicsName (mixBalance.peakDb - *mixLufs) : mixWaiting;
        paintCard (cards, "Dynamics", refDynamics, "yours: " + mineDynamics);
    }

    // Le fasce: grigio il riferimento, rosso il tuo pezzo; sopra, la differenza quando è grande
    area.removeFromTop (8);
    auto legend = area.removeFromTop (14);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (SolColours::textDim);
    g.drawText ("Energy per band", legend.removeFromLeft (110), juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff9aa0aa));
    g.fillRect (legend.removeFromLeft (10).withSizeKeepingCentre (10, 8));
    g.setColour (SolColours::textDim);
    g.drawText ("reference", legend.removeFromLeft (80).withTrimmedLeft (4), juce::Justification::centredLeft);
    g.setColour (SolColours::accent);
    g.fillRect (legend.removeFromLeft (10).withSizeKeepingCentre (10, 8));
    g.setColour (SolColours::textDim);
    g.drawText ("your song   (+3 dB = yours has more)", legend.withTrimmedLeft (4), juce::Justification::centredLeft, true);

    auto names = area.removeFromBottom (14);
    const auto columnWidth = area.getWidth() / Analysis::numBands;
    constexpr auto floorDb = -40.0;

    for (int band = 0; band < Analysis::numBands; ++band)
    {
        auto column = area.removeFromLeft (columnWidth);
        g.setColour (SolColours::textDim);
        g.drawText (Analysis::bandNames[(size_t) band], names.removeFromLeft (columnWidth), juce::Justification::centred);

        const auto differenceArea = column.removeFromTop (14);
        const auto barHeight = [&] (double db) { return (float) juce::jlimit (0.0, 1.0, (db - floorDb) / -floorDb) * (float) column.getHeight(); };
        const auto centre = (float) column.getCentreX();
        constexpr auto barWidth = 12.0f;

        if (ref.has_value() && ref->balance.valid)
        {
            const auto height = barHeight (ref->balance.bandsDb[(size_t) band]);
            g.setColour (juce::Colour (0xff9aa0aa));
            g.fillRect (centre - barWidth - 1.5f, (float) column.getBottom() - height, barWidth, height);
        }

        if (mixPlayed)
        {
            const auto height = barHeight (mixBalance.bandsDb[(size_t) band]);
            g.setColour (SolColours::accent);
            g.fillRect (centre + 1.5f, (float) column.getBottom() - height, barWidth, height);
        }

        if (ref.has_value() && ref->balance.valid && mixPlayed)
        {
            // Sotto i -40 dB una fascia è "vuota": si confronta da lì, non dal fondo della misura
            const auto difference = std::max (floorDb, mixBalance.bandsDb[(size_t) band]) - std::max (floorDb, ref->balance.bandsDb[(size_t) band]);

            if (std::abs (difference) >= 3.0)
            {
                g.setColour (pink);
                g.drawText ((difference > 0.0 ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (juce::roundToInt (std::abs (difference))) + " dB",
                            differenceArea, juce::Justification::centred);
            }
        }
    }
}

void ReferenceView::readMix()
{
    if (engine.mixCapture.read (captureLeft, captureRight) == 0)
        return;

    const auto rate = engine.getSampleRate();

    if (mixAnalyser == nullptr || ! juce::exactlyEqual (rate, mixAnalyserRate))
    {
        mixAnalyser = std::make_unique<Analysis::FrameAnalyser> (rate, 1024);
        mixAnalyserRate = rate;
        mixFrames.clear();
    }

    mixAnalyser->push (captureLeft.data(), captureRight.data(), (int) captureLeft.size(), mixFrames);

    // Gli ultimi 30 secondi (si taglia a blocchi, non a ogni finestra)
    const auto keep = (size_t) (30.0 * rate / 1024.0);

    if (mixFrames.size() > keep + keep / 4)
        mixFrames.erase (mixFrames.begin(), mixFrames.end() - (std::ptrdiff_t) keep);

    if (ticks % 10 == 0)
    {
        if (const auto balance = Analysis::summarise (mixFrames); balance.valid)
        {
            mixBalance = balance;
            repaint (measuresArea);
        }
    }
}

void ReferenceView::updateMixKey()
{
    std::vector<const NoteList*> noteLists;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        auto& track = engine.getTrack (i);

        if (track.getInstrumentKind() == AudioEngine::InstrumentKind::drum)
            continue; // la batteria non ha tonalità

        for (const auto& clip : track.midi.getClips())
            noteLists.push_back (&clip.notes);
    }

    const auto key = Analysis::keyOfNotes (noteLists);
    const auto changed = key.has_value() != mixKey.has_value()
                      || (key.has_value() && (key->tonic != mixKey->tonic || key->minor != mixKey->minor));
    mixKey = key;

    if (changed)
        repaint (measuresArea);
}

void ReferenceView::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    const auto hasFile = engine.reference.getFile() != juce::File();

    headerArea = area.removeFromTop (26);
    area.removeFromTop (6);

    // Sotto le misure (le barre si accorciano se il pannello è basso), sopra la forma d'onda con quello che resta
    const auto measuresHeight = juce::jlimit (110, 170, area.getHeight() - 30 - 18 - 12);
    measuresArea = area.removeFromBottom (measuresHeight);
    area.removeFromBottom (8);
    infoArea = area.removeFromBottom (area.getHeight() >= 30 + 40 + 6 ? 36 : 18);
    area.removeFromBottom (4);
    waveArea = area;

    auto buttons = getLocalBounds().reduced (12, 8).removeFromTop (26);

    if (hasFile)
    {
        clearButton.setBounds (buttons.removeFromRight (70));
        buttons.removeFromRight (6);
        chooseButton.setBounds (buttons.removeFromRight (90));
        headerArea.setRight (chooseButton.getX() - 8);
    }
    else
    {
        chooseButton.setBounds (getLocalBounds().withSizeKeepingCentre (110, 26).translated (0, 62));
    }

    chooseButton.setButtonText (hasFile ? "Change..." : "Choose...");
    clearButton.setVisible (hasFile);
}

void ReferenceView::mouseDown (const juce::MouseEvent& event)
{
    if (waveArea.contains (event.getPosition()))
        setStartFromMouse (event.position.x);

    if (useTempoArea.contains (event.getPosition()) && referenceMeasures.has_value() && referenceMeasures->bpm.has_value()
        && onUseTempo != nullptr)
    {
        onUseTempo (juce::roundToInt (*referenceMeasures->bpm));
        repaint (measuresArea);
    }
}

void ReferenceView::mouseMove (const juce::MouseEvent& event)
{
    setMouseCursor (useTempoArea.contains (event.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void ReferenceView::mouseDrag (const juce::MouseEvent& event)
{
    if (waveArea.contains (event.getMouseDownPosition()))
        setStartFromMouse (event.position.x);
}

void ReferenceView::setStartFromMouse (float x)
{
    const auto sample = engine.reference.getSample();

    if (sample == nullptr)
        return;

    const auto proportion = juce::jlimit (0.0, 1.0, (double) (x - (float) waveArea.getX() - 1.0f) / (waveArea.getWidth() - 2.0));
    engine.reference.setStartSeconds (proportion * sample->lengthInSeconds());
    repaint();
}

bool ReferenceView::isInterestedInDragSource (const SourceDetails& details)
{
    return LibraryPanel::Drag::fromDescription (details.description).kind == LibraryPanel::Drag::Kind::audio;
}

void ReferenceView::itemDropped (const SourceDetails& details)
{
    dropping = false;
    useFile (LibraryPanel::Drag::fromDescription (details.description).file);
    resized();
    repaint();
}

//==============================================================================

ReferenceSwitch::ReferenceSwitch (ReferencePlayer& playerToSwitch) : player (playerToSwitch)
{
    setTooltip ("A: your song. B: the reference, at the same loudness (Ctrl+R)");
    startTimerHz (10);
}

void ReferenceSwitch::toggle()
{
    if (! player.isListening() && player.getSample() == nullptr)
    {
        if (onNoReference != nullptr)
            onNoReference();

        return;
    }

    player.setListening (! player.isListening());
    timerCallback();
}

void ReferenceSwitch::mouseDown (const juce::MouseEvent& event)
{
    const auto wantsReference = event.x >= getWidth() / 2;

    if (wantsReference != player.isListening())
        toggle();
}

void ReferenceSwitch::timerCallback()
{
    const auto listening = player.isListening();
    const auto available = player.getSample() != nullptr;

    if (listening != shownListening || available != shownAvailable)
    {
        shownListening = listening;
        shownAvailable = available;
        repaint();
    }
}

void ReferenceSwitch::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f, 2.5f);
    const auto left = area.removeFromLeft (area.getWidth() / 2.0f);

    for (auto [half, isReference] : { std::pair { left, false }, std::pair { area, true } })
    {
        const auto on = isReference == shownListening;
        g.setColour (on ? SolColours::accent : SolColours::raised);
        g.fillRect (half);
        g.setColour (on ? juce::Colours::white : isReference && ! shownAvailable ? SolColours::textDim : SolColours::text);
        g.setFont (juce::FontOptions (12.0f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText (isReference ? "B ref" : "A mine", half, juce::Justification::centred);
    }

    g.setColour (SolColours::accent);
    g.drawRect (getLocalBounds().toFloat().reduced (0.5f, 2.5f), 1.0f);
}
