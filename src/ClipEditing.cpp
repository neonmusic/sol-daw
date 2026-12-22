#include "ClipEditing.h"
#include "AudioSample.h"
#include "TimeStretch.h"
#include "Transport.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace
{
    constexpr double bar = Transport::beatsPerBar;

    // Lo spazio libero tra i clip attorno a beat: dalla fine del clip prima all'inizio di quello dopo
    std::pair<double, double> freeSpaceAround (const ClipList& clips, double beat)
    {
        auto from = 0.0;
        auto to = std::numeric_limits<double>::infinity();

        for (const auto& clip : clips)
        {
            if (clip.end() <= beat)
                from = std::max (from, clip.end());
            else if (clip.start > beat)
                to = std::min (to, clip.start);
        }

        return { from, to };
    }

    bool isInsideAClip (const ClipList& clips, double beat)
    {
        return std::any_of (clips.begin(), clips.end(), [beat] (const Clip& clip) { return clip.contains (beat); });
    }
}

namespace ClipEditing
{

std::optional<Clip> makeEmptyClip (const ClipList& clips, double beat, double lengthBeats)
{
    beat = std::max (0.0, beat);

    if (isInsideAClip (clips, beat))
        return std::nullopt;

    const auto [from, to] = freeSpaceAround (clips, beat);

    Clip clip;
    clip.id = newClipId();
    clip.start = std::max (from, std::floor (beat / bar) * bar);
    clip.length = std::min (lengthBeats, to - clip.start);
    clip.loopLength = clip.length;
    return clip;
}

ClipList addRecordedNotes (ClipList clips, const NoteList& recorded)
{
    // Note che cadono fuori dai clip, raggruppate per spazio libero
    struct Group { double from, to, firstStart, lastEnd; NoteList notes; };
    std::map<double, Group> groups;

    for (auto note : recorded)
    {
        note.selected = true;

        auto target = std::find_if (clips.begin(), clips.end(), [&note] (const Clip& clip) { return clip.contains (note.start); });

        if (target != clips.end())
        {
            note.start = target->toClipTime (note.start);
            target->notes.push_back (note);
            continue;
        }

        const auto [from, to] = freeSpaceAround (clips, note.start);
        auto& group = groups.try_emplace (from, Group { from, to, note.start, note.end(), {} }).first->second;
        group.firstStart = std::min (group.firstStart, note.start);
        group.lastEnd = std::max (group.lastEnd, note.end());
        group.notes.push_back (note);
    }

    for (auto& [from, group] : groups)
    {
        Clip clip;
        clip.id = newClipId();
        clip.start = std::max (group.from, std::floor (group.firstStart / bar) * bar);

        auto end = std::min (group.to, std::ceil (group.lastEnd / bar - 1.0e-9) * bar);

        if (end <= clip.start)
            end = std::min (group.to, clip.start + bar);

        clip.length = end - clip.start;
        clip.loopLength = clip.length;

        for (auto note : group.notes)
        {
            note.start -= clip.start;
            clip.notes.push_back (note);
        }

        clips.push_back (std::move (clip));
    }

    return clips;
}

ClipList placeClip (ClipList clips, Clip clip)
{
    constexpr double tolerance = 1.0e-9;
    const auto from = clip.start;
    const auto to = clip.end();
    ClipList result;

    for (auto& other : clips)
    {
        if (other.end() <= from + tolerance || other.start >= to - tolerance)
        {
            result.push_back (std::move (other)); // non si toccano
            continue;
        }

        const auto keepsLeft = other.start < from - tolerance;

        if (keepsLeft)
        {
            auto left = other;
            left.length = from - other.start;
            result.push_back (std::move (left));
        }

        if (other.end() > to + tolerance)
        {
            auto right = withStart (other, to);

            if (keepsLeft)
                right.id = newClipId(); // il clip coperto nel mezzo diventa due clip

            result.push_back (std::move (right));
        }
    }

    result.push_back (std::move (clip));
    return result;
}

Clip withStart (Clip clip, double newStart)
{
    const auto moved = newStart - clip.start;
    clip.start = newStart;
    clip.length -= moved;
    clip.offset = wrapIntoLoop (clip.offset + moved, clip.loopLength);
    return clip;
}

ClipList paste (ClipList clips, Clip copied, double beat, int newId)
{
    copied.id = newId;
    copied.start = std::max (0.0, beat);
    return placeClip (std::move (clips), std::move (copied));
}

std::pair<double, double> spanOf (const std::vector<Clip>& clips)
{
    if (clips.empty())
        return { 0.0, 0.0 };

    auto from = clips.front().start, to = clips.front().end();

    for (const auto& clip : clips)
    {
        from = std::min (from, clip.start);
        to = std::max (to, clip.end());
    }

    return { from, to };
}

std::vector<std::pair<int, int>> placeCopies (std::map<int, ClipList>& tracks, const std::vector<std::pair<int, Clip>>& clips,
                                              double delta, const std::function<int()>& newId)
{
    std::vector<std::pair<int, int>> copies;

    for (const auto& [trackId, clip] : clips)
    {
        auto copy = clip;
        copy.id = newId();
        copy.start = std::max (0.0, clip.start + delta);
        tracks[trackId] = placeClip (std::move (tracks[trackId]), copy);
        copies.push_back ({ trackId, copy.id });
    }

    return copies;
}

std::pair<Clip, Clip> split (const Clip& clip, double beat, int newId)
{
    auto first = clip;
    first.length = beat - clip.start;
    first.fadeOut = 0.0; // dove si taglia niente dissolvenza (i 3 millesimi ai bordi evitano il clic)
    first.takes.clear(); // un pezzo di un giro non sceglie più fra i giri

    auto second = withStart (clip, beat);
    second.id = newId;
    second.fadeIn = 0.0;
    second.takes.clear();

    return { std::move (first), std::move (second) };
}

ClipList setLoopLength (ClipList clips, int clipId, double loopLength)
{
    const auto* found = find (clips, clipId);

    if (found == nullptr || loopLength <= 0.0)
        return clips;

    auto clip = *found;
    const auto playedOnce = std::abs (clip.length - clip.loopLength) < 1.0e-9;

    clip.loopLength = loopLength;
    clip.offset = wrapIntoLoop (clip.offset, loopLength);

    if (playedOnce)
        clip.length = loopLength;

    return placeClip (without (std::move (clips), clipId), std::move (clip));
}

Clip pieceOf (const Clip& clip, double from, double to, int newId)
{
    auto piece = withStart (clip, std::max (from, clip.start));
    piece.length = std::max (1.0 / 64.0, std::min (to, clip.end()) - piece.start);
    piece.id = newId;
    piece.fadeIn = piece.fadeOut = 0.0;
    piece.takes.clear();
    piece.take = 0;
    return piece;
}

ClipList removeRange (ClipList clips, double from, double to)
{
    constexpr double tiny = 1.0e-9;
    ClipList result;

    for (const auto& clip : clips)
    {
        if (clip.end() <= from + tiny || clip.start >= to - tiny)
        {
            result.push_back (clip);
            continue;
        }

        const auto hasLeft = clip.start < from - tiny;

        if (hasLeft)
            result.push_back (split (clip, from, 0).first);

        if (clip.end() > to + tiny)
            result.push_back (split (clip, to, hasLeft ? newClipId() : clip.id).second);
    }

    return result;
}

ClipList moveAudioClip (const ClipList& clips, int clipId, double newStart)
{
    constexpr double tiny = 1.0e-9;
    const auto* found = find (clips, clipId);

    if (found == nullptr)
        return clips;

    auto moved = *found;
    const auto overlapOf = [] (const Clip& a, const Clip& b) { return std::min (a.end(), b.end()) - std::max (a.start, b.start); };

    // Le dissolvenze incrociate di prima: con chi si sovrapponeva il clip, e di quanto
    std::map<int, double> before;

    for (const auto& other : clips)
        if (other.id != clipId && overlapOf (*found, other) > tiny)
            before[other.id] = overlapOf (*found, other);

    moved.start = std::max (0.0, newStart);
    ClipList result;

    for (auto other : clips)
    {
        if (other.id == clipId)
            continue;

        const auto overlap = overlapOf (moved, other);
        const auto wasCrossfade = before.find (other.id);

        if (overlap <= tiny)
        {
            // Non si toccano più: la dissolvenza incrociata di prima non serve
            if (wasCrossfade != before.end())
            {
                if (other.start < found->start && std::abs (other.fadeOut - wasCrossfade->second) < 1.0e-6)
                    other.fadeOut = 0.0;

                if (other.start > found->start && std::abs (other.fadeIn - wasCrossfade->second) < 1.0e-6)
                    other.fadeIn = 0.0;
            }

            result.push_back (std::move (other));
            continue;
        }

        if (moved.start <= other.start + tiny && moved.end() >= other.end() - tiny)
            continue; // coperto tutto: sparisce

        if (other.start < moved.start - tiny && other.end() > moved.end() + tiny)
        {
            // Il clip spostato sta dentro l'altro: l'altro si divide intorno
            result.push_back (split (other, moved.start, other.id).first);
            result.push_back (split (other, moved.end(), newClipId()).second);
            continue;
        }

        if (other.start < moved.start)
        {
            other.fadeOut = overlap;
            moved.fadeIn = overlap;
        }
        else
        {
            other.fadeIn = overlap;
            moved.fadeOut = overlap;
        }

        result.push_back (std::move (other));
    }

    // I lati del clip spostato che non si sovrappongono più a niente perdono la dissolvenza incrociata di prima
    const auto touchesLeft = std::any_of (result.begin(), result.end(), [&] (const Clip& c) { return c.start < moved.start && overlapOf (moved, c) > tiny; });
    const auto touchesRight = std::any_of (result.begin(), result.end(), [&] (const Clip& c) { return c.start > moved.start && overlapOf (moved, c) > tiny; });

    for (const auto& [id, length] : before)
    {
        const auto* other = find (clips, id);

        if (other == nullptr)
            continue;

        if (other->start < found->start && ! touchesLeft && std::abs (moved.fadeIn - length) < 1.0e-6)
            moved.fadeIn = 0.0;

        if (other->start > found->start && ! touchesRight && std::abs (moved.fadeOut - length) < 1.0e-6)
            moved.fadeOut = 0.0;
    }

    result.push_back (std::move (moved));
    return result;
}

Clip withFileBpm (Clip clip, double newBpm)
{
    if (clip.fileBpm <= 0.0 || newBpm <= 0.0)
        return clip;

    const auto scale = newBpm / clip.fileBpm;
    clip.fileBpm = newBpm;
    clip.loopLength *= scale;
    clip.offset *= scale;
    clip.length *= scale;
    clip.fadeIn *= scale;
    clip.fadeOut *= scale;

    for (auto& take : clip.takes)
    {
        take.offset *= scale;
        take.length *= scale;
    }

    return clip;
}

namespace
{
    // Il campione che suona a quel punto del clip (in battiti dall'inizio del clip).
    // Il suono è quello che il clip fa sentire (stirato, se segue il tempo): un battito dura 60 / bpm secondi
    double filePositionAt (const Clip& clip, const AudioSample& sound, double beatInClip, double bpm)
    {
        return wrapIntoLoop (clip.offset + beatInClip, clip.loopLength) * 60.0 / bpm * sound.sampleRate;
    }
}

std::optional<float> normalizedGainDb (const Clip& clip, double bpm)
{
    const auto sound = TimeStretch::played (clip);

    if (sound == nullptr || bpm <= 0.0)
        return std::nullopt;

    const auto& audio = sound->audio;
    const auto samples = (juce::int64) std::ceil (clip.length * 60.0 / bpm * sound->sampleRate);
    auto loudest = 0.0f;

    for (juce::int64 i = 0; i < samples; ++i)
    {
        const auto position = (int) filePositionAt (clip, *sound, (double) i / sound->sampleRate * bpm / 60.0, bpm);

        if (! juce::isPositiveAndBelow (position, audio.getNumSamples()))
            continue;

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            loudest = std::max (loudest, std::abs (audio.getSample (channel, position)));
    }

    if (loudest < 1.0e-5f)
        return std::nullopt;

    return -0.3f - juce::Decibels::gainToDecibels (loudest);
}

juce::AudioBuffer<float> reversedAudio (const Clip& clip, double bpm)
{
    const auto sound = TimeStretch::played (clip);

    if (sound == nullptr || bpm <= 0.0)
        return {};

    const auto& audio = sound->audio;
    const auto rate = sound->sampleRate;
    const auto samples = (int) std::ceil (clip.length * 60.0 / bpm * rate);
    juce::AudioBuffer<float> reversed (2, std::max (1, samples));
    reversed.clear();

    for (int i = 0; i < samples; ++i)
    {
        const auto position = (int) filePositionAt (clip, *sound, (double) i / rate * bpm / 60.0, bpm);

        if (juce::isPositiveAndBelow (position, audio.getNumSamples()))
            for (int channel = 0; channel < 2; ++channel)
                reversed.setSample (channel, samples - 1 - i, audio.getSample (std::min (channel, audio.getNumChannels() - 1), position));
    }

    return reversed;
}

const Clip* find (const ClipList& clips, int clipId)
{
    for (const auto& clip : clips)
        if (clip.id == clipId)
            return &clip;

    return nullptr;
}

ClipList without (ClipList clips, int clipId)
{
    clips.erase (std::remove_if (clips.begin(), clips.end(), [clipId] (const Clip& clip) { return clip.id == clipId; }),
                 clips.end());
    return clips;
}

std::vector<int> overlapping (const ClipList& clips, double from, double to)
{
    constexpr double tolerance = 1.0e-9;
    std::vector<std::pair<double, int>> found;

    for (const auto& clip : clips)
        if (clip.start < to - tolerance && clip.end() > from + tolerance)
            found.emplace_back (clip.start, clip.id);

    std::sort (found.begin(), found.end());
    std::vector<int> ids;

    for (const auto& [start, id] : found)
        ids.push_back (id);

    return ids;
}

std::vector<int> startingFrom (const ClipList& clips, double beat)
{
    std::vector<std::pair<double, int>> found;

    for (const auto& clip : clips)
        if (clip.start >= beat - 1.0e-9)
            found.emplace_back (clip.start, clip.id);

    std::sort (found.begin(), found.end());
    std::vector<int> ids;

    for (const auto& [start, id] : found)
        ids.push_back (id);

    return ids;
}

ClipList splitAt (ClipList clips, double beat, const std::vector<int>& ids)
{
    constexpr double tolerance = 1.0e-9;
    ClipList result;

    for (auto& clip : clips)
    {
        const auto chosen = ids.empty() || std::find (ids.begin(), ids.end(), clip.id) != ids.end();

        if (chosen && beat > clip.start + tolerance && beat < clip.end() - tolerance)
        {
            auto [first, second] = split (clip, beat, newClipId());
            result.push_back (std::move (first));
            result.push_back (std::move (second));
        }
        else
        {
            result.push_back (std::move (clip));
        }
    }

    return result;
}

ClipList moveClips (ClipList clips, const std::vector<int>& ids, double delta, const std::vector<int>& copyIds)
{
    const auto copying = ! copyIds.empty() && copyIds.size() == ids.size();
    std::vector<Clip> moved;

    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (const auto* clip = find (clips, ids[i]))
        {
            auto copy = *clip;
            copy.start = std::max (0.0, clip->start + delta);

            if (copying)
                copy.id = copyIds[i];

            moved.push_back (std::move (copy));
        }
    }

