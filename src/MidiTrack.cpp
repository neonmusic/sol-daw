#include "MidiTrack.h"
#include "TrackerGrid.h"
#include "TrackerFx.h"
#include "TimeStretch.h"

#include <algorithm>
#include <atomic>
#include <cmath>

AudioRegion audioRegionOf (const Clip& clip)
{
    // Le dissolvenze insieme non vanno oltre il clip: se si sovrappongono si dividono il clip
    auto fadeIn = std::max (0.0, clip.fadeIn), fadeOut = std::max (0.0, clip.fadeOut);

    if (fadeIn + fadeOut > clip.length && fadeIn + fadeOut > 0.0)
    {
        const auto scale = clip.length / (fadeIn + fadeOut);
        fadeIn *= scale;
        fadeOut *= scale;
    }

    const auto gain = clip.gainDb > -100.0f ? std::pow (10.0f, clip.gainDb / 20.0f) : 0.0f;

    // Sopra un cambio di tempo il clip è già rifatto tutto lungo la curva: si legge dall'inizio, senza giri
    if (auto curve = TimeStretch::curveVersion (clip))
        return { clip.start, clip.end(), 0.0, 0.0, std::move (curve), gain, fadeIn, fadeOut };

    return { clip.start, clip.end(), clip.offset, clip.loopLength > 0.0 ? clip.loopLength : clip.length, TimeStretch::played (clip),
             gain, fadeIn, fadeOut };
}

float AudioRegion::gainAt (double beat) const
{
    auto amount = 1.0;

    if (fadeIn > 0.0 && beat - start < fadeIn)
        amount *= std::sin (juce::MathConstants<double>::halfPi * std::max (0.0, beat - start) / fadeIn);

    if (fadeOut > 0.0 && end - beat < fadeOut)
        amount *= std::sin (juce::MathConstants<double>::halfPi * std::max (0.0, end - beat) / fadeOut);

    return gain * (float) amount;
}

void Clip::chooseTake (int index)
{
    if (! hasTakes() || ! juce::isPositiveAndBelow (index, (int) takes.size()))
        return;

    const auto trimmed = std::max (0.0, offset - takes[(size_t) take].offset);
    offset = takes[(size_t) index].offset + trimmed;
    length = std::max (1.0 / 16.0, takes[(size_t) index].length - trimmed);
    take = index;
}

double wrapIntoLoop (double t, double loopLength)
{
    if (loopLength <= 0.0)
        return t;

    auto wrapped = std::fmod (t, loopLength);

    if (wrapped < 0.0)
        wrapped += loopLength;

    return wrapped > loopLength - 1.0e-9 ? 0.0 : wrapped; // un pelo sotto la fine del giro è l'inizio
}

bool Clip::isColumnSilent (int column) const
{
    auto contains = [column] (const std::vector<int>& columns) { return std::find (columns.begin(), columns.end(), column) != columns.end(); };
    return contains (mutedColumns) || (! soloColumns.empty() && ! contains (soloColumns));
}

int newClipId()
{
    static std::atomic<int> lastId { 0 };
    return ++lastId;
}

MidiTrack::MidiTrack (int trackId)
    : id (trackId), published (std::make_shared<const NoteList>()), publishedAudio (std::make_shared<const AudioRegionList>())
{
}

const Clip* MidiTrack::findClip (int clipId) const
{
    for (const auto& clip : clips)
        if (clip.id == clipId)
            return &clip;

    return nullptr;
}

void MidiTrack::setClips (ClipList newClips)
{
    clips = std::move (newClips);
    publish();
}

void MidiTrack::setClipNotes (int clipId, NoteList notes)
{
    for (auto& clip : clips)
    {
        if (clip.id == clipId)
        {
            clip.notes = std::move (notes);
            publish();
            return;
        }
    }
}

void MidiTrack::addClip (Clip clip)
{
    clips.push_back (std::move (clip));
    publish();
}

bool MidiTrack::hasNotes() const
{
    return std::any_of (clips.begin(), clips.end(), [] (const Clip& clip) { return ! clip.notes.empty() || clip.isAudio(); });
}

