#include "PictureLane.h"
#include "CutLanding.h"
#include "SolColours.h"

namespace
{
    const juce::Colour cutAmber { 0xffffd27a };
    const juce::Colour film { 0xff050507 };
}

// Un attrezzo della barretta: un'icona disegnata (forbice, rampe, X...), viola sotto il mouse
class PictureLane::Tool final : public juce::Button
{
public:
    Tool (const juce::String& name, std::function<void (juce::Graphics&, juce::Rectangle<float>)> drawIcon)
        : juce::Button (name), icon (std::move (drawIcon))
    {
        setTooltip (name);
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? SolColours::violetDark : highlighted ? SolColours::raisedLight : SolColours::raised);
        g.fillRoundedRectangle (area, 3.0f);
        g.setColour (highlighted ? SolColours::violet : SolColours::outline);
        g.drawRoundedRectangle (area, 3.0f, 1.0f);
        g.setColour (isEnabled() ? (highlighted ? juce::Colours::white : SolColours::text) : SolColours::textDim.withAlpha (0.5f));
        icon (g, area.reduced (4.0f));
    }

private:
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> icon;
};

PictureLane::PictureLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse)
    : engine (engineToUse), view (viewToFollow), headerWidth (headerWidthToUse)
{
    // Le icone, disegnate con poche linee
    const auto stroke = [] (juce::Graphics& g, const juce::Path& path) { g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); };
    const std::vector<std::tuple<Action, const char*, std::function<void (juce::Graphics&, juce::Rectangle<float>)>>> list {
        { Action::split, "Split at the playhead (the scissors)", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.addEllipse (r.getX(), r.getBottom() - 4.5f, 4.5f, 4.5f);
              p.addEllipse (r.getRight() - 4.5f, r.getBottom() - 4.5f, 4.5f, 4.5f);
              p.startNewSubPath (r.getX() + 3.5f, r.getBottom() - 4.0f);
              p.lineTo (r.getRight() - 1.0f, r.getY());
              p.startNewSubPath (r.getRight() - 3.5f, r.getBottom() - 4.0f);
              p.lineTo (r.getX() + 1.0f, r.getY());
              stroke (g, p);
          } },
        { Action::fadeIn, "Fade in from black, 1 s (again: none). Fine: drag the white square", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.startNewSubPath (r.getBottomLeft());
              p.lineTo (r.getTopRight());
              p.lineTo (r.getBottomRight());
              g.fillPath (p);
          } },
        { Action::fadeOut, "Fade out to black, 1 s (again: none). Fine: drag the white square", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.startNewSubPath (r.getBottomLeft());
              p.lineTo (r.getTopLeft());
              p.lineTo (r.getBottomRight());
              g.fillPath (p);
          } },
        { Action::dissolve, "Dissolve into the next piece, 1 s", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.startNewSubPath (r.getTopLeft());
              p.lineTo (r.getBottomRight());
              p.startNewSubPath (r.getBottomLeft());
              p.lineTo (r.getTopRight());
              stroke (g, p);
          } },
        { Action::speed, "Speed of the piece: slow motion or faster (also Alt + drag its right edge)", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.addCentredArc (r.getCentreX(), r.getBottom() - 2.0f, r.getWidth() * 0.5f, r.getWidth() * 0.5f, 0.0f,
                               -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
              p.startNewSubPath (r.getCentreX(), r.getBottom() - 2.0f);
              p.lineTo (r.getRight() - 2.5f, r.getY() + 3.0f);
              stroke (g, p);
          } },
        { Action::remove, "Delete the piece", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.startNewSubPath (r.getX(), r.getY() + 2.5f);
              p.lineTo (r.getRight(), r.getY() + 2.5f);
              p.addRectangle (r.getX() + 2.0f, r.getY() + 4.5f, r.getWidth() - 4.0f, r.getHeight() - 4.5f);
              stroke (g, p);
          } },
        { Action::undo, "Undo", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.addCentredArc (r.getCentreX(), r.getCentreY() + 1.0f, r.getWidth() * 0.4f, r.getHeight() * 0.4f, 0.0f, -2.2f, 1.2f, true);
              p.startNewSubPath (r.getX() + 0.5f, r.getY() + 2.0f);
              p.lineTo (r.getX() + 1.5f, r.getCentreY());
              p.lineTo (r.getCentreX() - 1.0f, r.getCentreY() - 1.0f);
              stroke (g, p);
          } },
        { Action::redo, "Redo", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.addCentredArc (r.getCentreX(), r.getCentreY() + 1.0f, r.getWidth() * 0.4f, r.getHeight() * 0.4f, 0.0f, 2.2f, -1.2f, true);
              p.startNewSubPath (r.getRight() - 0.5f, r.getY() + 2.0f);
              p.lineTo (r.getRight() - 1.5f, r.getCentreY());
              p.lineTo (r.getCentreX() + 1.0f, r.getCentreY() - 1.0f);
              stroke (g, p);
          } },
        { Action::monitor, "The MONITOR", [stroke] (juce::Graphics& g, juce::Rectangle<float> r)
          {
              juce::Path p;
              p.addRoundedRectangle (r.withTrimmedBottom (3.5f), 1.5f);
              p.startNewSubPath (r.getCentreX() - 3.0f, r.getBottom());
              p.lineTo (r.getCentreX() + 3.0f, r.getBottom());
              stroke (g, p);
          } } };

    for (const auto& [action, name, draw] : list)
    {
        auto tool = std::make_unique<Tool> (name, draw);
        tool->onClick = [this, which = action] { use (which); };
        addAndMakeVisible (*tool);
        tools.push_back (std::move (tool));
    }

    thumbnails.onLoaded = [this] { repaint(); };
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    startTimerHz (10); // la barra della preparazione e la traccia guida che segue il video
}

PictureLane::~PictureLane()
{
    stopTimer();
    preparation.reset();
}

float PictureLane::xForSeconds (double songSeconds) const
{
    return (float) headerWidth + view.beatToX (beatAt (songSeconds));
}

double PictureLane::secondsAtX (float x) const
{
    return secondsAt (view.xToBeat (x - (float) headerWidth));
}

//==============================================================================