    if (! copying)
        for (const auto id : ids)
            clips = without (std::move (clips), id);

    std::sort (moved.begin(), moved.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });

    for (auto& clip : moved)
        clips = placeClip (std::move (clips), std::move (clip));

    return clips;
}

ClipList trimClips (ClipList clips, const std::vector<int>& ids, bool fromStart, double delta, double minimumLength)
{
    std::vector<Clip> trimmed;

    for (const auto id : ids)
    {
        const auto* clip = find (clips, id);

        if (clip == nullptr)
            continue;

        const auto shortest = std::min (minimumLength, clip->length);

        if (fromStart)
            trimmed.push_back (withStart (*clip, juce::jlimit (0.0, clip->end() - shortest, clip->start + delta)));
        else
        {
            auto longer = *clip;
            longer.length = std::max (shortest, clip->length + delta);
            trimmed.push_back (std::move (longer));
        }
    }

    for (const auto& clip : trimmed)
        clips = without (std::move (clips), clip.id);

    std::sort (trimmed.begin(), trimmed.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });

    for (auto& clip : trimmed)
        clips = placeClip (std::move (clips), std::move (clip));

    return clips;
}

std::vector<int> toConsolidate (const ClipList& clips, const std::vector<int>& ids)
{
    auto from = std::numeric_limits<double>::infinity(), to = -from;
    auto found = 0;

    for (const auto id : ids)
        if (const auto* clip = find (clips, id))
        {
            from = std::min (from, clip->start);
            to = std::max (to, clip->end());
            ++found;
        }

    if (found < 2)
        return {};

    return overlapping (clips, from, to);
}

