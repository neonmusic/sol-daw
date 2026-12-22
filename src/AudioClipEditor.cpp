#include "AudioClipEditor.h"
#include "AudioClips.h"
#include "ClipEditing.h"
#include "SolColours.h"
#include "TimeStretch.h"

namespace
{
    const juce::Colour green { 0xff62c370 };  // il tratto scelto
    const juce::Colour orange { 0xffe0a040 }; // dissolvenze e volume del clip
    constexpr double grid = 0.25;             // con Shift il tratto si aggancia ai sedicesimi
    constexpr float handleRadius = 5.0f;

    juce::String dbText (float db)
    {
        return (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
    }
}

AudioClipEditor::AudioClipEditor (AudioEngine& engineToShow, OpenClip& openClipToUse)
    : engine (engineToShow), openClip (openClipToUse)
{
    const std::array<std::pair<juce::TextButton*, const char*>, 8> commands {{
        { &splitButton, "Splits the clip at the cursor (Ctrl+E)" },
        { &cutButton, "Cuts the selected range: silence stays, the piece goes to the clipboard (Ctrl+X)" },
        { &copyButton, "Copies the selected range to the clipboard (Ctrl+C)" },
        { &pasteButton, "Pastes at the cursor (Ctrl+V)" },
        { &duplicateButton, "Puts a copy of the range right after it (Ctrl+D)" },
        { &silenceButton, "Deletes the selected range (silence stays); without a range, the whole open clip (Del)" },
        { &reverseButton, "The selected range (or the whole clip) plays backwards: Sol DAW writes a new file in the Audio folder" },
        { &normalizeButton, "Raises the clip (or range) volume until the loudest point reaches -0.3 dB" }
    }};

    for (auto [button, tip] : commands)
    {
        button->setWantsKeyboardFocus (false);
        button->setTooltip (juce::String::fromUTF8 (tip));
        addAndMakeVisible (*button);
    }

    splitButton.onClick = [this] { perform (EditCommand::split); };
    cutButton.onClick = [this] { perform (EditCommand::cut); };
    copyButton.onClick = [this] { perform (EditCommand::copy); };
    pasteButton.onClick = [this] { perform (EditCommand::paste); };
    duplicateButton.onClick = [this] { perform (EditCommand::duplicate); };
    silenceButton.onClick = [this] { perform (EditCommand::remove); };
    reverseButton.onClick = [this] { reverse(); };
    normalizeButton.onClick = [this] { normalize(); };

    for (auto* button : { &zoomOutButton, &zoomInButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    zoomOutButton.setTooltip ("Zoom out (Ctrl+wheel)");
    zoomInButton.setTooltip ("Zoom in (Ctrl+wheel)");
    zoomOutButton.onClick = [this] { zoomBy (0.7f, (float) waveArea.getCentreX()); };
    zoomInButton.onClick = [this] { zoomBy (1.4f, (float) waveArea.getCentreX()); };

    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    addAndMakeVisible (scrollBar);

    setWantsKeyboardFocus (false);
    startTimerHz (30);
}

AudioClipEditor::~AudioClipEditor()
{
    stopTimer();
    scrollBar.removeListener (this);
}

void AudioClipEditor::setEditingEnabled (bool shouldBeEnabled)
{
    editingEnabled = shouldBeEnabled;
    drag = Drag::none;
    repaint();
}

//==============================================================================

AudioEngine::Track* AudioClipEditor::track() const
{
    auto* selected = engine.findTrack (engine.getSelectedTrackId());
    return selected != nullptr && selected->isAudio ? selected : nullptr;
}

const Clip* AudioClipEditor::clip() const
{
    const auto* shown = track();
    const auto* open = openClip.getClip();
    return shown != nullptr && open != nullptr && openClip.getTrack() == &shown->midi && open->isAudio() ? open : nullptr;
}

const Clip* AudioClipEditor::clipAt (double beat) const
{
    if (const auto* shown = track())
        for (const auto& candidate : shown->midi.getClips())
            if (candidate.contains (beat))
                return &candidate;

    return nullptr;
}

const Clip* AudioClipEditor::rangeClip() const
{
    if (hasRange())
        return clipAt (rangeStart + 1.0e-6);

    return cursor >= 0.0 ? clipAt (cursor) : nullptr;
}

double AudioClipEditor::beatAt (float x) const
{
    return viewStart + (double) (x - (float) waveArea.getX()) / pixelsPerBeat;
}

float AudioClipEditor::xForBeat (double beat) const
{
    return (float) waveArea.getX() + (float) ((beat - viewStart) * pixelsPerBeat);
}

double AudioClipEditor::snapped (double beat, bool free) const
{
    return std::max (0.0, free ? beat : std::round (beat / grid) * grid);
}

float AudioClipEditor::yForGain (float db) const
{
    const auto top = (float) waveArea.getY() + 16.0f, bottom = (float) waveArea.getBottom() - 8.0f;
    return juce::jmap (juce::jlimit (minGainDb, maxGainDb, db), maxGainDb, minGainDb, top, bottom);
}

AudioClipEditor::Drag AudioClipEditor::dragAt (juce::Point<float> point) const
{
    const auto* open = clip();

    if (open == nullptr)
        return clipWithBarAt (point) != nullptr ? Drag::move : Drag::select;

    const auto handleY = (float) waveArea.getY() + 8.0f;
    const auto region = audioRegionOf (*open);

    if (point.getDistanceFrom ({ xForBeat (open->start + region.fadeIn), handleY }) <= handleRadius + 3.0f)
        return Drag::fadeIn;

    if (point.getDistanceFrom ({ xForBeat (open->end() - region.fadeOut), handleY }) <= handleRadius + 3.0f)
        return Drag::fadeOut;

    if (std::abs (point.y - yForGain (open->gainDb)) <= 4.0f && point.x >= xForBeat (open->start) && point.x <= xForBeat (open->end()))
        return Drag::gain;

    return clipWithBarAt (point) != nullptr ? Drag::move : Drag::select;
}

juce::Rectangle<float> AudioClipEditor::clipBox (const Clip& shown) const
{
    return { xForBeat (shown.start), (float) waveArea.getY() + 2.0f, (float) (shown.length * pixelsPerBeat), (float) waveArea.getHeight() - 4.0f };
}

const Clip* AudioClipEditor::clipWithBarAt (juce::Point<float> point) const
{
    const auto* shown = track();

    if (shown == nullptr)
        return nullptr;

    // Il clip aperto per primo (sta sopra), poi gli altri; dove due si sovrappongono vince quello che comincia dopo
    const Clip* best = nullptr;

    for (const auto& candidate : shown->midi.getClips())
    {
        if (! clipBox (candidate).withHeight (16.0f).contains (point))
            continue;

        if (best == nullptr || (clip() != nullptr && candidate.id == clip()->id) || (best != clip() && candidate.start > best->start))
            best = &candidate;
    }

    return best;
}

//==============================================================================
// Vista

void AudioClipEditor::fitClip()
{
    const auto width = std::max (100, waveArea.getWidth());

    if (const auto* open = clip())
    {
        pixelsPerBeat = juce::jlimit (2.0, 4000.0, width / (open->length * 1.15));
        viewStart = std::max (0.0, open->start - open->length * 0.075);

        // In altezza: il punto più forte (col volume del clip) arriva quasi al bordo
        const auto loudest = open->audio != nullptr ? open->audio->loudest * juce::Decibels::decibelsToGain (open->gainDb) : 1.0f;
        verticalZoom = std::min (8.0f, 0.9f / std::max (loudest, 0.001f));
    }

    updateScrollBar();
    repaint();
}

void AudioClipEditor::updateScrollBar()
{
    auto end = 64.0;

    if (const auto* shown = track())
        for (const auto& candidate : shown->midi.getClips())
            end = std::max (end, candidate.end() + 16.0);

    const auto visible = waveArea.getWidth() / pixelsPerBeat;
    scrollBar.setRangeLimits (0.0, std::max (end, viewStart + visible), juce::dontSendNotification);
    scrollBar.setCurrentRange (viewStart, visible, juce::dontSendNotification);
}

void AudioClipEditor::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    viewStart = std::max (0.0, newRangeStart);
    repaint();
}

void AudioClipEditor::zoomBy (float factor, float aroundX)
{
    const auto beat = beatAt (aroundX);
    pixelsPerBeat = juce::jlimit (2.0, 4000.0, pixelsPerBeat * factor);
    viewStart = std::max (0.0, beat - (aroundX - (float) waveArea.getX()) / pixelsPerBeat);
    updateScrollBar();
    repaint();
}

void AudioClipEditor::timerCallback()
{
    if (! isShowing())
        return;

    // Un altro clip aperto (dalla vista tracce): si mostra, se non si vede già tutto
    if (const auto* open = clip(); open != nullptr && open->id != shownClipId)
    {
        shownClipId = open->id;

        if (xForBeat (open->start) < (float) waveArea.getX() || xForBeat (open->end()) > (float) waveArea.getRight()
            || open->length * pixelsPerBeat < 40.0)
            fitClip();
    }

    const auto open = clip() != nullptr;
    const auto range = hasRange() && rangeClip() != nullptr;
    const auto clipboard = getClipboard != nullptr ? getClipboard() : std::optional<Clip>();

    splitButton.setEnabled (editingEnabled && canPerform (EditCommand::split));
    cutButton.setEnabled (editingEnabled && range);
    copyButton.setEnabled (editingEnabled && range);
    duplicateButton.setEnabled (editingEnabled && range);
    silenceButton.setEnabled (editingEnabled && (hasRange() || open));
    pasteButton.setEnabled (editingEnabled && canPerform (EditCommand::paste));
    reverseButton.setEnabled (editingEnabled && (range || open));
    normalizeButton.setEnabled (editingEnabled && (range || open));

    // Si ridisegna quando suona o quando qualcosa cambia (anche dalla vista tracce)
    auto signature = engine.transport.getPositionInBeats() + (double) engine.getSelectedTrackId() * 1000.0;

    if (const auto* shown = track())
        for (const auto& candidate : shown->midi.getClips())
            signature += candidate.start * 3.1 + candidate.length * 7.3 + candidate.offset * 1.7 + candidate.gainDb * 0.37
                       + candidate.fadeIn * 11.1 + candidate.fadeOut * 13.3 + candidate.id * 0.001;

    if (! juce::exactlyEqual (signature, lastPainted))
    {
        lastPainted = signature;
        updateScrollBar();
        repaint();
    }
}

//==============================================================================
// Disegno

void AudioClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    const auto* shown = track();
    const auto* open = clip();

    // Il volume del clip aperto, accanto allo zoom
    g.setColour (open != nullptr ? orange : SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (open != nullptr ? "Clip volume " + dbText (open->gainDb) : juce::String(), gainLabelArea, juce::Justification::centredRight, false);

    // Righello: il numero di ogni battuta, una tacca per battito
    g.setColour (SolColours::raised);
    g.fillRect (ruler);
    g.setFont (juce::FontOptions (10.0f));
    const auto lastBeat = beatAt ((float) waveArea.getRight());
    auto barStep = 1.0;

    while (barStep * 4.0 * pixelsPerBeat < 40.0)
        barStep *= 2.0;

    for (auto beat = std::floor (viewStart); beat <= lastBeat; beat += 1.0)
    {
        const auto x = xForBeat (beat);
        const auto isBar = std::fmod (beat, 4.0) < 0.5;

        if (isBar && std::fmod (beat / 4.0, barStep) < 0.5)
        {
            g.setColour (SolColours::textDim);
            g.drawText (juce::String ((int) (beat / 4.0) + 1), juce::Rectangle<float> (x + 3.0f, (float) ruler.getY(), 40.0f, (float) ruler.getHeight()),
                        juce::Justification::centredLeft, false);
        }

        if (isBar || pixelsPerBeat > 12.0)
        {
            g.setColour (isBar ? SolColours::outline.brighter (0.3f) : SolColours::gridLine);
            g.drawVerticalLine ((int) x, (float) (isBar ? ruler.getY() : ruler.getCentreY()), (float) waveArea.getBottom());
        }
    }

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (waveArea);

    if (shown == nullptr || shown->midi.getClips().empty())
    {
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (shown == nullptr ? "Select an audio track: here you see its clips in large."
                                   : "This audio track has no clips yet: record or drag in an audio file.",
                    waveArea, juce::Justification::centred, true);
        return;
    }

    for (const auto& candidate : shown->midi.getClips())
        if (open == nullptr || candidate.id != open->id)
            paintClip (g, candidate, false);

    if (open != nullptr)
        paintClip (g, *open, true);

    paintCrossfades (g);

    // Il tratto scelto, in verde
    if (hasRange())
    {
        const auto area = juce::Rectangle<float> (xForBeat (rangeStart), (float) waveArea.getY(),
                                                  (float) ((rangeEnd - rangeStart) * pixelsPerBeat), (float) waveArea.getHeight());
        g.setColour (green.withAlpha (0.16f));
        g.fillRect (area);
        g.setColour (green);
        g.drawVerticalLine ((int) area.getX(), area.getY(), area.getBottom());
        g.drawVerticalLine ((int) area.getRight(), area.getY(), area.getBottom());
    }
    else if (cursor >= 0.0)
    {
        g.setColour (green);
        g.drawVerticalLine ((int) xForBeat (cursor), (float) waveArea.getY(), (float) waveArea.getBottom());
    }

    g.setColour (SolColours::playhead);
    g.drawVerticalLine ((int) xForBeat (engine.transport.getPositionInBeats()), (float) waveArea.getY(), (float) waveArea.getBottom());
}

// Dove due clip si sovrappongono: la parte in comune in verde, con le due curve che si incrociano
void AudioClipEditor::paintCrossfades (juce::Graphics& g)
{
    const auto* shown = track();

    if (shown == nullptr)
        return;

    const auto& clips = shown->midi.getClips();

    for (size_t i = 0; i < clips.size(); ++i)
    {
        for (size_t j = i + 1; j < clips.size(); ++j)
        {
            const auto& first = clips[i].start <= clips[j].start ? clips[i] : clips[j];
            const auto& second = &first == &clips[i] ? clips[j] : clips[i];
            const auto from = second.start, to = std::min (first.end(), second.end());

            if (to - from <= 1.0e-9)
                continue;

            const auto area = juce::Rectangle<float> (xForBeat (from), (float) waveArea.getY() + 2.0f,
                                                      (float) ((to - from) * pixelsPerBeat), (float) waveArea.getHeight() - 4.0f);
            g.setColour (green.withAlpha (0.22f));
            g.fillRect (area);

            juce::Path down, up;
            down.startNewSubPath (area.getX(), area.getY() + 18.0f);
            down.quadraticTo (area.getRight() - area.getWidth() * 0.3f, area.getY() + 18.0f, area.getRight(), area.getBottom());
            up.startNewSubPath (area.getX(), area.getBottom());
            up.quadraticTo (area.getX() + area.getWidth() * 0.3f, area.getY() + 18.0f, area.getRight(), area.getY() + 18.0f);
            g.setColour (orange);
            g.strokePath (down, juce::PathStrokeType (1.5f));
            g.strokePath (up, juce::PathStrokeType (1.5f));
        }
    }
}

void AudioClipEditor::paintClip (juce::Graphics& g, const Clip& shown, bool isOpen)
{
    const auto* owner = track();
    const auto colour = juce::Colour (shown.colour != 0 ? shown.colour : (owner != nullptr ? owner->midi.colour : 0xff4fa3e0u));
    const auto box = clipBox (shown);

    if (box.getRight() < (float) waveArea.getX() || box.getX() > (float) waveArea.getRight())
        return;

    g.setColour (colour.withAlpha (isOpen ? 0.16f : 0.08f));
    g.fillRect (box);
    g.setColour (colour.withAlpha (isOpen ? 0.4f : 0.25f)); // la fascia del nome: la maniglia per spostarlo
    g.fillRect (box.withHeight (16.0f));

    g.setColour (colour.brighter (0.8f));
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (shown.name, box.withHeight (16.0f).withTrimmedLeft (isOpen ? 16.0f : 4.0f).withTrimmedRight (16.0f), juce::Justification::centredLeft, true);

    // La forma d'onda con il volume del clip e le dissolvenze: si vede come suona
    const auto sound = TimeStretch::played (shown); // stirato, se segue il tempo del brano

    if (sound != nullptr && sound->sampleRate > 0.0)
    {
        const auto& sample = *sound;
        const auto& audio = sample.audio;
        const auto length = audio.getNumSamples();
        const auto samplesPerBeat = 60.0 / engine.transport.tempoAt (shown.start) * sample.sampleRate; // il tempo dove comincia il clip
        const auto samplesPerPixel = samplesPerBeat / pixelsPerBeat;
        const auto region = audioRegionOf (shown);
        const auto middle = box.getCentreY() + 6.0f, half = (box.getHeight() - 16.0f) * 0.5f * verticalZoom;

        g.setColour (colour.brighter (isOpen ? 0.4f : 0.1f).withAlpha (isOpen ? 0.95f : 0.6f));

        for (auto x = std::max (std::floor (box.getX()), (float) waveArea.getX()); x < std::min (box.getRight(), (float) waveArea.getRight()); x += 1.0f)
        {
            const auto beat = beatAt (x);
            const auto first = (juce::int64) (wrapIntoLoop (shown.offset + beat - shown.start, shown.loopLength > 0.0 ? shown.loopLength : shown.length) * samplesPerBeat);
            const auto count = std::max ((juce::int64) 1, (juce::int64) samplesPerPixel);

            if (first >= length)
                continue;

            auto low = 0.0f, high = 0.0f;

            if (count > 2 * AudioSample::samplesPerColumn && ! sample.peaks.empty())
            {
                const auto columns = (juce::int64) sample.peaks.size();
                const auto from = first * columns / length, to = std::min (columns, std::max (from + 1, (first + count) * columns / length));

                for (auto i = from; i < to; ++i)
                {
                    low = std::min (low, sample.peaks[(size_t) i].first);
                    high = std::max (high, sample.peaks[(size_t) i].second);
                }
            }
            else
            {
                const auto to = (int) std::min ((juce::int64) length, first + count);

                for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (channel, (int) first), to - (int) first);
                    low = std::min (low, range.getStart());
                    high = std::max (high, range.getEnd());
                }
            }

            const auto gain = region.gainAt (beat);
            const auto top = juce::jmax (box.getY() + 14.0f, middle - high * gain * half);
            const auto bottom = juce::jmin (box.getBottom() - 2.0f, middle - low * gain * half + 1.0f);
            g.drawVerticalLine ((int) x, top, std::max (top + 1.0f, bottom));
        }
    }

