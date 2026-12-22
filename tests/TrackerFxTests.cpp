// Test dei comandi FX del Tracker (fase 1): R ripeti, V volume, C taglia, % probabilità, A arpeggio, e T (il tempo)
#include "../src/TrackerFx.h"
#include "../src/TrackerGrid.h"
#include "../src/MidiSequencer.h"
#include "../src/ProjectFile.h"
#include "../src/synth/SolSynthProcessor.h"
#include "../src/drum/SolDrumProcessor.h"
#include "../src/sampler/SolSamplerProcessor.h"
#include "../src/NoteChannel.h"
#include "TestCheck.h"

namespace
{
    MidiNote noteWith (char fx, int value, double length = 1.0)
    {
        MidiNote note;
        note.pitch = 60;
        note.start = 0.0;
        note.length = length;
        note.velocity = 100;
        note.fx = fx;
        note.fxValue = value;
        note.fxRow = 0.25;
        return note;
    }

    NoteList played (const MidiNote& note, double limit = 1.0, juce::uint32 seed = 1)
    {
        NoteList out;
        TrackerFx::play (note, limit, seed, out);
        return out;
    }

    float rms (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto sum = 0.0;

        for (auto i = from; i < std::min (to, samples.size()); ++i)
            sum += samples[i] * samples[i];

        return (float) std::sqrt (sum / (double) std::max<size_t> (1, std::min (to, samples.size()) - from));
    }

