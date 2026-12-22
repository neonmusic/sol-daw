// Test del Drum Bus: con Mix a 0 il suono passa identico (solo in ritardo, quanto dichiarato) e con tutto a zero
// quasi identico; Glue comprime di più girandolo e Key HPF lo fa pompare meno sulla cassa; Punch alza o abbassa
// l'attacco, Body la coda, e un suono fermo non cambia; Drive aggiunge armoniche (Vintage le pari); Boom e Air
// alzano le loro frequenze; Width stringe e allarga lasciando i bassi al centro; Auto gain tiene il volume; i colpi
// si contano; i punti di partenza non fanno esplodere niente; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/DrumBusProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    float get (DrumBusProcessor& drumBus, const juce::String& id) { return drumBus.parameters.getRawParameterValue (id)->load(); }

    // Un Drum Bus "neutro": niente Glue, niente Drive, niente Auto gain; poi i valori che servono al test
    std::unique_ptr<DrumBusProcessor> makeDrumBus (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto drumBus = std::make_unique<DrumBusProcessor>();
        drumBus->prepareToPlay (rate, blockSize);
        set (*drumBus, "glue", 0.0f);
        set (*drumBus, "drive", 0.0f);
        set (*drumBus, "autoGain", 0.0f);

        for (const auto& [id, value] : values)
            set (*drumBus, id, value);

        drumBus->reset();
        return drumBus;
    }

    struct Stereo
    {
        std::vector<float> left, right;
    };

    Stereo run (DrumBusProcessor& drumBus, double seconds, const std::function<float (int, int)>& input)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        Stereo out;

        for (int start = 0; start < total; start += blockSize)
        {
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (channel, i, input (start + i, channel));

            drumBus.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                out.left.push_back (buffer.getSample (0, i));
                out.right.push_back (buffer.getSample (1, i));
            }
        }

        return out;
    }

    float rmsDb (const std::vector<float>& samples, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += samples[i] * samples[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    float peakDb (const std::vector<float>& samples, double from, double to)
    {
        auto peak = 0.0f;

        for (auto i = (size_t) (from * rate); i < std::min (samples.size(), (size_t) (to * rate)); ++i)
            peak = std::max (peak, std::abs (samples[i]));

        return juce::Decibels::gainToDecibels (peak, -120.0f);
    }

    // Quanto c'è di una frequenza (Goertzel), in dB
    float levelAt (const std::vector<float>& samples, double hz, double from, double to)
    {
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));
        const auto w = twoPi * hz / rate;
        double re = 0.0, im = 0.0;

        for (auto i = a; i < b; ++i)
        {
            re += samples[i] * std::cos (w * (double) i);
            im -= samples[i] * std::sin (w * (double) i);
        }

        return (float) (20.0 * std::log10 (std::max (1.0e-12, 2.0 * std::sqrt (re * re + im * im) / (double) (b - a))));
    }

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int n, int) { return amplitude * (float) std::sin (twoPi * hz * n / rate); };
    }

    // Una batteria finta, 120 bpm: la cassa su ogni battito (un seno che scende da 120 a 50 Hz), il rullante sul 2 e
    // sul 4 (rumore), il charleston sugli ottavi (rumore corto)
    struct Drums
    {
        std::vector<float> samples;
        int hits = 0;

        explicit Drums (double seconds, float kickLevel = 0.8f, float hatLevel = 0.15f)
        {
            samples.assign ((size_t) (seconds * rate), 0.0f);
            juce::Random random (7);
            const auto beat = (int) (rate * 0.5);

            for (int start = 0, count = 0; start < (int) samples.size(); start += beat / 2, ++count)
            {
                const auto onBeat = count % 2 == 0;
                const auto snare = count % 4 == 2;
                ++hits;
                auto phase = 0.0;

                for (int i = 0; i < (int) (rate * 0.4) && start + i < (int) samples.size(); ++i)
                {
                    const auto t = i / rate;
                    auto value = 0.0f;

                    if (onBeat)
                    {
                        phase += twoPi * (50.0 + 70.0 * std::exp (-t / 0.03)) / rate;
                        value += kickLevel * (float) (std::sin (phase) * std::exp (-t / 0.15));
                    }

                    if (snare)
                        value += 0.5f * (random.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-t / 0.12);

                    value += hatLevel * (random.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-t / 0.03);
                    samples[(size_t) (start + i)] += value;
                }
            }
        }

        std::function<float (int, int)> input() const
        {
            return [this] (int n, int) { return n < (int) samples.size() ? samples[(size_t) n] : 0.0f; };
        }
    };

    // Un colpo: un seno a 200 Hz che parte di netto e si spegne piano (250 ms), uno ogni secondo
    std::function<float (int, int)> hits()
    {
        return [] (int n, int)
        {
            const auto t = std::fmod (n / rate, 1.0);
            return 0.5f * (float) (std::sin (twoPi * 200.0 * t) * std::exp (-t / 0.25));
        };
    }

    // Quanto è più forte l'attacco della coda, nel colpo del secondo 2
    float attackOverTail (const Stereo& out, int latency)
    {
        const auto shift = latency / rate;
        return peakDb (out.left, 2.0 + shift, 2.006 + shift) - peakDb (out.left, 2.15 + shift, 2.25 + shift);
    }
}