namespace
{
    std::pair<double, double> rangeOf (const ClipList& clips, const std::vector<int>& ids)
    {
        auto from = std::numeric_limits<double>::infinity(), to = -from;

        for (const auto id : ids)
            if (const auto* clip = find (clips, id))
            {
                from = std::min (from, clip->start);
                to = std::max (to, clip->end());
            }

        return { from, to };
    }

    ClipList chosen (const ClipList& clips, const std::vector<int>& ids)
    {
        ClipList found;

        for (const auto id : ids)
            if (const auto* clip = find (clips, id))
                found.push_back (*clip);

        std::sort (found.begin(), found.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
        return found;
    }
}

Clip consolidatedNotes (const ClipList& clips, const std::vector<int>& ids, int newId)
{
    const auto parts = chosen (clips, ids);
    const auto [from, to] = rangeOf (clips, ids);

    if (parts.empty())
        return {};

    Clip joined;
    joined.id = newId;
    joined.name = parts.front().name;
    joined.colour = parts.front().colour;
    joined.showInTracker = parts.front().showInTracker;
    joined.start = from;
    joined.length = joined.loopLength = to - from;

    for (auto note : MidiTrack::notesOnTimeline (parts))
    {
        note.start -= from;
        note.selected = false;
        joined.notes.push_back (note);
    }

    std::stable_sort (joined.notes.begin(), joined.notes.end(), [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
    return joined;
}

// Come AudioEngine::renderAudioClips, a tempo fisso
juce::AudioBuffer<float> consolidatedAudio (const ClipList& clips, const std::vector<int>& ids, double bpm, double rate)
{
    const auto [from, to] = rangeOf (clips, ids);

    if (bpm <= 0.0 || rate <= 0.0 || ! (to > from))
        return {};

    const auto secondsPerBeat = 60.0 / bpm;
    const auto samples = (int) std::ceil ((to - from) * secondsPerBeat * rate);
    const auto fadeBeats = 0.003 / secondsPerBeat;
    juce::AudioBuffer<float> joined (2, std::max (1, samples));
    joined.clear();

    for (const auto& clip : chosen (clips, ids))
    {
        const auto region = audioRegionOf (clip);

        if (region.audio == nullptr)
            continue;

        const auto& audio = region.audio->audio;
        const auto fileLength = audio.getNumSamples();
        const auto loopSeconds = region.loopLength * secondsPerBeat;
        const auto first = std::max (0, (int) std::ceil ((region.start - from) * secondsPerBeat * rate));
        const auto last = std::min (samples, (int) std::ceil ((region.end - from) * secondsPerBeat * rate));

        for (int i = first; i < last; ++i)
        {
            const auto beat = from + i / rate / secondsPerBeat;
            const auto intoClip = (beat - region.start + region.offset) * secondsPerBeat;
            const auto position = wrapIntoLoop (intoClip, loopSeconds) * region.audio->sampleRate;
            const auto edge = std::min (beat - region.start, region.end - beat);
            const auto gain = (edge < fadeBeats ? (float) std::max (0.0, edge / fadeBeats) : 1.0f) * region.gainAt (beat);

            for (int channel = 0; channel < 2; ++channel)
                joined.addSample (channel, i, gain * AudioSample::valueAt (audio.getReadPointer (std::min (channel, audio.getNumChannels() - 1)),
                                                                           fileLength, position));
        }
    }

    return joined;
}

juce::String consolidatedName (const juce::String& firstName)
{
    const juce::String suffix (" (consolidated)");
    return firstName.endsWith (suffix) ? firstName : firstName + suffix;
}


}
