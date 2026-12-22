// Test delle misure del riferimento: il tempo di un ritmo noto (anche lento, senza raddoppiarlo),
// la tonalità di giri di accordi (dal suono e dalle note), le fasce di energia di toni bassi e acuti,
// lo stereo (mono e largo), le parole delle misure e il suono passato dal thread audio a pezzi.

#include "../src/Analysis.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 44100.0;

    // Un colpo breve di rumore a ogni battito
    juce::AudioBuffer<float> clicks (double bpm, double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * rate));
        audio.clear();
        juce::Random random (7);
        const auto period = 60.0 / bpm * rate;

        for (auto beat = 0.0; beat < audio.getNumSamples(); beat += period)
        {
            for (int i = 0; i < (int) (0.03 * rate) && (int) beat + i < audio.getNumSamples(); ++i)
            {
                const auto value = (random.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / (float) (0.006 * rate)) * 0.8f;
                audio.setSample (0, (int) beat + i, value);
                audio.setSample (1, (int) beat + i, value);
            }
        }

        return audio;
    }

    double frequencyOf (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }

    // Un giro di accordi, due secondi l'uno, con un po' di armoniche
    juce::AudioBuffer<float> chords (const std::vector<std::vector<int>>& progression)
    {
        juce::AudioBuffer<float> audio (2, (int) (progression.size() * 2.0 * rate));
        audio.clear();

        for (size_t c = 0; c < progression.size(); ++c)
        {
            const auto offset = (int) (c * 2.0 * rate);

            for (auto midi : progression[c])
                for (int harmonic = 1; harmonic <= 3; ++harmonic)
                    for (int i = 0; i < (int) (2.0 * rate); ++i)
                    {
                        const auto value = 0.1f / (float) harmonic
                                         * (float) std::sin (juce::MathConstants<double>::twoPi * frequencyOf (midi) * harmonic * i / rate);
                        audio.addSample (0, offset + i, value);
                        audio.addSample (1, offset + i, value);
                    }
        }

        return audio;
    }

    juce::AudioBuffer<float> tone (double frequency, double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * rate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto value = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate);
            audio.setSample (0, i, value);
            audio.setSample (1, i, value);
        }

        return audio;
    }

    int loudestBand (const Analysis::Balance& balance)
    {
        return (int) std::distance (balance.bandsDb.begin(), std::max_element (balance.bandsDb.begin(), balance.bandsDb.end()));
    }

    NoteList notesOf (const std::vector<std::vector<int>>& progression)
    {
        NoteList notes;

        for (size_t c = 0; c < progression.size(); ++c)
            for (auto pitch : progression[c])
                notes.push_back ({ pitch, c * 4.0, 4.0 });

        return notes;
    }
}