NoteList MidiTrack::notesOnTimeline (const ClipList& clips, bool withFx)
{
    NoteList result;

    for (const auto& clip : clips)
    {
        if (clip.isAudio())
            continue; // un clip audio non ha note

        const auto loop = clip.loopLength > 0.0 ? clip.loopLength : clip.length;

        // Muto e solo delle colonne del Tracker (e G, il glide dalla nota prima della colonna): serve sapere in che
        // colonna sta ogni nota
        const auto glides = withFx && std::any_of (clip.notes.begin(), clip.notes.end(), [] (const MidiNote& n) { return n.fx == 'G'; });
        const auto columns = clip.hasColumnMuteOrSolo() || glides ? TrackerGrid::columnsOf (clip.notes, loop, TrackerGrid::defaultStep)
                                                                  : std::vector<int>();

        for (size_t i = 0; i < clip.notes.size(); ++i)
        {
            const auto& note = clip.notes[i];

            if (note.start < 0.0 || note.start >= loop)
                continue; // fuori dal giro: nascosta

            if (! columns.empty() && clip.isColumnSilent (columns[i]))
                continue; // colonna zittita nel Tracker

            // G: la nota prima nella stessa colonna (nel giro: prima di tutte, l'ultima del giro)
            auto glideFrom = note.pitch;

            if (note.fx == 'G' && ! columns.empty())
            {
                auto best = -1.0;

                for (size_t k = 0; k < clip.notes.size(); ++k)
                {
                    if (k == i || columns[k] != columns[i] || clip.notes[k].start < 0.0 || clip.notes[k].start >= loop)
                        continue;

                    const auto before = wrapIntoLoop (note.start - clip.notes[k].start, loop); // quanto prima, girando

                    if (before > 1.0e-9 && (best < 0.0 || before < best))
                    {
                        best = before;
                        glideFrom = clip.notes[k].pitch;
                    }
                }
            }

            const auto lengthInLoop = std::min (note.length, loop - note.start); // si ferma alla fine del giro

            // La nota suona una volta per ogni giro, finché dura il clip
            auto pass = 0u;

            for (auto position = clip.start + wrapIntoLoop (note.start - clip.offset, loop);
                 position < clip.end() - 1.0e-9;
                 position += loop, ++pass)
            {
                auto copy = note;
                copy.start = position;
                copy.length = std::min (lengthInLoop, clip.end() - position);
                copy.hit.bendFrom = (float) juce::jlimit (-48, 48, glideFrom - note.pitch);

                if (! withFx || note.fx == 0)
                {
                    result.push_back (copy);
                    continue;
                }

                // Il comando lavora dentro la sua riga (anche se la nota è più corta), mai oltre il giro o il clip
                const auto reach = std::min (std::max (note.fxRow, lengthInLoop), loop - note.start);
                const auto seed = (juce::uint32) clip.id * 2654435761u ^ (juce::uint32) i * 40503u ^ pass * 2246822519u;
                TrackerFx::play (copy, std::min (position + reach, clip.end()), seed, result);
            }
        }
    }

    return result;
}

std::shared_ptr<const NoteList> MidiTrack::getSnapshot() const
{
    return std::atomic_load (&published);
}

std::optional<float> AutomationLane::valueAt (double beat) const
{
    if (points.empty())
        return std::nullopt;

    if (beat <= points.front().beat)
        return points.front().value;

    if (beat >= points.back().beat)
        return points.back().value;

    const auto next = std::upper_bound (points.begin(), points.end(), beat, [] (double b, const AutomationPoint& p) { return b < p.beat; });
    const auto& to = *next;
    const auto& from = *(next - 1);
    const auto span = to.beat - from.beat;
    auto t = span > 1.0e-12 ? (float) ((beat - from.beat) / span) : 1.0f;

    if (from.smooth)
        t = t * t * (3.0f - 2.0f * t); // parte e arriva piano

    return from.value + (to.value - from.value) * t;
}

void MidiTrack::setAutomation (AutomationList newAutomation)
{
    for (auto& lane : newAutomation)
        std::stable_sort (lane.points.begin(), lane.points.end(), [] (const AutomationPoint& a, const AutomationPoint& b) { return a.beat < b.beat; });

    automation = std::move (newAutomation);
    retiredAutomation.push_back (std::atomic_load (&publishedAutomation));
    std::atomic_store (&publishedAutomation, std::make_shared<const AutomationList> (automation));
    retiredAutomation.erase (std::remove_if (retiredAutomation.begin(), retiredAutomation.end(),
                                             [] (const auto& list) { return list.use_count() == 1; }),
                             retiredAutomation.end());
}

std::shared_ptr<const AutomationList> MidiTrack::getAutomationSnapshot() const
{
    return std::atomic_load (&publishedAutomation);
}

std::shared_ptr<const AudioRegionList> MidiTrack::getAudioSnapshot() const
{
    return std::atomic_load (&publishedAudio);
}

void MidiTrack::publish()
{
    retired.push_back (std::atomic_load (&published));
    std::atomic_store (&published, std::make_shared<const NoteList> (notesOnTimeline (clips, true)));

    AudioRegionList regions;

    for (const auto& clip : clips)
        if (clip.isAudio() && clip.audio != nullptr)
            regions.push_back (audioRegionOf (clip));

    retiredAudio.push_back (std::atomic_load (&publishedAudio));
    std::atomic_store (&publishedAudio, std::make_shared<const AudioRegionList> (std::move (regions)));

    // Una copia tenuta solo da "retired" non è più usata dal thread audio
    const auto unused = [] (const auto& list) { return list.use_count() == 1; };
    retired.erase (std::remove_if (retired.begin(), retired.end(), unused), retired.end());
    retiredAudio.erase (std::remove_if (retiredAudio.begin(), retiredAudio.end(), unused), retiredAudio.end());
}