    if (! isOpen)
    {
        g.setColour (colour.withAlpha (0.6f));
        g.drawRect (box, 1.0f);
        return;
    }

    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.drawRect (box, 1.5f);

    // Dissolvenze: la curva dal bordo in basso alla maniglia in alto
    const auto region = audioRegionOf (shown);
    const auto handleY = (float) waveArea.getY() + 8.0f;
    const auto fadeInX = xForBeat (shown.start + region.fadeIn), fadeOutX = xForBeat (shown.end() - region.fadeOut);
    g.setColour (orange.withAlpha (0.8f));

    // Una dissolvenza che è metà di una incrociata la disegna già paintCrossfades
    const auto overlapsAnother = [this, &shown] (double from, double to)
    {
        if (const auto* sameTrack = track())
            for (const auto& other : sameTrack->midi.getClips())
                if (other.id != shown.id && std::min (to, other.end()) - std::max (from, other.start) > 1.0e-9)
                    return true;

        return false;
    };

    if (region.fadeIn > 0.0 && ! overlapsAnother (shown.start, shown.start + region.fadeIn))
        g.drawLine (box.getX(), box.getBottom(), fadeInX, handleY, 1.5f);

    if (region.fadeOut > 0.0 && ! overlapsAnother (shown.end() - region.fadeOut, shown.end()))
        g.drawLine (fadeOutX, handleY, box.getRight(), box.getBottom(), 1.5f);