    // Suona un processore: i messaggi al loro campione (sul totale), restituisce i due lati
    std::pair<std::vector<float>, std::vector<float>> render (juce::AudioProcessor& processor, const std::vector<std::pair<int, juce::MidiMessage>>& events,
                                                             int blocks)
    {
        processor.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        std::vector<float> left, right;

        for (int block = 0; block < blocks; ++block)
        {
            juce::MidiBuffer midi;

            for (const auto& [at, message] : events)
                if (at >= block * 512 && at < (block + 1) * 512)
                    midi.addEvent (message, at - block * 512);

            buffer.clear();
            processor.processBlock (buffer, midi);
            left.insert (left.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
            right.insert (right.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + 512);
        }

        return { left, right };
    }

    // I messaggi che il sequencer manda per un colpo con i suoi effetti, sul canale 2 al campione 0
    std::vector<std::pair<int, juce::MidiMessage>> hitOn (int note, const NoteHit& hit)
    {
        juce::MidiBuffer midi;
        NoteChannel::sendHit (midi, 2, hit, 0);
        std::vector<std::pair<int, juce::MidiMessage>> events;

        for (const auto metadata : midi)
            events.push_back ({ 0, metadata.getMessage() });

        events.push_back ({ 0, juce::MidiMessage::noteOn (2, note, (juce::uint8) 100) });
        return events;
    }

    size_t loudestAt (const std::vector<float>& samples)
    {
        size_t at = 0;

        for (size_t i = 0; i < samples.size(); ++i)
            if (std::abs (samples[i]) > std::abs (samples[at]))
                at = i;

        return at;
    }

    int crossings (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto count = 0;

        for (auto i = from + 1; i < std::min (to, samples.size()); ++i)
            if ((samples[i - 1] < 0.0f) != (samples[i] < 0.0f))
                ++count;

        return count;
    }
}

void runTrackerFxTests()
{
    std::cout << "Tracker: la colonna FX\n";

    {
        const auto hits = played (noteWith ('R', 4));
        check (hits.size() == 4 && std::abs (hits[1].start - 0.0625) < 1.0e-9 && std::abs (hits[3].start - 0.1875) < 1.0e-9
                   && hits[0].length < 0.0625 && std::abs (hits[3].end() - 1.0) < 1.0e-9 && hits[0].fx == 0,
               "R04: 4 colpi dentro la riga, staccati; l'ultimo tiene la nota fino alla fine");

        const auto shortHits = played (noteWith ('R', 2, 0.1), 0.25);
        check (shortHits.size() == 2 && std::abs (shortHits[1].start - 0.125) < 1.0e-9, "R02 su una nota corta: i colpi riempiono comunque la riga");

        const auto cut = played (noteWith ('C', 50));
        check (cut.size() == 1 && std::abs (cut[0].length - 0.125) < 1.0e-9, "C50: la nota si ferma a metà riga");

        auto count = [] (int chance)
        {
            auto heard = 0;

            for (juce::uint32 pass = 0; pass < 200; ++pass)
                heard += (int) played (noteWith ('%', chance), 1.0, pass * 2654435761u + 7u).size();

            return heard;
        };

        const auto half = count (50);
        check (half > 70 && half < 130 && count (0) == 0 && count (99) > 185 && played (noteWith ('%', 50), 1.0, 42).size() == played (noteWith ('%', 50), 1.0, 42).size(),
               "%50: suona circa metà delle volte (" + juce::String (half) + " su 200); %00 mai; lo stesso giro decide sempre uguale");

        const auto arp = played (noteWith ('A', 37, 0.25));
        check (arp.size() == 4 && arp[0].pitch == 60 && arp[1].pitch == 63 && arp[2].pitch == 67 && arp[3].pitch == 60,
               "A37: la nota salta fra sé stessa, +3 e +7 (quattro salti per riga)");

        const auto fade = played (noteWith ('V', 20));
        check (fade.size() == 1 && fade[0].endVelocity == 26 && fade[0].velocity == 100, "V20: la nota resta una, con il volume che va fino a 20 (forza 26)");
    }

    {
        // Un clip di 4 battiti con il giro di 1 battito: la nota con R02 suona 4 volte, ognuna con 2 colpi
        Clip clip;
        clip.id = 7;
        clip.start = 0.0;
        clip.length = 4.0;
        clip.loopLength = 1.0;
        clip.notes = { noteWith ('R', 2, 0.5) };

        check (MidiTrack::notesOnTimeline ({ clip }).size() == 4 && MidiTrack::notesOnTimeline ({ clip }, true).size() == 8,
               "sulla timeline: senza FX 4 note (una per giro), con FX 8 (due colpi per giro)");

        auto chancy = clip;
        chancy.length = 64.0;
        chancy.notes = { noteWith ('%', 50, 0.5) };
        const auto heard = MidiTrack::notesOnTimeline ({ chancy }, true).size();
        check (heard > 16 && heard < 48, "% in un clip che gira: ogni giro pesca di nuovo (" + juce::String ((int) heard) + " giri su 64)");
    }

    {
        // Scritto nel Tracker: la nota della casella prende il comando e la lunghezza della riga
        NoteList notes { noteWith (0, 0, 0.5) };
        TrackerGrid::setFx (notes, { 4.0, 0.125, 0, 0 }, 'R', 3);
        const auto layout = TrackerGrid::layout (notes, 4.0, 0.125);
        check (notes[0].fx == 'R' && notes[0].fxValue == 3 && std::abs (notes[0].fxRow - 0.125) < 1.0e-9 && layout.at (0, 0).fx == 'R',
               "scritto nella casella: la nota ha R03 e ricorda la riga di 1/32");

        TrackerGrid::setFx (notes, { 4.0, 0.125, 0, 0 }, 0, 0);
        check (notes[0].fx == 0, "Clear FX: il comando va via, la nota resta");

        TrackerGrid::setFx (notes, { 4.0, 0.125, 1, 0 }, 'C', 50);
        check (notes[0].fx == 0 && notes.size() == 1, "su una casella senza nota non si scrive niente");
    }

    {
        ProjectData project;
        TrackData track;
        Clip clip;
        clip.id = 3;
        clip.length = 4.0;
        clip.loopLength = 4.0;
        clip.notes = { noteWith ('A', 47, 0.5), noteWith (0, 0, 0.5) };
        clip.notes[0].fxRow = 0.125;
        track.clips.push_back (clip);
        project.tracks.push_back (std::move (track));

        const auto xml = ProjectFile::toXml (project);
        const auto back = ProjectFile::fromXml (*xml);
        const auto& notes = back->tracks.front().clips.front().notes;
        check (back.has_value() && notes[0].fx == 'A' && notes[0].fxValue == 47 && std::abs (notes[0].fxRow - 0.125) < 1.0e-9 && notes[1].fx == 0,
               "i comandi si salvano con il brano e tornano uguali");
    }

    {
        // V: il sequencer manda la forza che scende (aftertouch polifonico) mentre la nota suona
        auto note = noteWith ('V', 0, 2.0);
        NoteList list;
        TrackerFx::play (note, 2.0, 1, list);
        MidiSequencer sequencer;
        std::vector<int> pressures;
        const auto beatsPerSample = 1.0 / 24000.0;

        for (int block = 0; block < 100; ++block)
        {
            juce::MidiBuffer midi;
            const auto from = block * 512 * beatsPerSample, to = (block + 1) * 512 * beatsPerSample;
            sequencer.render (list, 0, 512, from, to, beatsPerSample, midi);

            for (const auto metadata : midi)
                if (metadata.getMessage().isAftertouch())
                    pressures.push_back (metadata.getMessage().getAfterTouchValue());
        }

        check (pressures.size() > 20 && pressures.front() > 90 && pressures.back() < 10 && std::is_sorted (pressures.rbegin(), pressures.rend()),
               "V00: mentre suona la forza scende da 100 a 0 (" + juce::String ((int) pressures.size()) + " passi)");
    }

    {
        // Gli strumenti capiscono l'aftertouch: la nota (o il colpo) si abbassa
        auto playSynth = [] (bool pressed)
        {
            SolSynthProcessor synth;
            synth.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buffer (2, 512);
            std::vector<float> out;

            for (int block = 0; block < 40; ++block)
            {
                juce::MidiBuffer midi;

                if (block == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);

                if (block == 10 && pressed)
                    midi.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 10), 0);

                synth.processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
            }

            return out;
        };