void runDrumBusTests()
{
    std::cout << "\nDrum Bus\n";

    {
        auto created = Effects::create ("drumBus");
        check (dynamic_cast<DrumBusProcessor*> (created.get()) != nullptr && Effects::nameOf ("drumBus") == "Drum Bus", "Si crea dalla lista degli effetti");
    }

    {
        const auto glue = DrumBusProcessor::glueFor (0.5f, 3.0f, 6.0f, DrumBusProcessor::Character::clean);
        const auto full = DrumBusProcessor::glueFor (1.0f, 3.0f, 6.0f, DrumBusProcessor::Character::vintage);
        check (std::abs (glue.thresholdDb + 15.0f) < 0.01f && std::abs (glue.ratio - 2.5f) < 0.01f && std::abs (glue.kneeDb - 9.0f) < 0.01f
                   && std::abs (full.thresholdDb + 30.0f) < 0.01f && std::abs (full.ratio - 3.0f) < 0.01f && std::abs (full.kneeDb - 18.0f) < 0.01f,
               "Glue muove insieme soglia, ratio e ginocchio");
    }

    {
        // Mix a 0: il suono identico, solo in ritardo quanto dichiarato
        auto drumBus = makeDrumBus ({ { "glue", 0.8f }, { "drive", 0.8f }, { "punch", 1.0f }, { "boom", 1.0f }, { "mix", 0.0f } });
        const auto latency = drumBus->getLatencySamples();
        const Drums drums (2.0);
        const auto out = run (*drumBus, 2.0, drums.input());
        auto worst = 0.0f;

        for (size_t i = (size_t) latency; i < drums.samples.size(); ++i)
            worst = std::max (worst, std::abs (out.left[i] - drums.samples[i - (size_t) latency]));

        check (latency > 0 && worst < 1.0e-5f, "Mix 0: il suono passa identico, " + juce::String (latency) + " campioni dopo (differenza " + juce::String (worst) + ")");
    }

    {
        // Tutto a zero: quasi identico (solo i filtri del Drive)
        auto drumBus = makeDrumBus();
        const auto latency = drumBus->getLatencySamples();
        const auto out = run (*drumBus, 1.0, sine (1000.0, 0.5f));
        std::vector<float> difference;

        for (size_t i = (size_t) latency; i < out.left.size(); ++i)
            difference.push_back (out.left[i] - 0.5f * (float) std::sin (twoPi * 1000.0 * (double) (i - (size_t) latency) / rate));

        const auto error = rmsDb (difference, 0.2, 0.9) - rmsDb (out.left, 0.2, 0.9);
        check (error < -50.0f, "Tutto a zero: il suono resta quello (differenza " + juce::String (error, 1) + " dB)");
    }

    {
        // Glue: più lo giri, più comprime
        const Drums drums (3.0);
        const auto reductionWith = [&drums] (float glue, float hpf)
        {
            auto drumBus = makeDrumBus ({ { "glue", glue }, { "keyHpf", hpf }, { "attack", 1.0f } });
            auto most = 0.0f;
            juce::AudioBuffer<float> buffer (2, blockSize);
            juce::MidiBuffer midi;

            for (int start = 0; start < (int) drums.samples.size(); start += blockSize)
            {
                for (int channel = 0; channel < 2; ++channel)
                    for (int i = 0; i < blockSize; ++i)
                        buffer.setSample (channel, i, drums.input() (start + i, channel));

                drumBus->processBlock (buffer, midi);
                most = std::max (most, drumBus->getReductionDb());

                for (int i = 0; i < DrumBusProcessor::historySize; ++i)
                    most = std::max (most, drumBus->getHistory (i).reductionDb);
            }

            return most;
        };

        const auto none = reductionWith (0.0f, 20.0f), some = reductionWith (0.3f, 20.0f), lots = reductionWith (0.8f, 20.0f);
        check (none == 0.0f && some > 1.0f && lots > some + 3.0f,
               "Glue: 0 % non tocca niente, poi comprime sempre di più (" + juce::String (some, 1) + " dB, " + juce::String (lots, 1) + " dB)");

        const auto filtered = reductionWith (0.8f, 250.0f);
        check (filtered < lots - 3.0f, "Key HPF: senza i bassi Glue pompa meno sulla cassa (" + juce::String (lots, 1) + " dB -> " + juce::String (filtered, 1) + " dB)");
    }

    {
        // Punch: l'attacco su o giù rispetto alla coda
        const auto shapeWith = [] (float punch, float body)
        {
            auto drumBus = makeDrumBus ({ { "punch", punch }, { "body", body } });
            return attackOverTail (run (*drumBus, 3.0, hits()), drumBus->getLatencySamples());
        };

        const auto plain = shapeWith (0.0f, 0.0f);
        const auto punched = shapeWith (1.0f, 0.0f), softened = shapeWith (-1.0f, 0.0f);
        check (punched > plain + 4.0f && softened < plain - 4.0f,
               "Punch: l'attacco sopra la coda di " + juce::String (plain, 1) + " dB, con +100 % " + juce::String (punched, 1) + ", con -100 % " + juce::String (softened, 1));

        const auto fuller = shapeWith (0.0f, 1.0f), tighter = shapeWith (0.0f, -1.0f);
        check (fuller < plain - 3.0f && tighter > plain + 3.0f,
               "Body: la coda più forte (" + juce::String (fuller, 1) + " dB) o più corta (" + juce::String (tighter, 1) + " dB)");
    }

    {
        // Un suono fermo non cambia: Punch e Body lavorano solo sui colpi
        auto drumBus = makeDrumBus ({ { "punch", 1.0f }, { "body", 1.0f } });
        const auto out = run (*drumBus, 2.0, sine (300.0, 0.3f));
        const auto change = rmsDb (out.left, 1.0, 1.9) - juce::Decibels::gainToDecibels (0.3f / std::sqrt (2.0f));
        check (std::abs (change) < 0.3f, "Punch e Body non cambiano un suono fermo (" + juce::String (change, 2) + " dB)");
    }

    {
        // Drive: armoniche; Vintage le pari (calde), Clean quasi solo dispari
        const auto harmonicsWith = [] (int character, float drive)
        {
            auto drumBus = makeDrumBus ({ { "character", (float) character }, { "drive", drive } });
            const auto out = run (*drumBus, 1.0, sine (200.0, 0.5f));
            const auto fundamental = levelAt (out.left, 200.0, 0.3, 0.9);
            return std::make_pair (levelAt (out.left, 400.0, 0.3, 0.9) - fundamental, levelAt (out.left, 600.0, 0.3, 0.9) - fundamental);
        };

        const auto clean = harmonicsWith (0, 0.0f), driven = harmonicsWith (0, 0.8f), vintage = harmonicsWith (2, 0.8f);
        check (clean.second < -80.0f && driven.second > -40.0f,
               "Drive: la terza armonica da " + juce::String (clean.second, 0) + " dB a " + juce::String (driven.second, 0) + " dB");
        check (vintage.first > -40.0f && vintage.first > driven.first + 20.0f,
               "Vintage: le armoniche pari (la seconda a " + juce::String (vintage.first, 0) + " dB, Clean " + juce::String (driven.first, 0) + " dB)");
    }

    {
        // Boom e Air alzano le loro frequenze e lasciano stare il resto
        const auto levelWith = [] (const char* id, float amount, double hz)
        {
            auto drumBus = makeDrumBus ({ { id, amount }, { "boomTune", 55.0f } });
            const auto out = run (*drumBus, 1.0, sine (hz, 0.1f));
            return levelAt (out.left, hz, 0.4, 0.9);
        };

        const auto boomRise = levelWith ("boom", 1.0f, 55.0) - levelWith ("boom", 0.0f, 55.0);
        const auto boomMids = levelWith ("boom", 1.0f, 1000.0) - levelWith ("boom", 0.0f, 1000.0);
        check (boomRise > 9.0f && std::abs (boomMids) < 0.5f, "Boom: +" + juce::String (boomRise, 1) + " dB a 55 Hz, i medi fermi (" + juce::String (boomMids, 2) + " dB)");

        const auto airRise = levelWith ("air", 1.0f, 14000.0) - levelWith ("air", 0.0f, 14000.0);
        const auto airMids = levelWith ("air", 1.0f, 500.0) - levelWith ("air", 0.0f, 500.0);
        check (airRise > 6.0f && std::abs (airMids) < 0.5f, "Air: +" + juce::String (airRise, 1) + " dB a 14 kHz, i medi fermi (" + juce::String (airMids, 2) + " dB)");
    }

    {
        // Width: 0 % è mono; 200 % allarga, ma non i bassi
        const auto sideOnly = [] (double hz)
        {
            return [hz] (int n, int channel) { return (channel == 0 ? 0.2f : -0.2f) * (float) std::sin (twoPi * hz * n / rate); };
        };

        auto mono = makeDrumBus ({ { "width", 0.0f } });
        const auto narrow = run (*mono, 0.5, sideOnly (1000.0));
        check (rmsDb (narrow.left, 0.2, 0.5) < -80.0f, "Width 0 %: mono (il lato sparisce)");

        const auto sideWith = [&sideOnly] (double hz)
        {
            auto wide = makeDrumBus ({ { "width", 2.0f } });
            return levelAt (run (*wide, 1.0, sideOnly (hz)).left, hz, 0.5, 0.9) - juce::Decibels::gainToDecibels (0.2f);
        };

        const auto highs = sideWith (2000.0), lows = sideWith (40.0);
        check (highs > 5.5f && lows < 1.5f, "Width 200 %: il lato sopra +" + juce::String (highs, 1) + " dB, i bassi restano (" + juce::String (lows, 1) + " dB)");
    }

    {
        // Auto gain: anche con Glue, Drive e Makeup il volume resta quello che entra
        const Drums drums (8.0);
        const auto levelWith = [&drums] (bool automatic)
        {
            auto drumBus = makeDrumBus ({ { "glue", 0.8f }, { "drive", 0.6f }, { "makeup", 6.0f }, { "punch", 0.5f }, { "autoGain", automatic ? 1.0f : 0.0f } });
            return rmsDb (run (*drumBus, 8.0, drums.input()).left, 5.0, 8.0) - rmsDb (drums.samples, 5.0, 8.0);
        };

        const auto with = levelWith (true), without = levelWith (false);
        check (std::abs (with) < 1.0f && std::abs (without) > 2.0f,
               "Auto gain: il volume resta (" + juce::String (with, 1) + " dB; senza " + juce::String (without, 1) + " dB)");
    }

    {
        // I colpi si contano (il pannello pulsa)
        const Drums drums (4.0);
        auto drumBus = makeDrumBus();
        run (*drumBus, 4.0, drums.input());
        // Le casse e i rullanti sempre; i charleston quando non sono sotto la coda della cassa
        const auto counted = drumBus->getHitCount();
        check (counted >= drums.hits / 2 && counted <= drums.hits, "I colpi: " + juce::String (counted) + " (casse e rullanti " + juce::String (drums.hits / 2) + ", in tutto " + juce::String (drums.hits) + ")");
    }

    {
        // I punti di partenza e i tre caratteri: niente esplode
        const Drums drums (2.0, 1.0f, 0.3f);
        auto worst = 0.0f;
        auto finite = true;

        for (const auto& point : DrumBusProcessor::startingPoints())
            for (int character = 0; character < DrumBusProcessor::numCharacters; ++character)
            {
                auto drumBus = makeDrumBus();
                drumBus->applyStartingPoint (point);
                set (*drumBus, "character", (float) character);
                set (*drumBus, "punch", 1.0f);
                set (*drumBus, "body", 1.0f);
                const auto out = run (*drumBus, 2.0, drums.input());

                for (auto value : out.left)
                {
                    finite = finite && std::isfinite (value);
                    worst = std::max (worst, std::abs (value));
                }
            }

        check (DrumBusProcessor::startingPoints().size() == 10 && finite && worst < 16.0f,
               "10 punti di partenza per 3 caratteri, al massimo: niente esplode (picco " + juce::String (worst, 2) + ")");
    }

    {
        // Il brano ricorda tutto
        auto first = makeDrumBus ({ { "character", 2.0f }, { "glue", 0.6f }, { "punch", -0.4f }, { "body", 0.3f }, { "boomTune", 70.0f },
                                    { "width", 1.4f }, { "keyHpf", 120.0f }, { "detector", 1.0f } });
        juce::MemoryBlock state;
        first->getStateInformation (state);
        DrumBusProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (get (second, "glue") - 0.6f) < 0.01f && std::abs (get (second, "punch") + 0.4f) < 0.01f && (int) get (second, "character") == 2
                   && std::abs (get (second, "boomTune") - 70.0f) < 0.5f && std::abs (get (second, "keyHpf") - 120.0f) < 1.0f && get (second, "detector") > 0.5f,
               "Il brano ricorda carattere, Glue, Punch, Boom tune, Key HPF e Peak/RMS");
    }
}