    g.setColour (orange);
    g.fillEllipse (juce::Rectangle<float> (handleRadius * 2.0f, handleRadius * 2.0f).withCentre ({ fadeInX, handleY }));
    g.fillEllipse (juce::Rectangle<float> (handleRadius * 2.0f, handleRadius * 2.0f).withCentre ({ fadeOutX, handleY }));

    // La linea del volume del clip
    const auto gainY = yForGain (shown.gainDb);
    g.fillRect (box.getX(), gainY - 0.75f, box.getWidth(), 1.5f);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (dbText (shown.gainDb), juce::Rectangle<float> (box.getX() + 4.0f, gainY - 13.0f, 60.0f, 12.0f), juce::Justification::centredLeft, false);
}

void AudioClipEditor::resized()
{
    auto area = getLocalBounds();
    toolbar = area.removeFromTop (toolbarHeight).reduced (4, 3);
    auto bar = toolbar;

    zoomInButton.setBounds (bar.removeFromRight (24));
    bar.removeFromRight (2);
    zoomOutButton.setBounds (bar.removeFromRight (24));
    bar.removeFromRight (8);
    gainLabelArea = bar.removeFromRight (130);

    for (auto* button : { &splitButton, &cutButton, &copyButton, &pasteButton, &duplicateButton, &silenceButton, &reverseButton, &normalizeButton })
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (14.0f)), button->getButtonText()) + 16;
        button->setBounds (bar.removeFromLeft (width));
        bar.removeFromLeft (3);

        if (button == &splitButton || button == &silenceButton)
            bar.removeFromLeft (6); // un po' di spazio fra i gruppi
    }

    scrollBar.setBounds (area.removeFromBottom (scrollBarHeight));
    ruler = area.removeFromTop (rulerHeight);
    waveArea = area;
    updateScrollBar();
}