void runAnalysisTests()
{
    std::cout << "Misure: il tempo\n";
    {
        const auto fast = Analysis::measureReference (clicks (128.0, 30.0), rate);
        check (fast.bpm.has_value() && std::abs (*fast.bpm - 128.0) < 1.5, "un ritmo a 128 BPM: circa 128");

        const auto slow = Analysis::measureReference (clicks (100.0, 30.0), rate);
        check (slow.bpm.has_value() && std::abs (*slow.bpm - 100.0) < 1.5, "un ritmo a 100 BPM: 100, non il doppio");

        const auto steady = Analysis::measureReference (tone (440.0, 10.0), rate);
        check (! steady.bpm.has_value(), "un suono fermo, senza colpi: nessun tempo");
    }

    std::cout << "Misure: la tonalita\n";
    {
        // La minore: Am, Dm, Em, Am. Do maggiore: C, F, G, C
        const std::vector<std::vector<int>> aMinor { { 57, 60, 64 }, { 62, 65, 69 }, { 64, 67, 71 }, { 57, 60, 64 }, { 69, 72, 76 } };
        const std::vector<std::vector<int>> cMajor { { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 60, 64, 67 }, { 72, 76, 79 } };

        const auto minor = Analysis::measureReference (chords (aMinor), rate);
        check (minor.key.has_value() && Analysis::keyName (*minor.key) == "A minor", "un giro in La minore suona La minore");

        const auto major = Analysis::measureReference (chords (cMajor), rate);
        check (major.key.has_value() && Analysis::keyName (*major.key) == "C major", "un giro in Do maggiore suona Do maggiore");

        const auto minorNotes = notesOf (aMinor), majorNotes = notesOf (cMajor);
        const auto fromMinorNotes = Analysis::keyOfNotes ({ &minorNotes });
        const auto fromMajorNotes = Analysis::keyOfNotes ({ &majorNotes });
        check (fromMinorNotes.has_value() && Analysis::keyName (*fromMinorNotes) == "A minor"
                   && fromMajorNotes.has_value() && Analysis::keyName (*fromMajorNotes) == "C major",
               "le stesse tonalità dalle note scritte");

        const NoteList none;
        check (! Analysis::keyOfNotes ({ &none }).has_value(), "senza note nessuna tonalità");
        check (Analysis::keyName ({ 10, false, 0.0 }) == "Bb major" && Analysis::keyName ({ 6, true, 0.0 }) == "F# minor",
               "i nomi delle tonalità in italiano");
    }

    std::cout << "Misure: fasce e stereo\n";
    {
        const auto sub = Analysis::measureReference (tone (40.0, 4.0), rate).balance;
        const auto middle = Analysis::measureReference (tone (1000.0, 4.0), rate).balance;
        const auto air = Analysis::measureReference (tone (10000.0, 4.0), rate).balance;
        check (sub.valid && loudestBand (sub) == 0, "un tono a 40 Hz sta nel Sub");
        check (middle.valid && loudestBand (middle) == 2, "un tono a 1000 Hz sta nei Medi");
        check (air.valid && loudestBand (air) == 4 && air.bandsDb[0] < -40.0, "un tono a 10000 Hz sta nell'Aria, niente nel Sub");
        check (std::abs (middle.peakDb - 20.0 * std::log10 (0.5)) < 0.1, "il picco di un tono a metà volume: -6 dB");

        check (middle.width < 0.01 && Analysis::widthName (middle.width) == "mono", "i due lati uguali: mono");

        juce::AudioBuffer<float> wide (2, (int) (4.0 * rate));
        juce::Random random (11);

        for (int i = 0; i < wide.getNumSamples(); ++i)
        {
            wide.setSample (0, i, random.nextFloat() - 0.5f);
            wide.setSample (1, i, random.nextFloat() - 0.5f);
        }

        const auto wideBalance = Analysis::measureReference (wide, rate).balance;
        check (std::abs (wideBalance.width - 0.5) < 0.05 && Analysis::widthName (wideBalance.width) == "wide",
               "due lati diversi: largo");

        juce::AudioBuffer<float> silence (2, (int) rate);
        silence.clear();
        check (! Analysis::measureReference (silence, rate).balance.valid, "il silenzio non ha misure");

        check (Analysis::dynamicsName (6.0) == "very compressed" && Analysis::dynamicsName (16.0) == "open",
               "le parole della dinamica");
    }

    std::cout << "Misure: il tuo pezzo, a pezzi\n";
    {
        // Lo stesso suono dato tutto insieme o a pezzi dal thread audio dà le stesse fasce
        const auto sound = chords ({ { 48, 55, 64 }, { 41, 57, 72 } });
        Analysis::FrameAnalyser whole (rate, 1024), pieces (rate, 1024);
        std::vector<Analysis::FrameStats> wholeFrames, pieceFrames;
        whole.push (sound.getReadPointer (0), sound.getReadPointer (1), sound.getNumSamples(), wholeFrames);

        Analysis::Capture capture;
        std::vector<float> left, right;

        for (int start = 0; start < sound.getNumSamples(); start += 512)
        {
            const auto size = std::min (512, sound.getNumSamples() - start);
            juce::AudioBuffer<float> block (2, size);

            for (int channel = 0; channel < 2; ++channel)
                block.copyFrom (channel, 0, sound, channel, start, size);

            capture.write (block, size);

            if ((start / 512) % 7 == 0)
                if (capture.read (left, right) > 0)
                    pieces.push (left.data(), right.data(), (int) left.size(), pieceFrames);
        }

        if (capture.read (left, right) > 0)
            pieces.push (left.data(), right.data(), (int) left.size(), pieceFrames);

        const auto a = Analysis::summarise (wholeFrames), b = Analysis::summarise (pieceFrames);
        auto same = a.valid && b.valid && wholeFrames.size() == pieceFrames.size();

        for (int band = 0; band < Analysis::numBands; ++band)
            same = same && std::abs (a.bandsDb[(size_t) band] - b.bandsDb[(size_t) band]) < 1.0e-6;

        check (same, "il suono passato a pezzi dal thread audio misura come quello intero");
    }
}