void PictureLane::importVideo (const juce::File& file)
{
    if (! Video::isAvailable())
    {
        Video::showMissingWindow (this, [safeThis = juce::Component::SafePointer<PictureLane> (this), file]
        {
            if (safeThis != nullptr)
                safeThis->importVideo (file);
        });
        return;
    }

    juce::MouseCursor::showWaitCursor();
    juce::String error;
    const auto info = Video::probe (file, &error);
    juce::MouseCursor::hideWaitCursor();

    if (! info.has_value())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Video not imported", error);
        return;
    }

    preparation.reset();

    Video::Picture fresh;
    fresh.file = file;
    fresh.info = *info;
    fresh.visible = true;
    fresh.timecodeRuler = picture().timecodeRuler;
    picture() = fresh;
    undoStack.clear();
    redoStack.clear();
    selected = -1;
    problem.clear();

    const auto cache = Video::cacheFolderFor (file);
    showFolder (cache);

    // Lo stesso file già preparato un'altra volta: la copia c'è già
    if (Video::isPrepared (cache))
        picture().cuts = Video::readCuts (cache);
    else
        startPreparation();

    if (onLayoutChanged != nullptr)
        onLayoutChanged();

    repaint();
}

void PictureLane::showFolder (const juce::File& cacheFolder)
{
    if (cacheFolder != shownFolder)
    {
        shownFolder = cacheFolder;
        thumbnails.setFolder (cacheFolder);
    }
}

void PictureLane::refresh()
{
    if (preparation != nullptr && preparingFile == picture().file)
        return; // la sta già preparando

    preparation.reset();
    problem.clear();

    if (picture().isEmpty())
    {
        showFolder ({});
        return;
    }

    const auto cache = Video::cacheFolderFor (picture().file);
    showFolder (cache);

    if (! picture().file.existsAsFile())
        problem = "File not found: " + picture().file.getFileName();
    else if (Video::isPrepared (cache))
        picture().cuts = Video::readCuts (cache);
    else if (! Video::isAvailable())
        problem = "FFmpeg is needed: right-click";
    else
        startPreparation();

    repaint();
}

void PictureLane::startPreparation()
{
    preparingFile = picture().file;
    preparation = std::make_unique<Video::Preparation> (picture().file, picture().info,
                                                        [safeThis = juce::Component::SafePointer<PictureLane> (this),
                                                         file = picture().file] (bool ok, const juce::String& error)
    {
        // Arriva dopo: se nel frattempo il video è cambiato, non serve più
        if (safeThis != nullptr && safeThis->picture().file == file)
            safeThis->prepared (ok, error);
    });

}

void PictureLane::importAudio()
{
    const auto& pic = picture();

    if (pic.isEmpty())
        return;

    if (! pic.info.hasAudio)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "No audio", "\"" + pic.file.getFileName() + "\" has no audio.");
        return;
    }

    if (! Video::isAvailable())
    {
        Video::showMissingWindow (this, [safeThis = juce::Component::SafePointer<PictureLane> (this)] { if (safeThis != nullptr) safeThis->importAudio(); });
        return;
    }

    // FFmpeg estrae l'audio (una volta: poi c'è già) e lo legge, in un thread; poi la traccia nuova
    juce::MouseCursor::showWaitCursor();
    gettingAudio = true;
    repaint();

    juce::Thread::launch ([safeThis = juce::Component::SafePointer<PictureLane> (this), video = pic.file]
    {
        const auto wav = Video::guideAudioFile (video);
        juce::String error;
        std::shared_ptr<const AudioSample> sample;

        if (wav.existsAsFile() || Video::extractAudio (video, wav, &error))
        {
            juce::AudioFormatManager formats;
            AudioSample::registerFormats (formats);
            sample = AudioSample::load (wav, formats, &error);
        }

        juce::MessageManager::callAsync ([safeThis, video, sample, error]
        {
            juce::MouseCursor::hideWaitCursor();

            if (safeThis == nullptr)
                return;

            safeThis->gettingAudio = false;
            safeThis->repaint();

            if (sample == nullptr)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Audio not imported", error);
                return;
            }

            if (safeThis->picture().file == video && safeThis->onGuideAudioReady != nullptr)
                safeThis->onGuideAudioReady (sample);
        });
    });
}

void PictureLane::prepared (bool ok, const juce::String& error)
{
    preparation.reset();

    if (ok)
    {
        picture().cuts = Video::readCuts (Video::cacheFolderFor (picture().file));
        shownFolder = juce::File();
        showFolder (Video::cacheFolderFor (picture().file)); // da capo: via i buchi chiesti mentre si preparava
        problem.clear();
    }
    else if (error.isNotEmpty())
    {
        problem = error;
    }

    repaint();
}

void PictureLane::timerCallback()
{
    if (preparation != nullptr)
        repaint(); // la barra della preparazione, e i fotogrammi che arrivano

    // La traccia guida segue il video: se è cambiato il BPM, dove comincia il video o il montaggio
    if (! picture().isEmpty() && dragging.piece < 0 && guideSignature() != alignedSignature)
        alignGuide();
}

juce::String PictureLane::guideSignature() const
{
    const auto& pic = engine.picture;
    juce::String text;

    for (const auto& point : engine.transport.getTempoMap()->getPoints())
        text << point.beat << ":" << point.bpm << ":" << (int) point.ramp << ",";

    for (const auto& piece : pic.effectivePieces())
        text << "|" << piece.in << ":" << piece.out << ":" << piece.at << ":" << piece.fadeIn << ":" << piece.fadeOut
             << ":" << piece.speed << ":" << (int) piece.guideAudio;

    return text;
}