//==============================================================================
// Mouse

void AudioClipEditor::mouseDown (const juce::MouseEvent& event)
{
    drag = Drag::none;
    dragStartedEdit = false;

    if (! editingEnabled || ! (waveArea.contains (event.position.toInt()) || ruler.contains (event.position.toInt())))
        return;

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    drag = ruler.contains (event.position.toInt()) ? Drag::select : dragAt (event.position);

    if (drag == Drag::move)
    {
        // Si prende il clip dalla fascia del nome: si apre, e si ricorda com'era tutto prima
        const auto* grabbed = clipWithBarAt (event.position);
        const auto* shown = track();

        if (grabbed == nullptr || shown == nullptr)
        {
            drag = Drag::none;
            return;
        }

        movingFrom = shown->midi.getClips();
        movingId = grabbed->id;
        movingStart = grabbed->start;
        movingDownBeat = beatAt (event.position.x);

        if ((clip() == nullptr || clip()->id != movingId) && onOpenClip != nullptr)
            onOpenClip (shown->midi.getId(), movingId);

        return;
    }

    if (drag != Drag::select)
        return;

    anchor = snapped (beatAt (event.position.x), ! event.mods.isShiftDown());
    cursor = anchor;
    rangeStart = rangeEnd = anchor;

    // Un clic su un altro clip lo apre (volume e dissolvenze sono i suoi)
    if (const auto* under = clipAt (beatAt (event.position.x)); under != nullptr && (clip() == nullptr || under->id != clip()->id))
        if (const auto* shown = track(); shown != nullptr && onOpenClip != nullptr)
            onOpenClip (shown->midi.getId(), under->id);

    repaint();
}

void AudioClipEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (drag == Drag::select)
    {
        const auto beat = snapped (beatAt (event.position.x), ! event.mods.isShiftDown());
        rangeStart = std::min (anchor, beat);
        rangeEnd = std::max (anchor, beat);
        repaint();
        return;
    }

    auto* shown = track();

    if (drag == Drag::move && shown != nullptr)
    {
        auto start = std::max (0.0, movingStart + beatAt (event.position.x) - movingDownBeat);

        if (event.mods.isShiftDown())
            start = snapped (start, false);

        if (! dragStartedEdit && std::abs (start - movingStart) < 1.0e-9)
            return;

        // Un trascinamento è un solo passo da annullare
        if (! dragStartedEdit)
        {
            engine.history.beginEdit (shown->midi);
            dragStartedEdit = true;
        }

        shown->midi.setClips (ClipEditing::moveAudioClip (movingFrom, movingId, start));

        if (onChanged != nullptr)
            onChanged();

        repaint();
        return;
    }

    const auto* open = clip();

    if (shown == nullptr || open == nullptr || drag == Drag::none)
        return;

    const auto beat = beatAt (event.position.x);
    const auto id = open->id;
    auto clips = shown->midi.getClips();

    for (auto& candidate : clips)
    {
        if (candidate.id != id)
            continue;

        if (drag == Drag::fadeIn)
            candidate.fadeIn = juce::jlimit (0.0, candidate.length, beat - candidate.start);
        else if (drag == Drag::fadeOut)
            candidate.fadeOut = juce::jlimit (0.0, candidate.length, candidate.end() - beat);
        else
            candidate.gainDb = std::round (juce::jmap (event.position.y, yForGain (maxGainDb), yForGain (minGainDb), maxGainDb, minGainDb) * 10.0f) / 10.0f;

        candidate.gainDb = juce::jlimit (minGainDb, maxGainDb, candidate.gainDb);
    }

    // Un trascinamento è un solo passo da annullare
    if (! dragStartedEdit)
    {
        engine.history.beginEdit (shown->midi);
        dragStartedEdit = true;
    }

    shown->midi.setClips (std::move (clips));

    if (onChanged != nullptr)
        onChanged();

    repaint();
}

