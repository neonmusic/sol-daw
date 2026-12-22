#include "SynthArp.h"

namespace
{
    // Le note da arpeggiare, in fila come le vuole il modo (con le ottave sopra)
    std::vector<int> ordered (int mode, int octaves, std::vector<int> notes)
    {
        if (mode != 4)
        {
            std::sort (notes.begin(), notes.end());
            notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
        }

        std::vector<int> all;

        for (int octave = 0; octave < juce::jlimit (1, 4, octaves); ++octave)
            for (auto note : notes)
                if (note + 12 * octave < 128)
                    all.push_back (note + 12 * octave);

        if (mode == 1)
            std::reverse (all.begin(), all.end());

        // Su e giù: senza ripetere la più alta e la più bassa
        if (mode == 2 && all.size() > 2)
            for (auto i = all.size() - 2; i >= 1; --i)
            {
                const auto note = all[i];
                all.push_back (note);
            }

        return all;
    }
}

const std::vector<SynthArp::Rate>& SynthArp::rates()
{
    static const std::vector<Rate> list { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 },
                                          { "1/32", 0.125 } };
    return list;
}

const juce::StringArray& SynthArp::modeNames()
{
    static const juce::StringArray names { "Up", "Down", "Up/Down", "Random", "Played", "Chord" };
    return names;
}

std::vector<int> SynthArp::sequence (const ArpSettings& settings) const
{
    std::vector<int> notes;

    for (const auto& note : playingNotes (settings))
        notes.push_back (note.note);

    return ordered (settings.mode, settings.octaves, notes);
}

std::vector<std::vector<int>> SynthArp::pattern (const ArpSettings& settings, const juce::Array<int>& chordNotes, int steps)
{
    const auto notes = ordered (settings.mode, settings.octaves, std::vector<int> (chordNotes.begin(), chordNotes.end()));
    std::vector<std::vector<int>> result;
    juce::Random dice (7);

    for (int i = 0; i < steps && ! notes.empty(); ++i)
    {
        if (settings.mode == 5)
            result.push_back (notes);
        else
            result.push_back ({ notes[(size_t) (settings.mode == 3 ? dice.nextInt ((int) notes.size()) : i % (int) notes.size())] });
    }

    return result;
}

juce::Array<int> SynthArp::lastChord() const
{
    const juce::SpinLock::ScopedLockType lock (chordLock);
    return chord;
}

std::array<SynthArp::Step, 16> SynthArp::recentSteps() const
{
    std::array<Step, 16> steps;
    const auto total = written.load();

    for (int i = 0; i < 16; ++i)
    {
        const auto index = total - 16 + i;

        if (index < 0)
            continue;

        const auto code = log[(size_t) (index % 16)].load();
        steps[(size_t) i] = { true, (code & 1) != 0, (code & 2) != 0, (code >> 2) & 7, code >> 5 };
    }

    return steps;
}

//==============================================================================

// Un tasto premuto o lasciato: i tasti giù, quelli tenuti da HOLD, l'ultimo accordo
void SynthArp::apply (const juce::MidiMessage& message, const ArpSettings& settings)
{
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        held.clear();
        latched.clear();
        return;
    }

    const auto note = message.getNoteNumber();
    auto remove = [note] (juce::Array<Held>& list) { list.removeIf ([note] (const Held& h) { return h.note == note; }); };

    if (message.isNoteOn())
    {
        const auto nothingDown = held.isEmpty();
        remove (held);
        held.add ({ note, message.getFloatVelocity() });

        if (settings.hold)
        {
            if (nothingDown)
                latched.clear();

            remove (latched);
            latched.add ({ note, message.getFloatVelocity() });
        }

        const juce::SpinLock::ScopedLockType lock (chordLock);

        if (nothingDown)
            chord.clear();

        chord.addIfNotAlreadyThere (note);
    }
    else if (message.isNoteOff())
    {
        remove (held);
    }
}

// Uno step: quale nota (o quali), se suona (Chance), se salta d'ottava (Leap), se è forte (Accent), in quanti colpi
// (Ratchet). Le note accese e spente vanno in attesa, al loro quarto
void SynthArp::fireStep (long long, double beat, const ArpSettings& settings)
{
    const auto notes = sequence (settings);

    if (notes.empty())
        return;

    std::vector<int> chosen;

    if (settings.mode == 5)
        chosen = notes;
    else
        chosen = { notes[(size_t) (settings.mode == 3 ? random.nextInt ((int) notes.size()) : position % (int) notes.size())] };

    ++position;
    const auto plays = random.nextFloat() < settings.chance;
    auto velocity = 0.0f;

    for (const auto& h : playingNotes (settings))
        velocity = std::max (velocity, h.velocity);

    Step step;
    step.note = chosen.front();

    if (plays)
    {
        if (settings.leap > 0.0f && random.nextFloat() < settings.leap)
        {
            const auto jump = random.nextFloat() < 0.7f ? 12 : -12;

            for (auto& note : chosen)
                note = juce::jlimit (0, 127, note + jump);
        }

        step.accent = settings.accent > 0.0f && random.nextFloat() < settings.accent;

        if (settings.accent > 0.0f)
            velocity = step.accent ? 1.0f : velocity * 0.75f;

        step.hits = settings.ratchet > 0.0f && random.nextFloat() < settings.ratchet ? 2 + random.nextInt (3) : 1;
        step.played = true;
        step.note = chosen.front();
        const auto length = settings.stepBeats / step.hits;

        for (int hit = 0; hit < step.hits; ++hit)
        {
            const auto on = beat + hit * length;
            const auto off = on + std::max (0.05f, settings.gate) * length - 1.0e-6;

            for (auto note : chosen)
            {
                pending.push_back ({ on, note, velocity, true });
                pending.push_back ({ off, note, 0.0f, false });
            }
        }
    }

    const auto code = (step.played ? 1 : 0) | (step.accent ? 2 : 0) | (step.hits << 2) | (step.note << 5);
    log[(size_t) (written.load() % 16)].store (code);
    written.store (written.load() + 1);
}