bool PictureLane::alignGuide()
{
    alignedSignature = guideSignature();
    const auto pieces = picture().effectivePieces();

    // La traccia con le clip guida: una clip per pezzo del montaggio, dallo stesso punto del suo audio, con le stesse
    // dissolvenze (nelle dissolvenze incrociate le due clip si incrociano anche loro)
    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        auto& track = engine.getTrack (i);

        if (! track.isAudio)
            continue;

        auto clips = track.midi.getClips();
        const auto guide = std::find_if (clips.begin(), clips.end(), [] (const Clip& c) { return c.isAudio() && c.name == Video::guideClipName; });

        if (guide == clips.end())
            continue;

        const auto model = *guide;
        clips.erase (std::remove_if (clips.begin(), clips.end(), [] (const Clip& c) { return c.isAudio() && c.name == Video::guideClipName; }),
                     clips.end());

        const auto audioSeconds = model.audio != nullptr ? model.audio->lengthInSeconds() : picture().info.durationSeconds;

        for (size_t k = 0; k < pieces.size(); ++k)
        {
            const auto& piece = pieces[k];
            auto overlapAfter = 0.0;

            if (! piece.guideAudio)
                continue; // l'audio guida di questo pezzo tace

            for (size_t next = k + 1; next < pieces.size(); ++next)
                overlapAfter = std::max (overlapAfter, piece.end() - pieces[next].at);

            // La clip suona in secondi dal suo inizio (anche se il tempo del brano cambia sotto): i battiti vengono dai
            // secondi del pezzo. offset e giro sono in battiti al tempo dove comincia. Un pezzo a un'altra velocità: il
            // file "suona" a quel tempo / velocità, e il time-stretch lo porta al tempo del brano (rallentato o
            // accelerato, la stessa intonazione)
            const auto start = beatAt (piece.at);
            const auto end = beatAt (piece.end());
            const auto fileBpm = engine.transport.tempoAt (start) / piece.speed;
            const auto fileSecondsPerBeat = 60.0 / fileBpm;
            const auto fadeOut = std::max (piece.fadeOut, juce::jlimit (0.0, piece.length(), overlapAfter));
            auto clip = model;
            clip.id = newClipId();
            clip.start = start;
            clip.offset = piece.in / fileSecondsPerBeat;
            clip.length = std::max (1.0 / 64.0, end - start);
            clip.loopLength = std::max (clip.length, audioSeconds / fileSecondsPerBeat);
            clip.fadeIn = beatAt (piece.at + picture().effectiveFadeIn (pieces, k)) - start;
            clip.fadeOut = end - beatAt (piece.end() - fadeOut);
            clip.fileBpm = fileBpm;
            clip.followTempo = ! piece.isNormalSpeed();
            clips.push_back (clip);
        }

        track.midi.setClips (std::move (clips));
        return true;
    }

    return false;
}

//==============================================================================
// Il montaggio

juce::Rectangle<float> PictureLane::pieceArea (const Video::Piece& piece) const
{
    const auto left = xForSeconds (piece.at), right = xForSeconds (piece.end());
    return { left, 4.0f, right - left, (float) getHeight() - 8.0f };
}

PictureLane::Hit PictureLane::hitAt (juce::Point<float> position) const
{
    const auto pieces = engine.picture.effectivePieces();
    // Dall'alto: i pezzi che cominciano dopo stanno sopra
    for (int i = (int) pieces.size() - 1; i >= 0; --i)
    {
        const auto& piece = pieces[(size_t) i];
        const auto area = pieceArea (piece);

        if (! area.expanded (4.0f, 0.0f).contains (position))
            continue;

        // Le maniglie delle dissolvenze: i quadratini in alto
        const auto fadeInX = xForSeconds (piece.at + piece.fadeIn);
        const auto fadeOutX = xForSeconds (piece.end() - piece.fadeOut);

        if (position.y < area.getY() + 10.0f)
        {
            if (std::abs (position.x - fadeInX) < 6.0f && position.x < area.getCentreX())
                return { i, Part::fadeIn };

            if (std::abs (position.x - fadeOutX) < 6.0f && position.x >= area.getCentreX())
                return { i, Part::fadeOut };
        }

        if (area.getWidth() > 16.0f)
        {
            if (std::abs (position.x - area.getX()) < 5.0f)
                return { i, Part::leftEdge };

            if (std::abs (position.x - area.getRight()) < 5.0f)
                return { i, Part::rightEdge };
        }

        if (area.contains (position))
            return { i, Part::body };
    }

    return {};
}

void PictureLane::remember()
{
    undoStack.push_back (picture());
    redoStack.clear();

    if (undoStack.size() > 100)
        undoStack.erase (undoStack.begin());
}

void PictureLane::edit (std::vector<Video::Piece> pieces)
{
    remember();
    picture().pieces = std::move (pieces);
    picture().tidy();
    selected = juce::jlimit (-1, (int) picture().effectivePieces().size() - 1, selected);
    repaint();
}

void PictureLane::undo()
{
    if (undoStack.empty())
        return;

    redoStack.push_back (picture());
    picture() = undoStack.back();
    undoStack.pop_back();
    selected = -1;
    repaint();
}

void PictureLane::redo()
{
    if (redoStack.empty())
        return;

    undoStack.push_back (picture());
    picture() = redoStack.back();
    redoStack.pop_back();
    selected = -1;
    repaint();
}

bool PictureLane::splitAt (double songSeconds)
{
    auto pieces = picture().effectivePieces();
    const auto minimum = picture().info.fps > 0.0 ? 1.0 / picture().info.fps : 0.04;

    // Il pezzo più in alto che c'è lì (non troppo vicino ai bordi)
    for (int i = (int) pieces.size() - 1; i >= 0; --i)
    {
        auto& piece = pieces[(size_t) i];

        if (songSeconds <= piece.at + minimum || songSeconds >= piece.end() - minimum)
            continue;

        // Al fotogramma: il taglio cade sempre fra due fotogrammi
        const auto fps = std::max (1.0, picture().info.fps);
        const auto cut = piece.in + std::round ((songSeconds - piece.at) * piece.speed * fps) / fps;

        Video::Piece after { cut, piece.out, piece.at + (cut - piece.in) / piece.speed, 0.0, piece.fadeOut, piece.speed, piece.guideAudio };
        piece.out = cut;
        piece.fadeOut = 0.0;
        pieces.insert (pieces.begin() + i + 1, after);
        selected = i + 1;
        edit (std::move (pieces));
        return true;
    }

    return false;
}

//==============================================================================
// La barretta degli attrezzi

void PictureLane::resized()
{
    // In basso nell'intestazione, uno accanto all'altro
    const auto size = std::min (20, (headerWidth - 12) / (int) tools.size() - 2);
    auto x = 8;

    for (auto& tool : tools)
    {
        tool->setBounds (x, getHeight() - size - 6, size, size);
        x += size + 2;
    }

    if (! resizing)
        thumbnails.setHeight (std::max (8, getHeight() - 8));
}

