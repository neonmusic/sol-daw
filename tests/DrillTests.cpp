// Test del Drill: Chance a 0 il suono passa identico; lo schema è lo stesso in ogni battuta (o cambia con Evolves) e
// DRILL NOW riempie tutto; Repeat ripete il pezzo che parte sul passo, Pitch lo alza a ogni ripetizione, Decay lo
// abbassa, Ramp lo infittisce; Reverse suona al contrario quello che è appena passato; Tape stop frena e si spegne;
// Scatter mette pezzi di prima; niente click; i punti di partenza non esplodono; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/DrillProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 500;
    constexpr double bpm = 120.0;
    constexpr int samplesPerBeat = 24000, stepSamples = 6000; // a 120 BPM, la griglia a 1/16

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    // Il brano che suona dall'inizio, a 120 BPM in 4/4
    struct SongHead final : public juce::AudioPlayHead
    {
        double ppq = 0.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setPpqPosition (ppq);
            info.setTimeSignature (TimeSignature { 4, 4 });
            info.setIsPlaying (true);
            return info;
        }
    };

    // Un Drill semplice: tutti i passi trapanati, solo Repeat, niente varietà; poi i valori che servono al test
    std::unique_ptr<DrillProcessor> makeDrill (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto drill = std::make_unique<DrillProcessor>();
        drill->prepareToPlay (rate, blockSize);

        for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> {
                 { "chance", 1.0f }, { "grid", 2.0f }, { "length", 0.0f }, { "variety", 0.0f }, { "mix", 1.0f },
                 { "repeat", 2.0f }, { "ramp", 0.0f }, { "pitch", 0.0f }, { "decay", 0.0f },
                 { "reverse", 0.0f }, { "tape", 0.0f }, { "scatter", 0.0f }, { "evolve", 0.0f } })
            set (*drill, id, value);

        for (const auto& [id, value] : values)
            set (*drill, id, value);

        drill->reset();
        return drill;
    }

    struct Result
    {
        std::vector<float> input, left, right;
    };

    Result run (DrillProcessor& drill, int total, const std::function<float (int)>& source)
    {
        SongHead head;
        drill.setPlayHead (&head);
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        Result result;

        for (int start = 0; start < total; start += blockSize)
        {
            head.ppq = (double) start / (double) samplesPerBeat;

            for (int i = 0; i < blockSize; ++i)
            {
                const auto value = source (start + i);
                result.input.push_back (value);
                buffer.setSample (0, i, value);
                buffer.setSample (1, i, value);
            }

            drill.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                result.left.push_back (buffer.getSample (0, i));
                result.right.push_back (buffer.getSample (1, i));
            }
        }

        drill.setPlayHead (nullptr);
        return result;
    }

    float noise (int n)
    {
        auto x = (juce::uint32) n * 2654435761u + 12345u;
        x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
        return (float) (x & 0xffff) / 32768.0f - 1.0f;
    }

    float sine (int n, double hz) { return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) n / rate); }

    // Quante volte la linea passa per lo zero salendo, da from a to
    int crossings (const std::vector<float>& signal, int from, int to)
    {
        auto count = 0;

        for (int i = from + 1; i < to; ++i)
            if (signal[(size_t) i - 1] < 0.0f && signal[(size_t) i] >= 0.0f)
                ++count;

        return count;
    }

    float rms (const std::vector<float>& signal, int from, int to)
    {
        double sum = 0.0;

        for (int i = from; i < to; ++i)
            sum += (double) signal[(size_t) i] * signal[(size_t) i];

        return (float) std::sqrt (sum / std::max (1, to - from));
    }
}

