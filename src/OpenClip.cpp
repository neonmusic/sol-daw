#include "OpenClip.h"
#include "ClipEditing.h"
#include "TrackerGrid.h"

OpenClip::OpenClip (EditHistory& historyToUse)
    : history (historyToUse)
{
}

void OpenClip::open (int newTrackId, int newClipId)
{
    trackId = newTrackId;
    clipId = newClipId;
}

void OpenClip::close()
{
    trackId = -1;
    clipId = -1;
}

MidiTrack* OpenClip::getTrack() const
{
    return history.findTrack != nullptr && trackId >= 0 ? history.findTrack (trackId) : nullptr;
}

const Clip* OpenClip::getClip() const
{
    auto* track = getTrack();
    return track != nullptr ? track->findClip (clipId) : nullptr;
}

const NoteList& OpenClip::getNotes() const
{
    static const NoteList none;
    const auto* clip = getClip();
    return clip != nullptr ? clip->notes : none;
}

void OpenClip::setNotes (NoteList notes)
{
    if (! isOpen())
        return;

    getTrack()->setClipNotes (clipId, std::move (notes));

    if (onNotesChanged != nullptr)
        onNotesChanged();
}

void OpenClip::setLoopLength (double loopLength)
{
    if (! isOpen())
        return;

    auto* track = getTrack();
    track->setClips (ClipEditing::setLoopLength (track->getClips(), clipId, loopLength));

    if (onNotesChanged != nullptr)
        onNotesChanged();
}

void OpenClip::setShowInTracker (bool shouldShowInTracker)
{
    const auto* openClip = getClip();

    if (openClip == nullptr || openClip->showInTracker == shouldShowInTracker)
        return;

    auto* track = getTrack();
    auto clips = track->getClips();

    for (auto& c : clips)
        if (c.id == clipId)
            c.showInTracker = shouldShowInTracker;

    track->setClips (std::move (clips));
}

void OpenClip::toggleColumn (int column, bool solo, double step)
{
    if (getClip() == nullptr || column < 0)
        return;

    auto* track = getTrack();
    auto clips = track->getClips();

    for (auto& c : clips)
    {
        if (c.id != clipId)
            continue;

        TrackerGrid::pinColumns (c.notes, c.loopLength, step);

        auto& columns = solo ? c.soloColumns : c.mutedColumns;

        if (const auto found = std::find (columns.begin(), columns.end(), column); found != columns.end())
            columns.erase (found);
        else
            columns.insert (std::upper_bound (columns.begin(), columns.end(), column), column);
    }

    track->setClips (std::move (clips));

    if (onNotesChanged != nullptr)
        onNotesChanged();
}

void OpenClip::beginEdit()
{
    if (isOpen())
        history.beginEdit (*getTrack());
}

void OpenClip::undo()
{
    history.undo();

    if (onNotesChanged != nullptr)
        onNotesChanged();
}

void OpenClip::redo()
{
    history.redo();

    if (onNotesChanged != nullptr)
        onNotesChanged();
}
