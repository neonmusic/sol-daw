#include "MidiExport.h"

#include <cmath>

namespace MidiExport
{
    namespace
    {
        double tickOf (double beat, double fromBeat) { return std::round ((beat - fromBeat) * ticksPerBeat); }
    }

    juce::MidiMessageSequence tempoEvents (const TempoMap& tempo, double fromBeat, double toBeat)
    {
        juce::MidiMessageSequence events;
        auto written = -1.0;

        const auto add = [&] (double beat, double bpm)
        {
            if (std::abs (bpm - written) < 1.0e-6)
                return;

            auto message = juce::MidiMessage::tempoMetaEvent ((int) std::llround (60.0e6 / bpm));
            message.setTimeStamp (tickOf (beat, fromBeat));
            events.addEvent (message);
            written = bpm;
        };

        add (fromBeat, tempo.bpmAt (fromBeat));

        for (auto beat = fromBeat; beat < toBeat - 1.0e-9;)
        {
            const auto& points = tempo.getPoints();
            const auto next = std::find_if (points.begin(), points.end(), [beat] (const TempoMap::Point& p) { return p.beat > beat + 1.0e-9; });
            const auto segmentEnd = next != points.end() ? std::min (next->beat, toBeat) : toBeat;

            if (next != points.end() && next->ramp && std::abs (next->bpm - tempo.bpmAt (beat)) > 1.0e-6)
            {
                // La rampa a scalini: ognuno al tempo che lo fa durare quanto il suo pezzo di rampa
                for (auto step = beat; step < segmentEnd - 1.0e-9; step += rampStep)
                {
                    const auto stepEnd = std::min (step + rampStep, segmentEnd);
                    add (step, (stepEnd - step) * 60.0 / tempo.secondsBetween (step, stepEnd));
                }
            }
            else
            {
                add (beat, tempo.bpmAt (beat));
            }

            beat = segmentEnd;
        }

        return events;
    }

    juce::MidiFile make (const std::vector<Part>& parts, const TempoMap& tempo, double fromBeat, double toBeat)
    {
        juce::MidiFile file;
        file.setTicksPerQuarterNote (ticksPerBeat);

        auto tempoTrack = tempoEvents (tempo, fromBeat, toBeat);
        tempoTrack.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4).withTimeStamp (0.0));
        tempoTrack.sort();
        tempoTrack.addEvent (juce::MidiMessage::endOfTrack().withTimeStamp (tickOf (toBeat, fromBeat)));
        file.addTrack (tempoTrack);

        for (const auto& part : parts)
        {
            juce::MidiMessageSequence track;
            auto name = juce::MidiMessage::textMetaEvent (3, part.name);
            track.addEvent (name.withTimeStamp (0.0));
            const auto channel = juce::jlimit (1, 16, part.channel);

            // Prima tutte le fini, poi gli inizi: sullo stesso tick una nota finisce prima che la stessa ricominci
            for (const auto ending : { true, false })
                for (const auto& note : part.notes)
                {
                    if (note.start < fromBeat - 1.0e-9 || note.start >= toBeat - 1.0e-9)
                        continue;

                    const auto pitch = juce::jlimit (0, 127, note.pitch);
                    const auto on = tickOf (note.start, fromBeat);

                    if (ending)
                        track.addEvent (juce::MidiMessage::noteOff (channel, pitch)
                                            .withTimeStamp (std::max (on + 1.0, tickOf (std::min (note.end(), toBeat), fromBeat))));
                    else
                        track.addEvent (juce::MidiMessage::noteOn (channel, pitch, (juce::uint8) juce::jlimit (1, 127, note.velocity)).withTimeStamp (on));
                }

            track.sort();
            track.updateMatchedPairs();
            track.addEvent (juce::MidiMessage::endOfTrack().withTimeStamp (std::max (track.getEndTime(), tickOf (toBeat, fromBeat))));
            file.addTrack (track);
        }

        return file;
    }

    bool write (const juce::MidiFile& file, const juce::File& destination)
    {
        juce::TemporaryFile temporary (destination);

        {
            juce::FileOutputStream stream (temporary.getFile());

            if (! stream.openedOk() || ! file.writeTo (stream))
                return false;
        }

        return temporary.overwriteTargetFileWithTemporary();
    }
}