void AudioClipEditor::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::select && ! hasRange())
        rangeStart = rangeEnd = 0.0;

    drag = Drag::none;
    repaint();
}

void AudioClipEditor::mouseMove (const juce::MouseEvent& event)
{
    if (! editingEnabled || ! waveArea.contains (event.position.toInt()))
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        return;
    }

    const auto under = dragAt (event.position);
    setMouseCursor (under == Drag::fadeIn || under == Drag::fadeOut ? juce::MouseCursor::LeftRightResizeCursor
                    : under == Drag::gain                           ? juce::MouseCursor::UpDownResizeCursor
                    : under == Drag::move                           ? juce::MouseCursor::DraggingHandCursor
                                                                    : juce::MouseCursor::IBeamCursor);
}

void AudioClipEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (! editingEnabled || ! waveArea.contains (event.position.toInt()))
        return;

    const auto under = dragAt (event.position);
    auto* shown = track();
    const auto* open = clip();

    // Doppio clic su una maniglia o sulla linea: torna a zero; altrove sceglie tutto il clip
    if (under == Drag::select || under == Drag::move || shown == nullptr || open == nullptr)
    {
        if (const auto* target = clipAt (beatAt (event.position.x)))
        {
            rangeStart = target->start;
            rangeEnd = target->end();
            repaint();
        }

        return;
    }

    auto clips = shown->midi.getClips();

    for (auto& candidate : clips)
    {
        if (candidate.id != open->id)
            continue;

        if (under == Drag::fadeIn)
            candidate.fadeIn = 0.0;
        else if (under == Drag::fadeOut)
            candidate.fadeOut = 0.0;
        else
            candidate.gainDb = 0.0f;
    }

    drag = Drag::none;
    applyClips (std::move (clips));
}

void AudioClipEditor::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        zoomBy (wheel.deltaY > 0.0f ? 1.25f : 0.8f, event.position.x);
        return;
    }

    const auto delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    viewStart = std::max (0.0, viewStart - delta * waveArea.getWidth() / pixelsPerBeat * 0.3);
    updateScrollBar();
    repaint();
}

