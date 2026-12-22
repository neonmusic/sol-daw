#include "MidiSequencer.h"
#include "NoteChannel.h"

namespace
{
    int sampleAt (double beat, int offset, int length, double startBeat, double beatsPerSample)
    {
        return offset + juce::jlimit (0, length - 1, (int) ((beat - startBeat) / beatsPerSample));
    }
}

void MidiSequencer::render (const NoteList& notes,
                            int offset, int length,
                            double startBeat, double endBeat, double beatsPerSample,
                            juce::MidiBuffer& output)
{
    // Il tempo non prosegue da dove eravamo rimasti: niente note appese
    if (! juce::exactlyEqual (startBeat, lastEndBeat))
        allNotesOff (output, offset);

    lastEndBeat = endBeat;

    auto toSample = [&] (double beat) { return sampleAt (beat, offset, length, startBeat, beatsPerSample); };

    // Le note che suonavano già: prima gli effetti che si muovono (fin dove arrivano in questo blocco), poi quelle
    // che finiscono, così una nota ripetuta può ripartire sullo stesso campione
    for (int pitch = 0; pitch < 128; ++pitch)
        if (active[(size_t) pitch])
            moveWhilePlaying (pitch, startBeat, std::min (activeEnd[(size_t) pitch], endBeat), offset, length, startBeat, beatsPerSample, output);

    for (int pitch = 0; pitch < 128; ++pitch)
    {
        if (active[(size_t) pitch] && activeEnd[(size_t) pitch] < endBeat)
        {
            output.addEvent (juce::MidiMessage::noteOff (activeChannel[(size_t) pitch], pitch), toSample (activeEnd[(size_t) pitch]));
            active[(size_t) pitch] = false;
        }
    }

    for (const auto& note : notes)
    {
        if (note.start < startBeat || note.start >= endBeat)
            continue;

        const auto p = (size_t) note.pitch;
        const auto startSample = toSample (note.start);

        if (active[p])
            output.addEvent (juce::MidiMessage::noteOff (activeChannel[p], note.pitch), startSample);

        // Un colpo con i suoi effetti: un canale tutto suo, con le istruzioni prima della nota
        auto channel = midiChannel;

        if (note.hit.needsChannel())
        {
            channel = nextChannel;
            nextChannel = nextChannel >= NoteChannel::lastFx ? NoteChannel::firstFx : nextChannel + 1;
            NoteChannel::sendHit (output, channel, note.hit, startSample);
        }

        output.addEvent (juce::MidiMessage::noteOn (channel, note.pitch, (juce::uint8) note.velocity), startSample);

        active[p] = true;
        activeEnd[p] = note.end();
        activeChannel[p] = channel;
        activeStart[p] = note.start;
        activeLength[p] = note.length;
        activeVelocity[p] = note.velocity;
        activeEndVelocity[p] = note.endVelocity;
        activeHit[p] = note.hit;
        sentPressure[p] = note.velocity;
        sentWheel[p] = NoteChannel::wheelFor (note.hit.bendFrom);

        moveWhilePlaying (note.pitch, note.start, std::min (note.end(), endBeat), offset, length, startBeat, beatsPerSample, output);

        if (note.end() < endBeat)
        {
            output.addEvent (juce::MidiMessage::noteOff (channel, note.pitch), toSample (note.end()));
            active[p] = false;
        }
    }
}

void MidiSequencer::moveWhilePlaying (int pitch, double fromBeat, double toBeat, int offset, int length, double startBeat,
                                      double beatsPerSample, juce::MidiBuffer& output)
{
    const auto p = (size_t) pitch;
    const auto channel = activeChannel[p];
    const auto& hit = activeHit[p];
    const auto noteStart = activeStart[p], noteLength = std::max (1.0e-9, activeLength[p]);
    auto toSample = [&] (double beat) { return sampleAt (beat, offset, length, startBeat, beatsPerSample); };
    auto progressAt = [&] (double beat) { return juce::jlimit (0.0, 1.0, (beat - noteStart) / noteLength); };

    // V: la forza scivola verso endVelocity (l'aftertouch polifonico), un passo per blocco quando cambia
    if (activeEndVelocity[p] >= 0)
    {
        const auto pressure = juce::roundToInt (activeVelocity[p] + (activeEndVelocity[p] - activeVelocity[p]) * progressAt (fromBeat));

        if (pressure != sentPressure[p])
        {
            output.addEvent (juce::MidiMessage::aftertouchChange (channel, pitch, juce::jlimit (0, 127, pressure)), toSample (fromBeat));
            sentPressure[p] = pressure;
        }
    }

    // Q: il colpo si accende e si spegne gate volte per riga, ogni volta al campione giusto
    if (hit.gate > 0)
    {
        const auto half = hit.gateRow / hit.gate * 0.5;

        for (auto k = (int) std::ceil ((fromBeat - noteStart) / half - 1.0e-9); noteStart + k * half < toBeat; ++k)
        {
            const auto pressure = k % 2 == 0 ? activeVelocity[p] : 0;

            if (pressure != sentPressure[p])
            {
                output.addEvent (juce::MidiMessage::aftertouchChange (channel, pitch, pressure), toSample (noteStart + k * half));
                sentPressure[p] = pressure;
            }
        }
    }

    // U, D e G: la rotella del suo canale va da bendFrom a bendTo (in bendTime della nota); W ci aggiunge il vibrato,
    // che entra piano nel primo quarto di battito
    if (! juce::exactlyEqual (hit.bendFrom, hit.bendTo) || hit.vibratoDepth > 0.0f)
    {
        const auto stepBeats = bendStepSamples * beatsPerSample;
        const auto bendTime = std::max (0.01, (double) hit.bendTime);

        for (auto beat = fromBeat; beat < toBeat; beat += stepBeats)
        {
            auto semitones = hit.bendFrom + (hit.bendTo - hit.bendFrom) * std::min (1.0, progressAt (beat) / bendTime);

            if (hit.vibratoDepth > 0.0f)
            {
                const auto age = beat - noteStart;
                semitones += hit.vibratoDepth * std::min (1.0, age / 0.25)
                             * std::sin (juce::MathConstants<double>::twoPi * hit.vibratoRate * age);
            }

            const auto wheel = NoteChannel::wheelFor (semitones);

            if (wheel != sentWheel[p])
            {
                output.addEvent (juce::MidiMessage::pitchWheel (channel, wheel), toSample (beat));
                sentWheel[p] = wheel;
            }
        }
    }
}

void MidiSequencer::allNotesOff (juce::MidiBuffer& output, int sampleOffset)
{
    for (int pitch = 0; pitch < 128; ++pitch)
    {
        if (active[(size_t) pitch])
        {
            output.addEvent (juce::MidiMessage::noteOff (activeChannel[(size_t) pitch], pitch), sampleOffset);
            active[(size_t) pitch] = false;
        }
    }

    lastEndBeat = -1.0;
}