int PictureLane::targetPiece() const
{
    const auto pieces = engine.picture.effectivePieces();

    if (juce::isPositiveAndBelow (selected, (int) pieces.size()))
        return selected;

    const auto playhead = getPlayhead != nullptr ? getPlayhead() : -1.0;
    const auto seconds = secondsAt (playhead);

    for (int i = (int) pieces.size() - 1; i >= 0; --i)
        if (seconds >= pieces[(size_t) i].at && seconds < pieces[(size_t) i].end())
            return i;

    return pieces.size() == 1 ? 0 : -1;
}

void PictureLane::use (Action action)
{
    if (picture().isEmpty())
        return;

    if (action == Action::monitor)
    {
        if (onShowMonitor != nullptr)
            onShowMonitor();

        return;
    }

    if (! editable())
        return;

    if (action == Action::undo) { undo(); return; }
    if (action == Action::redo) { redo(); return; }

    const auto tell = [this] (const juce::String& what)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Picture", what, {}, this);
    };

    if (action == Action::split)
    {
        const auto playhead = getPlayhead != nullptr ? getPlayhead() : -1.0;

        if (playhead < 0.0 || ! splitAt (secondsAt (playhead)))
            tell ("Put the playhead on the video where you want to cut (click the ruler there), then press the scissors.");

        return;
    }

    const auto piece = targetPiece();
    auto pieces = picture().effectivePieces();

    if (piece < 0)
    {
        tell ("Click a piece of the video first (or put the playhead on it).");
        return;
    }

    auto& chosen = pieces[(size_t) piece];
    selected = piece;

    switch (action)
    {
        case Action::fadeIn:
            chosen.fadeIn = chosen.fadeIn > 0.0 ? 0.0 : std::min (1.0, chosen.length() - chosen.fadeOut);
            break;

        case Action::fadeOut:
            chosen.fadeOut = chosen.fadeOut > 0.0 ? 0.0 : std::min (1.0, chosen.length() - chosen.fadeIn);
            break;

        case Action::dissolve:
            if (piece + 1 >= (int) pieces.size())
            {
                tell ("A dissolve needs a piece after this one: cut the video first (the scissors).");
                return;
            }

            chosen.out = std::min (picture().info.durationSeconds, chosen.sourceAt (pieces[(size_t) piece + 1].at - chosen.at + 1.0));
            chosen.fadeOut = 0.0;
            break;

        case Action::speed:
            repaint();
            speedMenu (piece).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tools[(size_t) Action::speed].get()));
            return;

        case Action::remove:
            if (pieces.size() < 2)
            {
                tell ("This is the whole video: to take it away, right-click > Remove the video from the song.");
                return;
            }

            pieces.erase (pieces.begin() + piece);
            selected = -1;
            break;

        case Action::split:
        case Action::undo:
        case Action::redo:
        case Action::monitor:
            break;
    }

    edit (std::move (pieces));
}

juce::PopupMenu PictureLane::speedMenu (int piece)
{
    juce::PopupMenu menu;
    const auto pieces = picture().effectivePieces();

    if (! juce::isPositiveAndBelow (piece, (int) pieces.size()))
        return menu;

    const auto& chosen = pieces[(size_t) piece];
    auto known = false;

    for (const auto& [name, speed] : { std::pair { "25%", 0.25 }, std::pair { "50%", 0.5 }, std::pair { "75%", 0.75 },
                                       std::pair { "100% (normal)", 1.0 }, std::pair { "150%", 1.5 }, std::pair { "200%", 2.0 } })
    {
        const auto ticked = std::abs (chosen.speed - speed) < 0.001;
        known = known || ticked;
        menu.addItem (name, editable(), ticked, [this, piece, value = speed] { setSpeed (piece, value); });
    }

    menu.addItem (known ? juce::String ("Other speed...") : "Other speed... (now " + juce::String (juce::roundToInt (chosen.speed * 100.0)) + "%)",
                  editable(), ! known, [this, piece] { askSpeed (piece); });
    menu.addSeparator();

    const auto setGuide = [this, piece] (bool on)
    {
        auto all = picture().effectivePieces();

        if (juce::isPositiveAndBelow (piece, (int) all.size()))
        {
            all[(size_t) piece].guideAudio = on;
            edit (std::move (all));
        }
    };

    menu.addItem ("Guide audio follows (same pitch)", editable(), chosen.guideAudio, [setGuide] { setGuide (true); });
    menu.addItem ("Guide audio silent on this piece", editable(), ! chosen.guideAudio, [setGuide] { setGuide (false); });
    return menu;
}

// Il pezzo comincia dove era e mostra le stesse immagini, più lento (più lungo) o più veloce (più corto)
void PictureLane::setSpeed (int piece, double speed)
{
    auto all = picture().effectivePieces();

    if (! juce::isPositiveAndBelow (piece, (int) all.size()))
        return;

    auto& chosen = all[(size_t) piece];
    chosen.speed = juce::jlimit (Video::Piece::minimumSpeed, Video::Piece::maximumSpeed, speed);
    chosen.fadeIn = std::min (chosen.fadeIn, chosen.length());
    chosen.fadeOut = std::min (chosen.fadeOut, chosen.length() - chosen.fadeIn);
    selected = piece;
    edit (std::move (all));
}

void PictureLane::askSpeed (int piece)
{
    const auto pieces = picture().effectivePieces();

    if (! juce::isPositiveAndBelow (piece, (int) pieces.size()))
        return;

    speedWindow = std::make_unique<juce::AlertWindow> ("Speed of the piece", "From 10% (very slow) to 400% (four times faster). 100% is normal:",
                                                       juce::MessageBoxIconType::NoIcon, this);
    speedWindow->addTextEditor ("speed", juce::String (juce::roundToInt (pieces[(size_t) piece].speed * 100.0)), "Speed (%)");
    speedWindow->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    speedWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    speedWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this, piece] (int result)
    {
        const auto text = speedWindow != nullptr ? speedWindow->getTextEditorContents ("speed") : juce::String();
        speedWindow.reset();
        const auto percent = text.retainCharacters ("0123456789.,").replaceCharacter (',', '.').getDoubleValue();

        if (result == 1 && percent > 0.0)
            setSpeed (piece, percent / 100.0);
    }));
}

//==============================================================================

