// Test del tempo: Transport (segmenti e loop) e MidiSequencer (note al campione giusto).

#include <juce_audio_basics/juce_audio_basics.h>
#include <iostream>
#include "../src/MidiSequencer.h"
#include "../src/Transport.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    struct Event { long long sample; bool isNoteOn; int pitch; };

    // Fa suonare la traccia per numSamples e raccoglie gli eventi MIDI con il campione assoluto
    std::vector<Event> play (Transport& transport, const NoteList& notes, long long numSamples)
    {
        MidiSequencer sequencer;
        juce::MidiBuffer midi;
        std::vector<Event> events;
        transport.play();

        for (long long blockStart = 0; blockStart < numSamples; blockStart += blockSize)
        {
            midi.clear();
            transport.advance (blockSize, sampleRate, [&] (int offset, int length, double startBeat, double endBeat, double beatsPerSample)
            {
                sequencer.render (notes, offset, length, startBeat, endBeat, beatsPerSample, midi);
            });

            for (const auto metadata : midi)
            {
                const auto message = metadata.getMessage();
                events.push_back ({ blockStart + metadata.samplePosition, message.isNoteOn(), message.getNoteNumber() });
            }
        }

        return events;
    }

    bool near (long long actual, long long expected) { return std::abs (actual - expected) <= 1; }
}

void runSequencerTests()
{
    // A 120 BPM e 48 kHz un battito dura 24000 campioni
    std::cout << "Transport senza loop\n";
    {
        Transport transport;
        transport.setLoop (false, 16.0);
        play (transport, {}, 48000);
        check (std::abs (transport.getPositionInBeats() - 2.0) < 0.05, "dopo 1 secondo a 120 BPM la posizione e' circa 2 battiti");
    }

    std::cout << "Transport con loop di 1 battuta\n";
    {
        Transport transport;
        transport.setLoop (true, 4.0);
        int wraps = 0;
        double lastEnd = 0.0;
        bool contiguous = true;
        transport.play();

        for (int block = 0; block < (int) (3.0 * sampleRate / blockSize); ++block)
        {
            transport.advance (blockSize, sampleRate, [&] (int, int, double startBeat, double endBeat, double)
            {
                if (juce::exactlyEqual (startBeat, 0.0) && lastEnd > 0.0)
                    ++wraps;
                else if (std::abs (startBeat - lastEnd) > 1.0e-9)
                    contiguous = false;

                lastEnd = endBeat;
            });
        }

        check (wraps == 1, "in 3 secondi (6 battiti) il loop di 4 battiti riparte una volta");
        check (contiguous, "tra un segmento e l'altro il tempo non salta");
        check (std::abs (transport.getPositionInBeats() - 2.0) < 0.05, "dopo il giro la posizione e' circa 2 battiti");
    }

    std::cout << "Transport con il loop dalla battuta 3\n";
    {
        Transport transport;
        transport.setLoopStart (8.0);
        transport.setLoop (true, 4.0); // dalla battuta 3, una battuta
        auto wrappedTo = -1.0;
        auto lastEnd = 0.0;
        transport.play();

        // 7 secondi = 14 battiti: dall'inizio si arriva al loop (battito 8), alla fine (12) torna a 8, poi a 10
        for (int block = 0; block < (int) (7.0 * sampleRate / blockSize); ++block)
            transport.advance (blockSize, sampleRate, [&] (int, int, double startBeat, double endBeat, double)
            {
                if (startBeat < lastEnd - 1.0e-9)
                    wrappedTo = startBeat;

                lastEnd = endBeat;
            });

        check (juce::exactlyEqual (wrappedTo, 8.0) && std::abs (transport.getPositionInBeats() - 10.0) < 0.05,
               "partendo prima del loop si entra, e alla fine si torna al suo inizio (non all'inizio del brano)");
        check (juce::exactlyEqual (transport.getLoopEnd(), 12.0), "la fine del loop = inizio + lunghezza");
    }

    std::cout << "Sequencer\n";
    {
        Transport transport;
        transport.setLoop (false, 16.0);
        const NoteList notes { { 60, 1.0, 0.5, 100 } }; // Do centrale, battito 1, lunga mezzo battito
        const auto events = play (transport, notes, 48000);

        check (events.size() == 2, "una nota produce un note-on e un note-off");

        if (events.size() == 2)
        {
            check (events[0].isNoteOn && near (events[0].sample, 24000), "note-on al campione 24000 (battito 1)");
            check (! events[1].isNoteOn && near (events[1].sample, 36000), "note-off al campione 36000 (battito 1,5)");
        }
    }

    std::cout << "Sequencer con nota a cavallo della fine del loop\n";
    {
        Transport transport;
        transport.setLoop (true, 4.0);
        const NoteList notes { { 64, 3.5, 1.0, 100 } }; // finirebbe dopo la fine del loop
        const auto events = play (transport, notes, 4 * 24000 + 12000);

        check (events.size() == 2, "un note-on e un note-off");

        if (events.size() == 2)
        {
            check (events[0].isNoteOn && near (events[0].sample, 84000), "note-on al battito 3,5");
            check (! events[1].isNoteOn && near (events[1].sample, 96000), "note-off quando il loop riparte, nessuna nota appesa");
        }
    }

    std::cout << "Sequencer con stop\n";
    {
        Transport transport;
        transport.setLoop (false, 16.0);
        MidiSequencer sequencer;
        juce::MidiBuffer midi;
        const NoteList notes { { 67, 0.0, 8.0, 100 } };
        transport.play();
        transport.advance (blockSize, sampleRate, [&] (int offset, int length, double startBeat, double endBeat, double beatsPerSample)
        {
            sequencer.render (notes, offset, length, startBeat, endBeat, beatsPerSample, midi);
        });
        midi.clear();
        sequencer.allNotesOff (midi, 0);

        check (midi.getNumEvents() == 1 && (*midi.begin()).getMessage().isNoteOff(), "allo stop la nota lunga viene spenta");
    }
}
