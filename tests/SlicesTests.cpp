// Test del trova-colpi (Onsets) e delle Fette: colpi in posti noti, colpi deboli e sensibilità,
// fette in parti uguali, ordine e limiti delle fette, testo dello stato, clip dalle fette.

#include "../src/Onsets.h"
#include "../src/sampler/Slices.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 44100.0;

    // Un suono di prova: colpi di rumore che si spengono (charleston/rullante) e una cassa grave,
    // su un fondo di rumore leggerissimo (-70 dB)
    struct Hit { double time; float level; bool kick; };

    juce::AudioBuffer<float> makeHits (const std::vector<Hit>& hits, double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * sampleRate));
        juce::Random random (7);

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto background = (random.nextFloat() * 2.0f - 1.0f) * 0.0003f;
            audio.setSample (0, i, background);
            audio.setSample (1, i, background);
        }

        for (const auto& hit : hits)
        {
            const auto start = (int) (hit.time * sampleRate);

            for (int i = 0; i < (int) (0.2 * sampleRate) && start + i < audio.getNumSamples(); ++i)
            {
                const auto t = (float) (i / sampleRate);
                const auto value = hit.kick ? std::sin (juce::MathConstants<float>::twoPi * 55.0f * t) * std::exp (-t * 18.0f)
                                            : (random.nextFloat() * 2.0f - 1.0f) * std::exp (-t * 40.0f);

                for (int channel = 0; channel < 2; ++channel)
                    audio.addSample (channel, start + i, value * hit.level);
            }
        }

        return audio;
    }

    // Ogni colpo atteso ha un colpo trovato vicino: al massimo 6 ms prima o 1 ms dopo
    bool matches (const std::vector<Onsets::Onset>& found, const std::vector<double>& expected)
    {
        if (found.size() != expected.size())
            return false;

        for (size_t i = 0; i < found.size(); ++i)
        {
            const auto difference = found[i].sample / sampleRate - expected[i];

            if (difference < -0.006 || difference > 0.001)
                return false;
        }

        return true;
    }

    juce::String timesOf (const std::vector<Onsets::Onset>& found)
    {
        juce::StringArray times;

        for (const auto& onset : found)
            times.add (juce::String (onset.sample / sampleRate, 3));

        return times.joinIntoString (" ");
    }
}

void runSlicesTests()
{
    std::cout << "Trova-colpi\n";
    {
        const std::vector<Hit> hits { { 0.1, 0.8, true }, { 0.35, 0.6, false }, { 0.6, 0.8, true }, { 0.85, 0.5, false }, { 1.1, 0.7, false } };
        const auto audio = makeHits (hits, 1.5);
        const auto found = Onsets::find (audio, sampleRate, 0.5f);
        check (matches (found, { 0.1, 0.35, 0.6, 0.85, 1.1 }), "trova casse e colpi di rumore al posto giusto (trovati: " + timesOf (found) + ")");

        check (Onsets::find (makeHits ({}, 1.0), sampleRate, 1.0f).empty(), "nel silenzio (fondo leggerissimo) non trova niente");

        // Un colpo leggero ("ghost note") nella coda di uno forte: lo trova solo la sensibilità alta
        const auto withGhost = makeHits ({ { 0.1, 0.8, false }, { 0.17, 0.12, false }, { 0.5, 0.8, false } }, 0.8);
        const auto fewer = Onsets::find (withGhost, sampleRate, 0.0f);
        const auto more = Onsets::find (withGhost, sampleRate, 1.0f);
        check (matches (fewer, { 0.1, 0.5 }) && matches (more, { 0.1, 0.17, 0.5 }),
               "il colpo leggero nella coda di uno forte: con sensibilità bassa no (" + timesOf (fewer) + "), alta sì (" + timesOf (more) + ")");

        const auto close = makeHits ({ { 0.1, 0.8, false }, { 0.12, 0.8, false }, { 0.5, 0.8, false } }, 0.8);
        check (Onsets::find (close, sampleRate, 1.0f).size() == 2, "due colpi a 20 millesimi contano come uno");

        const auto fromStart = makeHits ({ { 0.0, 0.8, true }, { 0.5, 0.8, true } }, 1.0);
        const auto first = Onsets::find (fromStart, sampleRate, 0.5f);
        check (! first.empty() && first.front().sample == 0, "un suono che parte subito ha un colpo all'inizio");
    }

    std::cout << "Fette\n";
    {
        check (Slices::equal (4) == Slices::List { 0.0f, 0.25f, 0.5f, 0.75f }, "4 parti uguali");
        check ((int) Slices::equal (500).size() == Slices::maxSlices, "al massimo 64 fette");

        const auto tidied = Slices::tidy ({ 0.5f, 0.25f, 0.25f, 1.2f, -0.3f, 0.99999f });
        check (tidied == Slices::List { 0.0f, 0.25f, 0.5f }, "in ordine, senza doppioni, la prima a 0, niente fuori dal campione");

        check (Slices::fromText (Slices::toText ({ 0.0f, 0.125f, 0.6f })) == Slices::List { 0.0f, 0.125f, 0.6f },
               "le fette si scrivono e si rileggono uguali");
        check (Slices::fromText ("") == Slices::List { 0.0f }, "senza fette resta la prima, tutto il campione");

        AudioSample sample;
        sample.sampleRate = sampleRate;
        sample.audio = makeHits ({ { 0.0, 0.8, true }, { 0.5, 0.6, false }, { 1.0, 0.8, true }, { 1.5, 0.6, false } }, 2.0);
        const auto slices = Slices::fromOnsets (sample, 0.5f);
        auto near = [] (float value, float expected) { return std::abs (value - expected) < 0.004f; };
        check (slices.size() == 4 && juce::exactlyEqual (slices[0], 0.0f) && near (slices[1], 0.25f) && near (slices[2], 0.5f) && near (slices[3], 0.75f),
               "dai colpi: una fetta per colpo, la prima all'inizio");

        // 2 secondi a 120 BPM = 4 battiti: le fette a 0, 1, 2 e 3 battiti
        const auto clip = Slices::makeClip ({ 0.0f, 0.25f, 0.5f, 0.75f }, 2.0, 120.0, "break");
        auto notesOk = clip.notes.size() == 4;

        for (size_t i = 0; i < clip.notes.size() && notesOk; ++i)
            notesOk = clip.notes[i].pitch == Slices::firstNote + (int) i && std::abs (clip.notes[i].start - (double) i) < 1.0e-6
                      && std::abs (clip.notes[i].length - 1.0) < 1.0e-6 && clip.notes[i].trackerColumn == 0;

        check (notesOk, "il clip suona le fette in ordine, una nota per fetta dal C-3, al tempo del brano");
        check (juce::exactlyEqual (clip.length, 4.0) && juce::exactlyEqual (clip.loopLength, 4.0) && clip.showInTracker && clip.name == "break",
               "il clip è lungo battute intere e si apre nel Tracker");
        check (juce::exactlyEqual (Slices::makeClip ({ 0.0f }, 2.5, 120.0, {}).length, 8.0), "5 battiti diventano 2 battute");
    }
}