void PictureLane::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& pic = picture();

    // A sinistra: il pallino viola, PICTURE, il nome, la misura e i fotogrammi al secondo
    const auto header = bounds.withWidth ((float) headerWidth);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff15121d), header.getX(), 0.0f, SolColours::panel, header.getRight(), 0.0f, false));
    g.fillRect (header);
    g.setColour (SolColours::violet);
    g.fillRect (header.withWidth (2.0f));

    auto text = header.reduced (10.0f, 6.0f);
    auto title = text.removeFromTop (14.0f);
    g.setColour (SolColours::violet.withAlpha (0.35f));
    g.fillEllipse (title.getX() - 1.5f, title.getCentreY() - 5.5f, 11.0f, 11.0f);
    g.setColour (SolColours::violet);
    g.fillEllipse (title.getX() + 1.0f, title.getCentreY() - 3.0f, 6.0f, 6.0f);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("PICTURE", title.withTrimmedLeft (14.0f), juce::Justification::centredLeft, false);

    if (pic.isEdited())
    {
        g.setColour (SolColours::violet);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("EDIT " + juce::String ((int) pic.pieces.size()), title, juce::Justification::centredRight, false);
    }

    g.setFont (juce::FontOptions (10.5f));
    g.setColour (SolColours::textDim);
    g.drawFittedText (pic.file.getFileName(), text.removeFromTop (14.0f).toNearestInt(), juce::Justification::centredLeft, 1);

    if (getHeight() >= 80) // c'è posto anche per la misura, sopra la barretta degli attrezzi
    {
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::plain));
        g.drawText (juce::String (pic.info.width) + juce::String::fromUTF8 ("\xc3\x97") + juce::String (pic.info.height) + "  "
                        + juce::String (pic.info.fps, std::abs (pic.info.fps - std::round (pic.info.fps)) < 0.001 ? 0 : 3) + " fps",
                    text.removeFromTop (13.0f), juce::Justification::centredLeft, false);
    }

    // La pellicola
    const auto lane = bounds.withTrimmedLeft ((float) headerWidth);
    g.setColour (SolColours::window);
    g.fillRect (lane);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, bounds.getRight());
    g.drawVerticalLine (headerWidth - 1, 0.0f, bounds.getBottom());

    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (lane.toNearestInt());

        if (pic.info.fps > 0.0)
            paintPieces (g, lane.withTrimmedTop (4.0f).withTrimmedBottom (4.0f), lane);
    }

    // La preparazione, o quello che non va
    if (preparation != nullptr || problem.isNotEmpty())
    {
        const auto box = lane.withSizeKeepingCentre (std::min (lane.getWidth() - 20.0f, 320.0f), 26.0f).withX (lane.getX() + 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setFont (juce::FontOptions (11.0f));

        if (preparation != nullptr)
        {
            const auto progress = preparation->getProgress();
            const auto bar = box.reduced (8.0f, 0.0f).removeFromBottom (5.0f).translated (0.0f, -4.0f);
            g.setColour (SolColours::outline);
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (SolColours::violet);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * progress), 2.0f);
            g.setColour (SolColours::text);
            g.drawText ((preparation->isFindingCuts() ? juce::String ("Finding the scene cuts") : juce::String ("Preparing the frames")) + "  "
                            + juce::String (juce::roundToInt (progress * 100.0f)) + "%",
                        box.reduced (8.0f, 0.0f).withTrimmedBottom (8.0f), juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour (cutAmber);
            g.drawText (problem, box.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
        }
    }
    else if (gettingAudio)
    {
        const auto box = lane.withSizeKeepingCentre (std::min (lane.getWidth() - 20.0f, 320.0f), 22.0f).withX (lane.getX() + 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (SolColours::text);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Getting the audio of the video...", box.reduced (8.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    // La linea di ascolto
    if (const auto playhead = getPlayhead != nullptr ? getPlayhead() : -1.0; playhead >= 0.0)
    {
        const auto x = (float) headerWidth + view.beatToX (playhead);
        g.setColour (SolColours::violet.withAlpha (0.35f));
        g.fillRect (x - 1.5f, 0.0f, 3.0f, bounds.getHeight());
        g.setColour (juce::Colour (0xffe8e2ff));
        g.fillRect (x - 0.5f, 0.0f, 1.0f, bounds.getHeight());
    }
}

void PictureLane::paintPieces (juce::Graphics& g, juce::Rectangle<float> strip, juce::Rectangle<float> lane)
{
    const auto& pic = picture();
    const auto pieces = pic.effectivePieces();
    const auto aspect = pic.info.height > 0 ? (float) pic.info.width / (float) pic.info.height : 16.0f / 9.0f;
    const auto slot = std::max (12.0f, strip.getHeight() * aspect);
    const auto lastFrame = std::max (0, pic.info.frameCount() - 1);
    auto lastLabel = -1000.0f;

    for (size_t index = 0; index < pieces.size(); ++index)
    {
        const auto& piece = pieces[index];
        const auto area = pieceArea (piece).withY (strip.getY()).withHeight (strip.getHeight());
        const auto shown = area.getIntersection (lane);

        if (shown.isEmpty())
            continue;

        juce::Graphics::ScopedSaveState pieceClip (g);
        g.reduceClipRegion (shown.toNearestInt());
        g.setColour (film);
        g.fillRect (shown);

        // I fotogrammi del pezzo: il primo slot dal suo inizio
        const auto first = std::max (0, (int) std::floor ((shown.getX() - area.getX()) / slot));

        for (auto k = first;; ++k)
        {
            const auto x = area.getX() + (float) k * slot;

            if (x >= shown.getRight())
                break;

            const juce::Rectangle<float> cell (x, area.getY(), slot, area.getHeight());
            const auto t = piece.sourceAt (secondsAtX (x + slot * 0.5f) - piece.at);
            const auto frame = juce::jlimit (0, lastFrame, (int) std::floor (std::min (t, piece.out) * pic.info.fps));
            const auto image = problem.isEmpty() ? thumbnails.get (frame) : juce::Image();

            // Una pellicola continua: i fotogrammi uno attaccato all'altro, senza righe in mezzo
            if (image.isValid())
                g.drawImage (image, cell, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
            else
            {
                g.setGradientFill (SolColours::verticalShade (juce::Colour (0xff15151c), cell, 0.1f));
                g.fillRect (cell);
            }
        }

        // I tagli di scena dentro il pezzo
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::bold));

        for (size_t c = 0; c < pic.cuts.size(); ++c)
        {
            if (pic.cuts[c] < piece.in || pic.cuts[c] >= piece.out)
                continue;

            const auto x = xForSeconds (piece.at + (pic.cuts[c] - piece.in) / piece.speed);
            g.setColour (cutAmber.withAlpha (0.35f));
            g.fillRect (x - 2.0f, area.getY(), 5.0f, area.getHeight());
            g.setColour (cutAmber);
            g.fillRect (x - 0.75f, area.getY(), 1.5f, area.getHeight());

            if (x - lastLabel > 52.0f)
            {
                const juce::Rectangle<float> label (x + 3.0f, area.getBottom() - 14.0f, 46.0f, 12.0f);
                g.setColour (juce::Colours::black.withAlpha (0.7f));
                g.fillRect (label);
                g.setColour (cutAmber);
                g.drawText ("CUT " + juce::String ((int) c + 1), label, juce::Justification::centred, false);
                lastLabel = x;
            }
        }

        // Le dissolvenze: il nero che sale verso il bordo, e la linea dall'angolo alla maniglia
        const auto fadeIn = xForSeconds (piece.at + pic.effectiveFadeIn (pieces, index)) - area.getX();
        const auto fadeOut = area.getRight() - xForSeconds (piece.end() - piece.fadeOut);

        if (fadeIn > 0.5f)
        {
            const auto zone = area.withWidth (fadeIn);
            g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.8f), zone.getX(), 0.0f, juce::Colours::transparentBlack, zone.getRight(), 0.0f, false));
            g.fillRect (zone);
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawLine (zone.getX(), zone.getBottom(), zone.getRight(), zone.getY(), 1.2f);
        }

        if (fadeOut > 0.5f)
        {
            const auto zone = area.withLeft (area.getRight() - fadeOut);
            g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, zone.getX(), 0.0f, juce::Colours::black.withAlpha (0.8f), zone.getRight(), 0.0f, false));
            g.fillRect (zone);
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawLine (zone.getX(), zone.getY(), zone.getRight(), zone.getBottom(), 1.2f);
        }

        // La dissolvenza incrociata con il pezzo prima: la X viola nel tratto in comune
        for (size_t before = 0; before < index; ++before)
        {
            const auto overlapEnd = std::min (pieces[before].end(), piece.end());

            if (overlapEnd <= piece.at)
                continue;

            const juce::Rectangle<float> both (xForSeconds (piece.at), area.getY(), xForSeconds (overlapEnd) - xForSeconds (piece.at), area.getHeight());
            g.setColour (SolColours::violet.withAlpha (0.25f));
            g.fillRect (both);
            g.setColour (SolColours::violet);
            g.drawLine (both.getX(), both.getY(), both.getRight(), both.getBottom(), 1.5f);
            g.drawLine (both.getX(), both.getBottom(), both.getRight(), both.getY(), 1.5f);
        }

        // La velocità, in alto a destra (e se l'audio guida tace)
        if (! piece.isNormalSpeed() || ! piece.guideAudio)
        {
            // Su un pezzo corto la scritta si accorcia (prima via "no guide"), o non c'è
            const auto percent = piece.isNormalSpeed() ? juce::String() : juce::String (juce::roundToInt (piece.speed * 100.0)) + "%";
            auto label = percent + (piece.guideAudio ? juce::String() : juce::String (piece.isNormalSpeed() ? "no guide" : juce::String::fromUTF8 (" \xc2\xb7 no guide")));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            auto width = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), label) + 10.0f;

            if (width > area.getWidth() - 8.0f && percent.isNotEmpty())
            {
                label = percent;
                width = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), label) + 10.0f;
            }

            if (width > area.getWidth() - 8.0f)
                label.clear();

            const juce::Rectangle<float> badge (area.getRight() - width - 4.0f, area.getY() + 11.0f, width, 14.0f);

            if (label.isNotEmpty())
            {
                g.setColour (juce::Colour (0xff3a2c52).withAlpha (0.92f));
                g.fillRect (badge);
                g.setColour (SolColours::violet);
                g.drawRect (badge, 1.0f);
                g.setColour (juce::Colour (0xffe9d9ff));
                g.drawText (label, badge, juce::Justification::centred, false);
            }
        }

        // Il contorno (viola se è quello scelto) e le maniglie delle dissolvenze
        const auto isSelected = (int) index == selected;
        g.setColour (isSelected ? SolColours::violet : SolColours::violet.withAlpha (0.45f));
        g.drawRect (area, isSelected ? 2.0f : 1.0f);

        for (const auto handleX : { xForSeconds (piece.at + piece.fadeIn), area.getRight() - fadeOut })
        {
            const juce::Rectangle<float> handle (handleX - 3.5f, area.getY() + 1.0f, 7.0f, 7.0f);
            g.setColour (juce::Colours::black);
            g.fillRect (handle.expanded (1.0f));
            g.setColour (juce::Colours::white);
            g.fillRect (handle);
        }
    }
}