        const auto plain = playSynth (false), soft = playSynth (true);
        check (rms (soft, 30 * 512, 40 * 512) < rms (plain, 30 * 512, 40 * 512) * 0.2f && rms (soft, 0, 9 * 512) > rms (plain, 0, 9 * 512) * 0.95f,
               "Sol Synth: con l'aftertouch la nota si abbassa (prima suonava uguale)");

        auto playDrum = [] (bool pressed)
        {
            SolDrumProcessor drum;
            drum.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buffer (2, 512);
            std::vector<float> out;

            for (int block = 0; block < 40; ++block)
            {
                juce::MidiBuffer midi;

                if (block == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 46, (juce::uint8) 100), 0); // l'hi-hat aperto

                if (block == 1 && pressed)
                    midi.addEvent (juce::MidiMessage::aftertouchChange (1, 46, 0), 0);

                drum.processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
            }

            return out;
        };

        const auto open = playDrum (false), closed = playDrum (true);
        check (rms (open, 4 * 512, 20 * 512) > 0.0f && rms (closed, 4 * 512, 20 * 512) < rms (open, 4 * 512, 20 * 512) * 0.1f,
               "Sol Drum: con l'aftertouch il colpo sfuma");
    }

    std::cout << "Tracker: i comandi dei colpi (la batteria)\n";

    {
        auto with = [] (char fx, int value) { return played (noteWith (fx, value, 0.5)); };
        const auto rising = played (noteWith ('Y', 4, 0.25));
        check (with ('B', 0)[0].hit.reverse && std::abs (with ('O', 50)[0].hit.offset - 0.5f) < 1.0e-6f && with ('U', 12)[0].hit.bendTo > 11.9f
                   && with ('D', 7)[0].hit.bendTo < -6.9f && with ('P', 0)[0].hit.panned && with ('P', 0)[0].hit.pan < -0.99f
                   && with ('F', 20)[0].hit.tone < 0.25f && with ('X', 99)[0].hit.crush > 0.99f && with ('Q', 4)[0].hit.gate == 4,
               "B O U D P F X Q: il colpo si porta dietro il suo effetto");
        check (rising.size() == 4 && juce::exactlyEqual (rising[0].hit.bendFrom, 0.0f) && juce::exactlyEqual (rising[3].hit.bendFrom, 3.0f)
                   && juce::exactlyEqual (rising[3].hit.bendTo, 3.0f),
               "Y04: 4 colpi nella riga, ognuno un semitono più su");
    }

    {
        // Il sequencer: un canale tutto per il colpo, le istruzioni prima della nota, la rotella che si muove
        NoteList list;
        TrackerFx::play (noteWith ('B', 0, 0.5), 1.0, 1, list);
        TrackerFx::play ([] { auto n = noteWith ('U', 12, 1.0); n.pitch = 62; return n; }(), 1.0, 1, list);
        TrackerFx::play ([] { auto n = noteWith ('Q', 4, 1.0); n.pitch = 64; return n; }(), 1.0, 1, list);
        MidiSequencer sequencer;
        std::vector<juce::MidiMessage> sent;
        const auto beatsPerSample = 1.0 / 24000.0;

        for (int block = 0; block < 60; ++block)
        {
            juce::MidiBuffer midi;
            sequencer.render (list, 0, 512, block * 512 * beatsPerSample, (block + 1) * 512 * beatsPerSample, beatsPerSample, midi);

            for (const auto metadata : midi)
                sent.push_back (metadata.getMessage());
        }

        auto firstIndex = [&sent] (const std::function<bool (const juce::MidiMessage&)>& test)
        {
            for (size_t i = 0; i < sent.size(); ++i)
                if (test (sent[i]))
                    return (int) i;

            return -1;
        };

        const auto reverseCc = firstIndex ([] (const juce::MidiMessage& m) { return m.isControllerOfType (NoteChannel::reverseCc) && m.getControllerValue() == 127; });
        const auto reverseOn = firstIndex ([] (const juce::MidiMessage& m) { return m.isNoteOn() && m.getNoteNumber() == 60; });
        const auto reverseOff = firstIndex ([] (const juce::MidiMessage& m) { return m.isNoteOff() && m.getNoteNumber() == 60; });
        const auto plainOn = firstIndex ([] (const juce::MidiMessage& m) { return m.isNoteOn() && m.getNoteNumber() == 64; });
        check (reverseCc >= 0 && reverseCc < reverseOn && sent[(size_t) reverseOn].getChannel() >= 2
                   && sent[(size_t) reverseOff].getChannel() == sent[(size_t) reverseOn].getChannel() && sent[(size_t) plainOn].getChannel() == 1,
               "B: il colpo va su un canale suo (" + juce::String (sent[(size_t) std::max (0, reverseOn)].getChannel())
                   + "), con il reverse prima della nota; Q resta sul canale 1");

        std::vector<int> wheels;
        int gateOff = 0, gateOn = 0;

        for (const auto& message : sent)
        {
            if (message.isPitchWheel())
                wheels.push_back (message.getPitchWheelValue());

            if (message.isAftertouch() && message.getNoteNumber() == 64)
                (message.getAfterTouchValue() == 0 ? gateOff : gateOn) += 1;
        }

        check (wheels.size() > 10 && std::is_sorted (wheels.begin(), wheels.end()) && wheels.back() > NoteChannel::wheelFor (11.0),
               "U12: la rotella del suo canale sale fino a +12 semitoni (" + juce::String ((int) wheels.size()) + " passi)");
        check (gateOff == 16 && gateOn == 15, "Q04 su una nota di 4 righe: si spegne 16 volte e si riaccende 15");
    }

    {
        // Sol Drum: la cassa (fatta dal codice) al contrario ha il colpo forte alla fine, non all'inizio
        SolDrumProcessor drum;
        const auto plain = render (drum, { { 0, juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100) } }, 120).first;
        NoteHit backwards;
        backwards.reverse = true;
        SolDrumProcessor drum2;
        const auto reversed = render (drum2, hitOn (36, backwards), 120).first;
        check (loudestAt (plain) < 4800 && loudestAt (reversed) > loudestAt (plain) + 4800 && rms (reversed, 0, 60 * 512) > 0.0f,
               "Sol Drum, B: la cassa al contrario, il colpo forte arriva alla fine (campione " + juce::String ((int) loudestAt (reversed)) + ")");

        NoteHit left;
        left.panned = true;
        left.pan = -1.0f;
        SolDrumProcessor drum3;
        const auto panned = render (drum3, hitOn (38, left), 40);
        check (rms (panned.first, 0, 40 * 512) > 0.01f && rms (panned.second, 0, 40 * 512) < 1.0e-4f, "Sol Drum, P00: il rullante solo a sinistra");

        NoteHit dirty;
        dirty.crush = 1.0f;
        SolDrumProcessor drum4, drum5;
        const auto clean = render (drum4, hitOn (38, {}), 20).first, crushed = render (drum5, hitOn (38, dirty), 20).first;
        // Il crush cambia la forma: tanti gradini, quindi tanta differenza dal colpo pulito (lo Space del pad poi la ammorbidisce)
        std::vector<float> difference (clean.size());

        for (size_t i = 0; i < clean.size(); ++i)
            difference[i] = crushed[i] - clean[i];

        check (rms (difference, 0, 4800) > rms (clean, 0, 4800) * 0.2f && rms (crushed, 0, 4800) > 0.01f,
               "Sol Drum, X99: il colpo diventa sporco (differenza " + juce::String (rms (difference, 0, 4800) / std::max (1.0e-6f, rms (clean, 0, 4800)), 2) + ")");

        NoteHit dark;
        dark.tone = 0.0f;
        SolDrumProcessor drum6;
        const auto darker = render (drum6, hitOn (42, dark), 20).first, bright = render (drum4, hitOn (42, {}), 20).first;
        check (crossings (darker, 0, 4800) < crossings (bright, 0, 4800) / 3, "Sol Drum, F00: l'hi-hat diventa scurissimo");
    }

    {
        // Sol Synth: la rotella dei canali degli effetti va fino a ±48 semitoni (U12 = un'ottava)
        SolSynthProcessor synth;
        auto events = hitOn (57, {});
        events.push_back ({ 20 * 512, juce::MidiMessage::pitchWheel (2, NoteChannel::wheelFor (12.0)) });
        const auto sound = render (synth, events, 40).first;
        const auto low = crossings (sound, 4 * 512, 18 * 512), high = crossings (sound, 24 * 512, 38 * 512);
        check (high > low * 1.8 && high < low * 2.2, "Sol Synth, U12: la nota sale di un'ottava (" + juce::String (low) + " → " + juce::String (high) + " passaggi)");
    }

    {
        // Sol Sampler: una rampa da 0 a 1, così si vede da dove legge
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("SolFxSampler", "", false);
        folder.createDirectory();
        const auto file = folder.getChildFile ("rampa.wav");
        {
            juce::AudioBuffer<float> audio (1, 48000);

            for (int i = 0; i < 48000; ++i)
                audio.setSample (0, i, (float) i / 48000.0f * 0.8f);

            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
            auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
            writer->writeFromAudioSampleBuffer (audio, 0, 48000);
        }

        auto playHit = [&file] (const NoteHit& hit)
        {
            SolSamplerProcessor sampler;
            sampler.loadSample (file);
            return render (sampler, hitOn (60, hit), 10);
        };

        NoteHit backwards, middle, left;
        backwards.reverse = true;
        middle.offset = 0.5f;
        left.panned = true;
        left.pan = -1.0f;
        const auto plain = playHit ({}), reversed = playHit (backwards), offset = playHit (middle), panned = playHit (left);
        check (plain.first[1000] < 0.05f && reversed.first[1000] > 0.6f && offset.first[1000] > 0.3f && offset.first[1000] < 0.45f,
               "Sol Sampler, B e O: al contrario parte dalla fine, con O50 da metà (" + juce::String (plain.first[1000], 2) + " "
                   + juce::String (reversed.first[1000], 2) + " " + juce::String (offset.first[1000], 2) + ")");
        check (rms (panned.first, 0, 4000) > 0.01f && rms (panned.second, 0, 4000) < 1.0e-4f, "Sol Sampler, P00: solo a sinistra (" + juce::String (rms (panned.first, 0, 4000), 3) + " " + juce::String (rms (panned.second, 0, 4000), 4) + ")");
        folder.deleteRecursively();
    }

    std::cout << "Tracker: glide e vibrato\n";

    {
        // G: la nota prima nella colonna è un Do, questa un Sol con G50: parte 7 semitoni sotto e arriva a metà nota
        Clip clip;
        clip.id = 11;
        clip.length = 2.0;
        clip.loopLength = 2.0;
        auto first = noteWith (0, 0, 1.0);
        auto second = noteWith ('G', 50, 1.0);
        second.pitch = 67;
        second.start = 1.0;
        first.trackerColumn = second.trackerColumn = 0;
        clip.notes = { first, second };
        const auto timeline = MidiTrack::notesOnTimeline ({ clip }, true);
        const auto glide = std::find_if (timeline.begin(), timeline.end(), [] (const MidiNote& n) { return n.pitch == 67; });
        check (glide != timeline.end() && juce::exactlyEqual (glide->hit.bendFrom, -7.0f) && juce::exactlyEqual (glide->hit.bendTo, 0.0f)
                   && std::abs (glide->hit.bendTime - 0.5f) < 1.0e-6f,
               "G50: il Sol parte dal Do di prima (-7 semitoni) e ci arriva a metà nota");

        MidiSequencer sequencer;
        std::vector<int> wheels;
        const auto beatsPerSample = 1.0 / 24000.0;

        for (int block = 0; block < 100; ++block)
        {
            juce::MidiBuffer midi;
            sequencer.render (timeline, 0, 512, block * 512 * beatsPerSample, (block + 1) * 512 * beatsPerSample, beatsPerSample, midi);

            for (const auto metadata : midi)
                if (metadata.getMessage().isPitchWheel())
                    wheels.push_back (metadata.getMessage().getPitchWheelValue());
        }

        check (! wheels.empty() && wheels.front() == NoteChannel::wheelFor (-7.0) && wheels.back() == 8192 && std::is_sorted (wheels.begin(), wheels.end()),
               "G: la rotella sale da -7 a 0 e poi resta lì");
    }

    {
        // W46: la rotella va su e giù intorno al centro, sempre meno di 0,6 semitoni
        NoteList list;
        TrackerFx::play (noteWith ('W', 46, 2.0), 2.0, 1, list);
        MidiSequencer sequencer;
        int lowest = 8192, highest = 8192, changes = 0;
        const auto beatsPerSample = 1.0 / 24000.0;

        for (int block = 0; block < 90; ++block)
        {
            juce::MidiBuffer midi;
            sequencer.render (list, 0, 512, block * 512 * beatsPerSample, (block + 1) * 512 * beatsPerSample, beatsPerSample, midi);

            for (const auto metadata : midi)
            {
                if (metadata.getMessage().isPitchWheel())
                {
                    lowest = std::min (lowest, metadata.getMessage().getPitchWheelValue());
                    highest = std::max (highest, metadata.getMessage().getPitchWheelValue());
                    ++changes;
                }
            }
        }

        check (lowest < 8192 - 60 && highest > 8192 + 60 && highest <= NoteChannel::wheelFor (0.61) && lowest >= NoteChannel::wheelFor (-0.61) && changes > 50,
               "W46: il vibrato va su e giù di 0,6 semitoni al massimo");
        check (list.size() == 1 && list[0].hit.needsChannel() && std::abs (list[0].hit.vibratoRate - 2.0f) < 1.0e-6f,
               "W46: velocità 4 = 2 oscillazioni per battito, su un canale tutto suo");
    }
}