// Tutto quello che l'arpeggiatore ha acceso si spegne, e niente più in attesa
void SynthArp::flush (juce::MidiBuffer& output, int sample)
{
    for (int note = 0; note < 128; ++note)
        if (sounding[(size_t) note] > 0)
            output.addEvent (juce::MidiMessage::noteOff (1, note), sample);

    sounding.fill (0);
    pending.clear();
}

void SynthArp::process (const juce::MidiBuffer& input, juce::MidiBuffer& output, int numSamples, double sampleRate, double bpm,
                        bool playing, double songBeat, const ArpSettings& settings)
{
    output.clear();

    if (settings.hold && latched.isEmpty())
        latched = held;
    else if (! settings.hold)
        latched.clear();

    // Spento: le note passano come sono (e l'arpeggiatore spegne quelle che aveva acceso)
    if (! settings.on)
    {
        if (wasOn)
            flush (output, 0);

        wasOn = running = false;

        for (const auto metadata : input)
        {
            apply (metadata.getMessage(), settings);
            output.addEvent (metadata.getMessage(), metadata.samplePosition);
        }

        return;
    }

    // Appena acceso: le note tenute che il synth suonava da sole si spengono, ora le suona l'arpeggiatore
    if (! wasOn)
    {
        for (const auto& h : held)
            output.addEvent (juce::MidiMessage::noteOff (1, h.note), 0);

        wasOn = true;
        running = false;
        pending.clear();
    }

    const auto perSample = bpm / 60.0 / std::max (1.0, sampleRate);
    auto start = playing ? songBeat : freeBeat;

    // Il brano parte, si ferma o salta (un loop, un clic sulla riga del tempo): le note di prima si spengono
    if (playing != wasPlaying || (playing && std::abs (start - lastEnd) > 0.01))
    {
        flush (output, 0);
        position = 0;
    }

    wasPlaying = playing;

    auto fireBetween = [&] (int from, int to)
    {
        if ((! playing && ! running) || playingNotes (settings).isEmpty() || to <= from)
            return;

        const auto first = start + from * perSample, last = start + to * perSample;
        const auto length = std::max (0.01, settings.stepBeats);

        for (auto k = (long long) std::floor (first / length) - 1; k <= (long long) std::floor (last / length); ++k)
        {
            const auto beat = (double) k * length + ((k & 1) != 0 ? settings.swing * length * 0.5 : 0.0);

            // Un tasto premuto proprio sullo step: lo step usa già il tasto nuovo
            if (beat >= first - 1.0e-7 && beat < last - 1.0e-7)
                fireStep (k, beat, settings);
        }
    };

    // Le note suonate cambiano i tasti giù: gli step fra una e l'altra usano quelli di quel momento
    auto segment = 0;

    for (const auto metadata : input)
    {
        const auto& message = metadata.getMessage();
        const auto at = juce::jlimit (0, numSamples - 1, metadata.samplePosition);

        if (! message.isNoteOnOrOff() && ! message.isAllNotesOff() && ! message.isAllSoundOff())
        {
            output.addEvent (message, at);
            continue;
        }

        fireBetween (segment, at);
        segment = at;
        const auto wasEmpty = playingNotes (settings).isEmpty();
        apply (message, settings);

        if (message.isAllNotesOff() || message.isAllSoundOff())
            flush (output, at);

        // Un accordo nuovo riparte dalla prima nota; con il brano fermo, il tempo parte qui
        if (message.isNoteOn() && wasEmpty)
        {
            position = 0;

            if (! playing)
            {
                start = -at * perSample;
                running = true;
            }
        }
    }

    fireBetween (segment, numSamples);

    // Le note in attesa che cadono in questo blocco (prima le spente, poi le accese)
    const auto end = start + numSamples * perSample;
    std::stable_sort (pending.begin(), pending.end(), [] (const Pending& a, const Pending& b)
    {
        return a.beat < b.beat || (juce::exactlyEqual (a.beat, b.beat) && ! a.on && b.on);
    });

    auto used = 0;

    for (const auto& event : pending)
    {
        if (event.beat >= end)
            break;

        const auto sample = juce::jlimit (0, numSamples - 1, (int) std::floor ((event.beat - start) / perSample + 1.0e-6));
        auto& count = sounding[(size_t) event.note];

        if (event.on)
        {
            output.addEvent (juce::MidiMessage::noteOn (1, event.note, juce::jlimit (0.01f, 1.0f, event.velocity)), sample);
            ++count;
        }
        else if (count > 0)
        {
            output.addEvent (juce::MidiMessage::noteOff (1, event.note), sample);
            --count;
        }

        ++used;
    }

    pending.erase (pending.begin(), pending.begin() + used);
    freeBeat = lastEnd = end;
}