juce::String PictureLane::getTooltip()
{
    const auto& pic = picture();
    const auto position = getMouseXYRelative().toFloat();

    if (position.x < (float) headerWidth)
        return pic.file.getFullPathName() + " (" + pic.info.codec + ", " + Video::timecode (pic.info.durationSeconds, pic.info.fps) + "). Right-click: options";

    const auto hit = hitAt (position);

    switch (hit.part)
    {
        case Part::fadeIn:    return "Drag: the fade from black at the start of this piece";
        case Part::fadeOut:   return "Drag: the fade to black at the end of this piece";
        case Part::leftEdge:  return "Drag: trim the start of this piece";
        case Part::rightEdge: return "Drag: trim the end of this piece. Alt + drag: its speed (longer = slow motion)";
        case Part::body:
        case Part::none:      break;
    }

    const auto songSeconds = secondsAtX (position.x);

    if (const auto frame = pic.frameAt (songSeconds); frame >= 0)
        return Video::timecode (songSeconds - pic.startSeconds, pic.info.fps) + "  (frame " + juce::String (frame)
               + "). Drag: move the piece (Shift: to the beat). Double-click: the monitor. Right-click: split, fades, delete...";

    return "Right-click: options";
}

//==============================================================================

void PictureLane::mouseMove (const juce::MouseEvent& event)
{
    if (event.y >= getHeight() - 5)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor); // il bordo in basso: l'altezza della corsia
        return;
    }

    const auto hit = hitAt (event.position);
    setMouseCursor (hit.part == Part::leftEdge || hit.part == Part::rightEdge ? juce::MouseCursor::LeftRightResizeCursor
                    : hit.part == Part::fadeIn || hit.part == Part::fadeOut   ? juce::MouseCursor::PointingHandCursor
                    : hit.part == Part::body                                  ? juce::MouseCursor::DraggingHandCursor
                                                                              : juce::MouseCursor::NormalCursor);
}