void runDrillTests()
{
    std::cout << "\nDrill\n";

    {
        auto created = Effects::create ("drill");
        bool listed = false;

        for (const auto& kind : Effects::all())
            listed = listed || (kind.type == "drill" && kind.category == "Rhythm & Glitch");

        check (dynamic_cast<DrillProcessor*> (created.get()) != nullptr && Effects::nameOf ("drill") == "Drill" && listed
                   && created->getLatencySamples() == 0,
               "il Drill si crea dal suo tipo, sta in Rhythm & Glitch e non ritarda il suono");
    }

    {
        auto drill = makeDrill ({ { "chance", 0.0f }, { "reverse", 0.5f }, { "tape", 0.3f } });
        const auto result = run (*drill, 4 * samplesPerBeat * 2, noise);
        auto identical = true;

        for (size_t i = 0; i < result.input.size(); ++i)
            identical = identical && result.left[i] == result.input[i] && result.right[i] == result.input[i];

        check (identical, "Chance a 0: il suono passa identico");
    }

    {
        DrillProcessor::Settings settings;
        settings.seed = 42;
        const auto same = [] (const DrillProcessor::Plan& a, const DrillProcessor::Plan& b)
        {
            if (a.numEvents != b.numEvents)
                return false;

            for (int e = 0; e < a.numEvents; ++e)
                if (a.events[(size_t) e].startStep != b.events[(size_t) e].startStep || a.events[(size_t) e].steps != b.events[(size_t) e].steps
                    || a.events[(size_t) e].action != b.events[(size_t) e].action)
                    return false;

            return true;
        };

        const auto first = DrillProcessor::plan (settings, 0);
        const auto repeated = same (first, DrillProcessor::plan (settings, 7));
        settings.evolve = true;
        auto changes = false;

        for (int bar = 1; bar < 9; ++bar)
            changes = changes || ! same (DrillProcessor::plan (settings, 0), DrillProcessor::plan (settings, bar));

        settings.evolve = false;
        settings.seed = 43;
        const auto otherSeed = ! same (first, DrillProcessor::plan (settings, 0));

        settings.chance = 0.0f;
        const auto none = DrillProcessor::plan (settings, 0).numEvents == 0;
        settings.drillNow = true;
        const auto full = DrillProcessor::plan (settings, 0);
        auto covered = 0;

        for (int e = 0; e < full.numEvents; ++e)
            covered += full.events[(size_t) e].steps;

        check (first.numEvents > 0 && repeated && changes && otherSeed && none && covered == full.steps && full.steps == 16,
               "lo schema: uguale in ogni battuta, diverso con Evolves e con un altro seed; Chance 0 niente, DRILL NOW tutti i 16 passi");
    }

    {
        // Repeat: il secondo pezzo da 1/32 è il primo, ripetuto
        auto drill = makeDrill();
        const auto result = run (*drill, 2 * stepSamples, noise);
        auto worst = 0.0f;

        for (int i = 200; i < 2800; ++i)
            worst = std::max (worst, std::abs (result.left[(size_t) (3000 + i)] - result.input[(size_t) i]));

        check (worst < 1.0e-4f, "Repeat: il pezzo che parte sul passo si ripete (differenza " + juce::String (worst, 6) + ")");
    }

    {
        // Pitch +12: la prima ripetizione un'ottava sopra, la seconda due
        auto drill = makeDrill ({ { "length", 2.0f }, { "pitch", 12.0f } });
        const auto result = run (*drill, samplesPerBeat, [] (int n) { return sine (n, 200.0); });
        const auto original = crossings (result.input, 200, 2800);
        const auto up = crossings (result.left, 3200, 5800);
        const auto twoUp = crossings (result.left, 6200, 8800);
        check (original >= 9 && original <= 12 && std::abs (up - 2 * original) <= 2 && std::abs (twoUp - 4 * original) <= 3,
               "Pitch +12: la ripetizione sale di un'ottava e poi di due (" + juce::String (original) + ", " + juce::String (up) + ", "
                   + juce::String (twoUp) + " giri)");
    }

    {
        // Decay: ogni ripetizione più piano; Ramp: le ripetizioni si infittiscono
        auto drill = makeDrill ({ { "length", 2.0f }, { "decay", 1.0f } });
        const auto result = run (*drill, samplesPerBeat, noise);
        const auto firstRms = rms (result.left, 200, 2800);
        const auto thirdRms = rms (result.left, 6200, 8800);

        auto count = [] (float rampAmount)
        {
            auto start = 0.0, slice = DrillProcessor::repeatBeats (2);
            auto slices = 0;

            while (start < 1.0)
            {
                ++slices;
                start += slice;
                slice = DrillProcessor::nextSliceBeats (DrillProcessor::repeatBeats (2), 1.0, start, rampAmount);
            }

            return slices;
        };

        check (thirdRms < 0.25f * firstRms && count (1.0f) > count (0.0f) && count (0.0f) == 8 && count (-1.0f) < 8,
               "Decay abbassa le ripetizioni; Ramp le infittisce (" + juce::String (count (1.0f)) + " invece di 8) o le allarga");
    }

    {
        // Reverse: dal secondo passo suona al contrario il passo prima
        auto drill = makeDrill ({ { "reverse", 1.0f } });
        const auto result = run (*drill, 2 * stepSamples, noise);
        auto worst = 0.0f;

        for (int k = 300; k < stepSamples - 300; ++k)
            worst = std::max (worst, std::abs (result.left[(size_t) (stepSamples + k)] - result.input[(size_t) (stepSamples - 1 - k)]));

        check (worst < 1.0e-4f, "Reverse: suona al contrario quello che è appena passato (differenza " + juce::String (worst, 6) + ")");
    }

    {
        // Tape stop: frena (meno giri nella seconda metà) e alla fine tace
        auto drill = makeDrill ({ { "tape", 1.0f }, { "length", 2.0f } });
        const auto result = run (*drill, samplesPerBeat, [] (int n) { return sine (n, 440.0); });
        const auto start = crossings (result.left, 0, 6000);
        const auto late = crossings (result.left, 12000, 18000);
        const auto ending = rms (result.left, 23000, 23900);
        check (late < start * 6 / 10 && ending < 0.02f,
               "Tape stop: il nastro frena (" + juce::String (start) + " giri, poi " + juce::String (late) + ") e si ferma");
    }

    {
        // Scatter: in un passo della seconda battuta suona un pezzo di qualche passo prima
        auto drill = makeDrill ({ { "scatter", 1.0f } });
        const auto result = run (*drill, 8 * samplesPerBeat, noise);
        auto found = 0;

        for (int step = 18; step < 22; ++step)
            for (int back = 1; back <= 8; ++back)
            {
                auto worst = 0.0f;

                for (int k = 300; k < stepSamples - 300; k += 7)
                {
                    const auto n = step * stepSamples + k;
                    worst = std::max (worst, std::abs (result.left[(size_t) n] - result.input[(size_t) (n - back * stepSamples)]));
                }

                if (worst < 1.0e-4f)
                {
                    ++found;
                    break;
                }
            }

        check (found == 4, "Scatter: ogni passo è un pezzo preso da qualche passo prima (" + juce::String (found) + " su 4)");
    }

    {
        // Niente click: un seno basso attraverso il Drill'n'bass roll, quattro battute
        auto drill = makeDrill();
        drill->applyStartingPoint (DrillProcessor::startingPoints()[0]);
        drill->reset();
        const auto result = run (*drill, 16 * samplesPerBeat, [] (int n) { return sine (n, 100.0); });
        auto jump = 0.0f;

        for (size_t i = 1; i < result.left.size(); ++i)
            jump = std::max (jump, std::abs (result.left[i] - result.left[i - 1]));

        check (jump < 0.06f, "niente click: il salto più grande fra due campioni è " + juce::String (jump, 4));
    }

    {
        // I punti di partenza su una batteria finta: niente esplode
        juce::StringArray problems, names;

        for (const auto& point : DrillProcessor::startingPoints())
        {
            auto drill = makeDrill();
            drill->applyStartingPoint (point);
            drill->reset();
            names.addIfNotAlreadyThere (point.name);
            const auto result = run (*drill, 8 * samplesPerBeat, [] (int n)
            {
                const auto inBeat = n % (samplesPerBeat / 2);
                return 0.8f * std::exp (-(float) inBeat / 2000.0f) * noise (n);
            });
            auto peak = 0.0f;
            auto finite = true;

            for (auto value : result.left)
            {
                finite = finite && std::isfinite (value);
                peak = std::max (peak, std::abs (value));
            }

            if (! finite || peak > 1.2f)
                problems.add (point.name + " (" + juce::String (peak, 2) + ")");
        }

        check (problems.isEmpty() && names.size() == (int) DrillProcessor::startingPoints().size() && names.size() == 9,
               "i 9 punti di partenza suonano senza esplodere" + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));
    }

    {
        // Il brano ricorda tutto (anche lo schema)
        DrillProcessor first;
        first.applyStartingPoint (DrillProcessor::startingPoints()[3]);
        first.generate();
        const auto seed = first.parameters.getRawParameterValue ("seed")->load();
        juce::MemoryBlock saved;
        first.getStateInformation (saved);
        DrillProcessor second;
        second.setStateInformation (saved.getData(), (int) saved.getSize());
        auto same = true;

        for (const auto* id : { "chance", "grid", "length", "variety", "scatter", "reverse", "seed" })
            same = same && std::abs (first.parameters.getRawParameterValue (id)->load() - second.parameters.getRawParameterValue (id)->load()) < 1.0e-6f;

        check (same && seed > 1.0f && second.parameters.state.getProperty ("startingPoint").toString() == "Glitch shuffle",
               "il brano ricorda le manopole, lo schema (seed) e il punto di partenza");
    }
}
