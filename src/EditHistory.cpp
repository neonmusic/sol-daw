#include "EditHistory.h"

#include <algorithm>

void EditHistory::beginEdit (const MidiTrack& track)
{
    addStep ({ { track.getId(), track.getClips(), track.getAutomation() } });
}

void EditHistory::addStep (std::vector<TrackClips> before)
{
    if (before.empty())
        return;

    undoStack.push_back (std::move (before));

    if (undoStack.size() > maxSteps)
        undoStack.erase (undoStack.begin());

    redoStack.clear();
}

void EditHistory::undo()
{
    move (undoStack, redoStack);
}

void EditHistory::redo()
{
    move (redoStack, undoStack);
}

// Rimette i clip del passo e salva quelli attuali nell'altra pila
void EditHistory::move (std::vector<Step>& from, std::vector<Step>& to)
{
    if (from.empty() || findTrack == nullptr)
        return;

    auto step = std::move (from.back());
    from.pop_back();
    Step current;

    for (auto& saved : step)
    {
        if (auto* track = findTrack (saved.trackId))
        {
            current.push_back ({ saved.trackId, track->getClips(),
                                 saved.automation.has_value() ? std::optional<AutomationList> (track->getAutomation()) : std::nullopt });
            track->setClips (std::move (saved.clips));

            if (saved.automation.has_value())
                track->setAutomation (std::move (*saved.automation));
        }
    }

    if (! current.empty())
        to.push_back (std::move (current));
}

void EditHistory::clear()
{
    undoStack.clear();
    redoStack.clear();
}

void EditHistory::forgetTrack (int trackId)
{
    for (auto* stack : { &undoStack, &redoStack })
    {
        for (auto& step : *stack)
            step.erase (std::remove_if (step.begin(), step.end(),
                                        [trackId] (const TrackClips& saved) { return saved.trackId == trackId; }),
                        step.end());

        stack->erase (std::remove_if (stack->begin(), stack->end(), [] (const Step& step) { return step.empty(); }),
                      stack->end());
    }
}