void PictureLane::mouseDown (const juce::MouseEvent& event)
{
    dragging = {};

    // Il bordo in basso si tira, come quello delle tracce
    if (event.y >= getHeight() - 5 && ! event.mods.isPopupMenu())
    {
        resizing = true;
        resizeStart = getHeight();
        return;
    }

    if (event.x < headerWidth)
    {
        if (event.mods.isPopupMenu())
            showMenu();

        return;
    }

    const auto hit = hitAt (event.position);
    selected = hit.piece;
    repaint();

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    if (! editable() || hit.piece < 0)
        return;

    dragging = hit;
    dragBefore = picture().effectivePieces();
    dragUndo = picture();
    dragMoved = false;
}

void PictureLane::mouseDrag (const juce::MouseEvent& event)
{
    if (resizing)
    {
        picture().laneHeight = juce::jlimit (minimumHeight, maximumHeight, resizeStart + event.getDistanceFromDragStartY());

        if (onLayoutChanged != nullptr)
            onLayoutChanged();

        return;
    }

    if (dragging.piece < 0 || dragging.piece >= (int) dragBefore.size())
        return;

    const auto moved = secondsAtX ((float) event.getMouseDownX() + (float) event.getDistanceFromDragStartX()) - secondsAtX ((float) event.getMouseDownX());

    if (! dragMoved && event.getDistanceFromDragStart() < 3)
        return;

    dragMoved = true;
    auto pieces = dragBefore;
    auto& piece = pieces[(size_t) dragging.piece];
    const auto& original = dragBefore[(size_t) dragging.piece];
    const auto minimum = picture().info.fps > 0.0 ? 1.0 / picture().info.fps : 0.04;
    const auto snap = [this, &event] (double seconds)
    {
        return event.mods.isShiftDown() ? secondsAt (std::round (beatAt (seconds))) : seconds;
    };

    switch (dragging.part)
    {
        case Part::body:
            piece.at = std::max (0.0, snap (original.at + moved));
            break;

        case Part::leftEdge:
        {
            // L'inizio del pezzo: si toglie (o si rimette) dall'inizio, il resto resta dov'è
            const auto at = snap (original.at + moved);
            const auto in = juce::jlimit (0.0, original.out - minimum, original.in + (at - original.at) * original.speed);
            piece.in = in;
            piece.at = original.at + (in - original.in) / original.speed;
            break;
        }

        case Part::rightEdge:
        {
            const auto end = snap (original.end() + moved);

            // Con Alt il pezzo si stira: più lungo = più lento, più corto = più veloce (le immagini sono le stesse)
            if (event.mods.isAltDown())
            {
                const auto length = std::max (minimum, end - original.at);
                piece.speed = juce::jlimit (Video::Piece::minimumSpeed, Video::Piece::maximumSpeed, original.sourceLength() / length);
                piece.fadeIn = std::min (piece.fadeIn, piece.length());
                piece.fadeOut = std::min (piece.fadeOut, piece.length() - piece.fadeIn);
                break;
            }

            piece.out = juce::jlimit (original.in + minimum, picture().info.durationSeconds, original.out + (end - original.end()) * original.speed);
            break;
        }

        case Part::fadeIn:
            piece.fadeIn = juce::jlimit (0.0, piece.length() - piece.fadeOut, original.fadeIn + moved);
            break;

        case Part::fadeOut:
            piece.fadeOut = juce::jlimit (0.0, piece.length() - piece.fadeIn, original.fadeOut - moved);
            break;

        case Part::none:
            break;
    }

    picture().pieces = std::move (pieces); // in ordine e "tidy" solo alla fine: il pezzo trascinato resta quello
    repaint();
}

void PictureLane::mouseUp (const juce::MouseEvent&)
{
    if (resizing)
    {
        resizing = false;
        thumbnails.setHeight (std::max (8, getHeight() - 8)); // i fotogrammi della misura nuova
        repaint();
        return;
    }

    if (dragging.piece >= 0 && dragMoved)
    {
        undoStack.push_back (dragUndo);
        redoStack.clear();
        const auto moving = picture().pieces[(size_t) dragging.piece];
        picture().tidy();

        // Il pezzo trascinato resta quello scelto anche se è cambiato di posto
        const auto pieces = picture().effectivePieces();

        for (int i = 0; i < (int) pieces.size(); ++i)
            if (std::abs (pieces[(size_t) i].at - moving.at) < 1.0e-9 && std::abs (pieces[(size_t) i].in - moving.in) < 1.0e-9)
                selected = i;
    }
    else if (dragging.piece >= 0 && ! picture().isEdited())
    {
        picture().pieces.clear(); // un clic senza trascinare: niente montaggio
    }

    dragging = {};
    repaint();
}

void PictureLane::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onShowMonitor != nullptr)
        onShowMonitor();
}