void AudioClipEditor::showMenu()
{
    juce::PopupMenu menu;
    const auto add = [this, &menu] (const juce::String& text, const juce::String& keys, EditCommand command)
    {
        juce::PopupMenu::Item item (text);
        item.shortcutKeyDescription = keys;
        item.isEnabled = canPerform (command);
        item.action = [this, command] { perform (command); };
        menu.addItem (std::move (item));
    };

    add ("Split here", "Ctrl+E", EditCommand::split);
    menu.addSeparator();
    add ("Cut", "Ctrl+X", EditCommand::cut);
    add ("Copy", "Ctrl+C", EditCommand::copy);
    add ("Paste", "Ctrl+V", EditCommand::paste);
    add ("Duplicate", "Ctrl+D", EditCommand::duplicate);
    add ("Delete", "Del", EditCommand::remove);
    menu.addSeparator();
    menu.addItem ("Reverse", reverseButton.isEnabled(), false, [this] { reverse(); });
    menu.addItem ("Normalize", normalizeButton.isEnabled(), false, [this] { normalize(); });
    menu.addSeparator();
    add ("Select the whole clip", "Ctrl+A", EditCommand::selectAll);
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Comandi

bool AudioClipEditor::canPerform (EditCommand command) const
{
    if (! editingEnabled || track() == nullptr)
        return false;

    switch (command)
    {
        case EditCommand::undo:      return openClip.canUndo();
        case EditCommand::redo:      return openClip.canRedo();
        case EditCommand::selectAll: return clip() != nullptr;
        case EditCommand::remove:    return hasRange() || clip() != nullptr;
        case EditCommand::cut:
        case EditCommand::copy:
        case EditCommand::duplicate: return hasRange() && rangeClip() != nullptr;
        case EditCommand::quantize:  return false;

        case EditCommand::split:
        {
            const auto* target = cursor >= 0.0 ? clipAt (cursor) : nullptr;
            return target != nullptr && cursor > target->start + 1.0e-6 && cursor < target->end() - 1.0e-6;
        }

        case EditCommand::paste:
        {
            const auto copied = getClipboard != nullptr ? getClipboard() : std::optional<Clip>();
            return copied.has_value() && copied->isAudio() && (cursor >= 0.0 || hasRange());
        }
    }

    return false;
}

void AudioClipEditor::perform (EditCommand command)
{
    if (! canPerform (command))
        return;

    switch (command)
    {
        case EditCommand::undo:      openClip.undo(); break;
        case EditCommand::redo:      openClip.redo(); break;
        case EditCommand::split:     split(); break;
        case EditCommand::cut:       copyRange(); removeRange(); break;
        case EditCommand::copy:      copyRange(); break;
        case EditCommand::paste:     paste(); break;
        case EditCommand::duplicate: duplicate(); break;
        case EditCommand::remove:    removeRange(); break;
        case EditCommand::quantize:  break;

        case EditCommand::selectAll:
            rangeStart = clip()->start;
            rangeEnd = clip()->end();
            break;
    }

    if (onChanged != nullptr)
        onChanged();

    repaint();
}

void AudioClipEditor::applyClips (ClipList clips, int opened)
{
    auto* shown = track();

    if (shown == nullptr)
        return;

    engine.history.beginEdit (shown->midi);
    shown->midi.setClips (std::move (clips));

    // Il clip da aprire: quello chiesto, se no quello di prima; se non c'è più, quello dove sta il tratto
    auto target = opened >= 0 ? opened : openClip.getClipId();

    if (shown->midi.findClip (target) == nullptr)
    {
        const auto* near = clipAt (hasRange() ? rangeStart : std::max (0.0, cursor));

        if (near == nullptr && ! shown->midi.getClips().empty())
            near = &shown->midi.getClips().front();

        target = near != nullptr ? near->id : -1;
    }

    if (target >= 0 && onOpenClip != nullptr)
        onOpenClip (shown->midi.getId(), target);

    if (onChanged != nullptr)
        onChanged();

    updateScrollBar();
    repaint();
}

void AudioClipEditor::split()
{
    const auto* target = clipAt (cursor);
    auto* shown = track();

    if (target == nullptr || shown == nullptr)
        return;

    auto [first, second] = ClipEditing::split (*target, cursor, newClipId());
    const auto secondId = second.id;
    auto clips = ClipEditing::without (shown->midi.getClips(), target->id);
    clips.push_back (std::move (first));
    clips.push_back (std::move (second));
    applyClips (std::move (clips), secondId);
}

void AudioClipEditor::copyRange()
{
    if (const auto* source = rangeClip(); source != nullptr && onCopy != nullptr)
        onCopy (ClipEditing::pieceOf (*source, rangeStart, rangeEnd, newClipId()));
}

void AudioClipEditor::removeRange()
{
    auto* shown = track();

    if (shown == nullptr)
        return;

    // Senza un tratto scelto si elimina tutto il clip aperto
    if (! hasRange())
    {
        if (const auto* open = clip())
            applyClips (ClipEditing::without (shown->midi.getClips(), open->id));

        return;
    }

    applyClips (ClipEditing::removeRange (shown->midi.getClips(), rangeStart, rangeEnd));
}

void AudioClipEditor::paste()
{
    auto* shown = track();
    const auto copied = getClipboard != nullptr ? getClipboard() : std::optional<Clip>();

    if (shown == nullptr || ! copied.has_value())
        return;

    const auto at = cursor >= 0.0 ? cursor : rangeStart;
    const auto id = newClipId();
    applyClips (ClipEditing::paste (shown->midi.getClips(), *copied, at, id), id);
    rangeStart = at;
    rangeEnd = at + copied->length;
}

void AudioClipEditor::duplicate()
{
    auto* shown = track();
    const auto* source = rangeClip();

    if (shown == nullptr || source == nullptr)
        return;

    const auto piece = ClipEditing::pieceOf (*source, rangeStart, rangeEnd, newClipId());
    const auto length = rangeEnd - rangeStart;
    const auto id = piece.id;
    applyClips (ClipEditing::paste (shown->midi.getClips(), piece, rangeEnd, id), id);

    // Il tratto scelto passa alla copia: un altro Duplica ne mette un'altra dopo
    rangeStart = rangeEnd;
    rangeEnd = rangeStart + length;
}

void AudioClipEditor::reverse()
{
    auto* shown = track();
    const auto* source = hasRange() ? rangeClip() : clip();

    if (! editingEnabled || shown == nullptr || source == nullptr || source->audio == nullptr)
        return;

    const auto whole = ! hasRange();
    auto target = whole ? *source : ClipEditing::pieceOf (*source, rangeStart, rangeEnd, newClipId());
    const auto bpm = engine.transport.tempoAt (target.start);
    const auto reversed = ClipEditing::reversedAudio (target, bpm);

    // Il suono al contrario in un file nuovo, accanto alle registrazioni
    juce::String error;
    const auto sample = AudioClips::writeNewSound (reversed, target.audio->sampleRate,
                                                   getAudioFolder != nullptr ? getAudioFolder() : juce::File(),
                                                   target.name + " reversed", error);

    if (sample == nullptr)
    {
        if (onWarning != nullptr)
            onWarning ("Reverse failed", error);

        return;
    }

    auto turned = AudioClips::makeClip (sample, target.start, bpm);
    turned.length = target.length;
    turned.gainDb = target.gainDb;
    turned.colour = target.colour;
    turned.followTempo = target.followTempo; // il file nuovo è già al tempo del brano: da qui segue come prima
    turned.stretchMode = target.stretchMode;

    if (whole)
    {
        // Le dissolvenze si scambiano: quella che era alla fine ora è all'inizio
        turned.fadeIn = target.fadeOut;
        turned.fadeOut = target.fadeIn;
    }

    const auto id = turned.id;
    auto clips = whole ? ClipEditing::without (shown->midi.getClips(), source->id) : shown->midi.getClips();
    applyClips (ClipEditing::placeClip (std::move (clips), std::move (turned)), id);
}

void AudioClipEditor::normalize()
{
    auto* shown = track();
    const auto* source = hasRange() ? rangeClip() : clip();

    if (! editingEnabled || shown == nullptr || source == nullptr)
        return;

    auto target = hasRange() ? ClipEditing::pieceOf (*source, rangeStart, rangeEnd, newClipId()) : *source;
    const auto gain = ClipEditing::normalizedGainDb (target, engine.transport.tempoAt (target.start));

    if (! gain.has_value())
    {
        if (onWarning != nullptr)
            onWarning ("Nothing to normalize", "There is only silence in this range.");

        return;
    }

    target.gainDb = juce::jlimit (minGainDb, maxGainDb, *gain);
    const auto id = target.id;
    auto clips = hasRange() ? shown->midi.getClips() : ClipEditing::without (shown->midi.getClips(), source->id);
    applyClips (ClipEditing::placeClip (std::move (clips), std::move (target)), id);

    // In altezza la forma d'onda torna a stare nel riquadro
    if (const auto* open = clip(); open != nullptr && open->audio != nullptr)
        verticalZoom = std::min (8.0f, 0.9f / std::max (open->audio->loudest * juce::Decibels::decibelsToGain (open->gainDb), 0.001f));

    repaint();
}