void PictureLane::showMenu()
{
    const auto& pic = picture();
    const auto startBar = beatAt (pic.startSeconds) / Transport::beatsPerBar + 1.0;
    const auto playhead = getPlayhead != nullptr ? getPlayhead() : -1.0;
    const auto cue = engine.transport.getCue();
    const auto mouseSeconds = secondsAtX ((float) getMouseXYRelative().x);
    const auto pieces = pic.effectivePieces();
    const auto piece = juce::isPositiveAndBelow (selected, (int) pieces.size()) ? selected : -1;

    // Tutto il video (tutti i pezzi insieme) comincia in quel punto
    const auto moveAllTo = [this] (double seconds)
    {
        auto all = picture().effectivePieces();
        const auto shift = seconds - picture().startSeconds;

        for (auto& each : all)
            each.at += shift;

        edit (std::move (all));
    };

    juce::PopupMenu menu, start;

    // Su un taglio (fase 3 del tempo): far cadere lì la battuta più vicina
    const auto mouseX = (float) getMouseXYRelative().x;

    for (auto cut : CutLanding::cutsOnSong (pic))
    {
        if (std::abs (xForSeconds (cut) - mouseX) <= 5.0f)
        {
            const auto tempo = engine.transport.getTempoMap();
            CutLanding::addToMenu (menu, *tempo, cut, CutLanding::nearestBar (*tempo, cut), editable(),
                                   [this] (std::vector<TempoMap::Point> points) { if (onSetTempo != nullptr) onSetTempo (std::move (points)); });
            break;
        }
    }

    menu.addSectionHeader (pic.file.getFileName() + " - starts at bar " + juce::String (startBar, juce::exactlyEqual (startBar, std::floor (startBar)) ? 0 : 2));

    start.addItem ("At the start of the song (bar 1)", editable(), juce::exactlyEqual (pic.startSeconds, 0.0), [moveAllTo] { moveAllTo (0.0); });
    start.addItem ("Where Play starts (bar " + juce::String (cue / Transport::beatsPerBar + 1.0, 2) + ")", editable(), false,
                   [this, moveAllTo, cue] { moveAllTo (secondsAt (cue)); });

    if (playhead >= 0.0)
        start.addItem ("At the playhead", editable(), false, [this, moveAllTo, playhead] { moveAllTo (secondsAt (playhead)); });

    // Il montaggio: il pezzo scelto (quello cliccato)
    if (piece >= 0)
    {
        const auto& chosen = pieces[(size_t) piece];
        menu.addSectionHeader ("Piece " + juce::String (piece + 1) + " of " + juce::String ((int) pieces.size()) + "  ("
                               + Video::timecode (chosen.length(), pic.info.fps) + ")");
        menu.addItem ("Split here", editable(), false, [this, mouseSeconds] { splitAt (mouseSeconds); });

        if (playhead >= 0.0)
            menu.addItem ("Split at the playhead", editable(), false, [this, playhead] { splitAt (secondsAt (playhead)); });

        juce::PopupMenu fadeIn, fadeOut, dissolve;

        for (auto seconds : { 0.0, 0.25, 0.5, 1.0, 2.0 })
        {
            const auto name = seconds <= 0.0 ? juce::String ("None") : juce::String (seconds) + " s";
            fadeIn.addItem (name, editable() && seconds < chosen.length(), std::abs (chosen.fadeIn - seconds) < 0.005, [this, piece, seconds]
            {
                auto all = picture().effectivePieces();
                all[(size_t) piece].fadeIn = seconds;
                edit (std::move (all));
            });
            fadeOut.addItem (name, editable() && seconds < chosen.length(), std::abs (chosen.fadeOut - seconds) < 0.005, [this, piece, seconds]
            {
                auto all = picture().effectivePieces();
                all[(size_t) piece].fadeOut = seconds;
                edit (std::move (all));
            });

            // La dissolvenza incrociata nel pezzo dopo: questo pezzo si allunga sotto l'inizio del prossimo
            if (seconds > 0.0 && piece + 1 < (int) pieces.size())
                dissolve.addItem (name, editable() && chosen.out + seconds * chosen.speed <= pic.info.durationSeconds + 1.0e-6, false, [this, piece, seconds]
                {
                    auto all = picture().effectivePieces();
                    auto& current = all[(size_t) piece];
                    current.out = std::min (picture().info.durationSeconds, current.sourceAt (all[(size_t) piece + 1].at - current.at + seconds));
                    current.fadeOut = 0.0;
                    edit (std::move (all));
                });
        }

        menu.addSubMenu ("Fade in (from black)", fadeIn);
        menu.addSubMenu ("Fade out (to black)", fadeOut);

        if (piece + 1 < (int) pieces.size())
            menu.addSubMenu ("Dissolve into the next piece", dissolve);

        menu.addSubMenu ("Speed (" + juce::String (juce::roundToInt (chosen.speed * 100.0)) + "%)", speedMenu (piece), editable());

        menu.addItem ("Delete this piece", editable() && pieces.size() > 1, false, [this, piece]
        {
            auto all = picture().effectivePieces();
            all.erase (all.begin() + piece);
            selected = -1;
            edit (std::move (all));
        });
        menu.addItem ("Back to the whole video", editable() && pic.isEdited(), false, [this]
        {
            remember();
            picture().pieces.clear();
            selected = -1;
            repaint();
        });
    }

    menu.addItem ("Undo", ! undoStack.empty(), false, [this] { undo(); });
    menu.addItem ("Redo", ! redoStack.empty(), false, [this] { redo(); });
    menu.addSeparator();
    menu.addItem ("Show the monitor", [this] { if (onShowMonitor != nullptr) onShowMonitor(); });
    menu.addItem ("Import its audio as a guide track", editable() && pic.info.hasAudio && ! gettingAudio, false, [this] { importAudio(); });
    menu.addItem ("Export video with the mix...", editable() && preparation == nullptr, false, [this] { if (onExportRequested != nullptr) onExportRequested(); });
    menu.addSeparator();
    menu.addItem ("Import another video...", editable(), false, [this] { if (onImportRequested != nullptr) onImportRequested(); });
    menu.addSubMenu ("Start of the video", start);

    if (! Video::isAvailable())
        menu.addItem ("Install FFmpeg...", [this]
        {
            const juce::Component::SafePointer<PictureLane> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
            Video::showMissingWindow (this, [safeThis]
            {
                if (safeThis != nullptr)
                    safeThis->refresh();
            });
        });

    menu.addSeparator();
    menu.addItem ("Hide the picture lane", [this]
    {
        picture().visible = false;

        if (onLayoutChanged != nullptr)
            onLayoutChanged();
    });
    menu.addItem ("Remove the video from the song", editable(), false, [this]
    {
        preparation.reset();
        Video::Picture none;
        none.timecodeRuler = picture().timecodeRuler;
        picture() = none;
        showFolder ({});
        problem.clear();
        undoStack.clear();
        redoStack.clear();

        if (onLayoutChanged != nullptr)
            onLayoutChanged();
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}
