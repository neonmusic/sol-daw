// Test del Phaser e del Flanger (la stessa famiglia, lo stesso motore di modulazione): con Mix a 0 il suono passa
// identico; le tacche sono dove devono (e la curva sullo schermo è quella che si sente); Notches conta le tacche;
// l'LFO muove, Stereo separa i lati (a 0° sono uguali); l'Envelope segue il volume; Endless sale (o scende) per
// sempre senza salti di volume, ed entra senza scatti; il Feedback positivo e negativo cambiano carattere; Damp
// scurisce; Through zero ritarda il pulito di quanto dichiarato e passa per lo zero; Mono check; niente esplode; il
// brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/PhaserProcessor.h"
#include "../src/effects/FlangerProcessor.h"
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

    // Fermo: niente LFO, niente Auto gain, niente Warmth (ogni test accende quello che gli serve)
    template <typename Effect>
    std::unique_ptr<Effect> makeStill()
    {
        auto effect = std::make_unique<Effect>();
        effect->prepareToPlay (rate, blockSize);
        set (*effect, "lfoOn", 0.0f);
        set (*effect, "autoGain", 0.0f);
        set (*effect, "warmth", 0.0f);
        set (*effect, "feedback", 0.0f);
        set (*effect, "mix", 0.5f);
        effect->reset();
        return effect;
    }

    using BlockWatcher = std::function<void (SweepEffect&)>;

    void run (SweepEffect& effect, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
              std::vector<float>& outRight, const BlockWatcher& afterBlock = {})
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        outLeft.clear();
        outRight.clear();

        for (int start = 0; start < total; start += blockSize)
        {
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (channel, i, input (start + i, channel));

            effect.processBlock (buffer, midi);

            if (afterBlock)
                afterBlock (effect);

            for (int i = 0; i < blockSize; ++i)
            {
                outLeft.push_back (buffer.getSample (0, i));
                outRight.push_back (buffer.getSample (1, i));
            }
        }
    }

    float rmsDb (const std::vector<float>& samples, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += samples[i] * samples[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int sample, int) { return amplitude * (float) std::sin (twoPi * hz * sample / rate); };
    }

    std::function<float (int, int)> monoNoise (float amplitude = 0.3f)
    {
        return [amplitude] (int sample, int)
        {
            auto n = (juce::uint32) sample * 2654435761u;
            n ^= n >> 13;
            n *= 0x5bd1e995u;
            n ^= n >> 15;
            return amplitude * ((float) (n & 0xffffu) / 32767.5f - 1.0f);
        };
    }

    // Quanto passa un seno a quella frequenza (dB), a effetto fermo
    float passes (SweepEffect& effect, double hz)
    {
        std::vector<float> left, right;
        effect.reset();
        run (effect, 0.4, sine (hz, 0.1f), left, right);
        return rmsDb (left, 0.25, 0.4) - 20.0f * std::log10 (0.1f / std::sqrt (2.0f));
    }

    juce::String db (float value) { return juce::String (value, 1) + " dB"; }

    // Le cose uguali per i due: Mix 0, LFO e Stereo, Envelope, Endless, Mono check, niente esplode
    void familyTests (const juce::String& name, const std::function<std::unique_ptr<SweepEffect>()>& make)
    {
        std::vector<float> left, right;

        {
            auto effect = make();
            set (*effect, "lfoOn", 1.0f);
            set (*effect, "mix", 0.0f);
            effect->reset();
            const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
            run (*effect, 0.2, input, left, right);
            auto same = true;

            for (size_t i = 0; i < left.size(); ++i)
                same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

            check (same, name + ", Mix 0 %: il suono passa identico (nessun ritardo)");
        }

        {
            // Stereo 0: lo stesso movimento sui due lati; 180: opposto
            const auto difference = [&] (float degrees)
            {
                auto effect = make();
                set (*effect, "lfoOn", 1.0f);
                set (*effect, "sync", 0.0f);
                set (*effect, "rate", 2.0f);
                set (*effect, "stereo", degrees);
                effect->reset();
                run (*effect, 0.5, monoNoise(), left, right);
                auto most = 0.0f;

                for (size_t i = 0; i < left.size(); ++i)
                    most = std::max (most, std::abs (left[i] - right[i]));

                return most;
            };

            const auto same = difference (0.0f), apart = difference (180.0f);
            check (same < 1.0e-6f && apart > 0.05f, name + ": Stereo 0 gradi = lo stesso movimento sui lati, 180 = diverso");
        }

        {
            // L'LFO muove: il valore (Hz o ms) cambia nel tempo
            auto effect = make();
            set (*effect, "lfoOn", 1.0f);
            set (*effect, "sync", 0.0f);
            set (*effect, "rate", 2.0f);
            set (*effect, "depth", 0.8f);
            effect->reset();
            auto lowest = 1.0e9f, highest = 0.0f;
            run (*effect, 1.0, monoNoise(), left, right, [&] (SweepEffect& e)
            {
                lowest = std::min (lowest, e.getCoreValue (0, 0));
                highest = std::max (highest, e.getCoreValue (0, 0));
            });
            check (highest > lowest * 3.0f, name + ": l'LFO muove (da " + juce::String (lowest, 1) + " a " + juce::String (highest, 1) + ")");
        }

        {
            // Envelope: suonando forte si sposta
            const auto valueWith = [&] (float amplitude)
            {
                auto effect = make();
                set (*effect, "envOn", 1.0f);
                set (*effect, "envAmount", 1.0f);
                effect->reset();
                run (*effect, 0.5, sine (300.0, amplitude), left, right);
                return effect->getCoreValue (0, 0);
            };

            const auto quiet = valueWith (0.005f), loud = valueWith (0.7f);
            check (std::abs (std::log2 (loud / quiet)) > 2.0f, name + ": l'Envelope segue il volume (" + juce::String (quiet, 1) + " -> " + juce::String (loud, 1) + ")");
        }

        {
            // Endless: ogni copia che si sente va sempre nella stessa direzione, e il volume resta fermo
            const auto endlessRun = [&] (int which, bool& monotonic, float& wobble)
            {
                auto effect = make();
                set (*effect, "endless", (float) which);
                set (*effect, "sync", 0.0f);
                set (*effect, "rate", 1.0f);
                set (*effect, "depth", 0.8f);
                effect->reset();
                std::array<float, SweepEffect::numCores> before {};
                monotonic = true;
                run (*effect, 3.0, monoNoise(), left, right, [&] (SweepEffect& e)
                {
                    for (int core = 1; core < SweepEffect::numCores; ++core)
                    {
                        const auto now = e.getCoreValue (core, 0);

                        if (e.getCoreWeight (core) > 0.1f && before[(size_t) core] > 0.0f)
                            monotonic = monotonic && (which == 1 ? std::log2 (now / before[(size_t) core]) * (name == "Flanger" ? -1.0f : 1.0f) >= -1.0e-4f
                                                                 : std::log2 (now / before[(size_t) core]) * (name == "Flanger" ? -1.0f : 1.0f) <= 1.0e-4f);

                        before[(size_t) core] = now;
                    }
                });

                auto quietest = 100.0f, loudest = -100.0f;

                for (double from = 0.5; from < 2.95; from += 0.05)
                {
                    const auto level = rmsDb (left, from, from + 0.05);
                    quietest = std::min (quietest, level);
                    loudest = std::max (loudest, level);
                }

                wobble = loudest - quietest;
            };

            bool risesForEver = false, fallsForEver = false;
            float riseWobble = 0.0f, fallWobble = 0.0f;
            endlessRun (1, risesForEver, riseWobble);
            endlessRun (2, fallsForEver, fallWobble);
            check (risesForEver && fallsForEver, name + ": Endless Rise sale sempre, Fall scende sempre (ogni copia che si sente)");
            check (riseWobble < 3.0f && fallWobble < 3.0f, name + ": Endless senza salti di volume (" + db (riseWobble) + " / " + db (fallWobble) + ")");
        }

        {
            // Endless si accende a metà senza scatti
            auto effect = make();
            set (*effect, "lfoOn", 1.0f);
            effect->reset();
            std::vector<float> first, firstRight;
            run (*effect, 0.3, sine (200.0, 0.3f), first, firstRight);
            set (*effect, "endless", 1.0f);
            const auto already = (double) first.size();
            run (*effect, 0.3, [already] (int sample, int) { return 0.3f * (float) std::sin (twoPi * 200.0 * (sample + already) / rate); }, left, right);
            first.insert (first.end(), left.begin(), left.end());
            auto jump = 0.0f;

            for (size_t i = 1; i < first.size(); ++i)
                jump = std::max (jump, std::abs (first[i] - first[i - 1]));

            check (jump < 0.06f, name + ": Endless si accende senza scatti (salto massimo " + juce::String (jump, 3) + ")");
        }

        {
            auto effect = make();
            set (*effect, "lfoOn", 1.0f);
            set (*effect, "stereo", 180.0f);
            effect->setMonoCheck (true);
            run (*effect, 0.3, monoNoise(), left, right);
            effect->setMonoCheck (false);
            auto same = true;

            for (size_t i = 0; i < left.size(); ++i)
                same = same && juce::exactlyEqual (left[i], right[i]);

            check (same, name + ": Mono check, sinistra e destra uguali");
        }

        {
            auto healthy = true;
            auto loudest = 0.0f;

            for (auto back : { -0.95f, 0.95f })
                for (int which = 0; which < 3; ++which)
                {
                    auto effect = make();
                    set (*effect, "lfoOn", 1.0f);
                    set (*effect, "sync", 0.0f);
                    set (*effect, "rate", 10.0f);
                    set (*effect, "depth", 1.0f);
                    set (*effect, "feedback", back);
                    set (*effect, "endless", (float) which);
                    set (*effect, "envOn", 1.0f);
                    set (*effect, "envAmount", 1.0f);
                    set (*effect, "warmth", 1.0f);
                    set (*effect, "mix", 1.0f);
                    set (*effect, "throughZero", 1.0f);
                    effect->reset();
                    juce::Random random (which);
                    run (*effect, 1.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right);

                    for (auto* side : { &left, &right })
                        for (auto sample : *side)
                        {
                            healthy = healthy && std::isfinite (sample);
                            loudest = std::max (loudest, std::abs (sample));
                        }
                }

            check (healthy && loudest < 8.0f, name + ": tutto al massimo, Feedback +/-95 %, Endless: niente esplode (picco " + juce::String (loudest, 2) + ")");
        }
    }
}

void runPhaserFlangerTests()
{
    std::cout << "\nPhaser e Flanger\n";
    std::vector<float> left, right;

    familyTests ("Phaser", [] { return std::unique_ptr<SweepEffect> (makeStill<PhaserProcessor>()); });
    familyTests ("Flanger", [] { return std::unique_ptr<SweepEffect> (makeStill<FlangerProcessor>()); });

    {
        // Phaser fermo, 1 tacca a 1 kHz: lì il buco, lontano passa; la curva dello schermo è quella che si sente
        auto phaser = makeStill<PhaserProcessor>();
        set (*phaser, "center", 1000.0f);
        set (*phaser, "notches", 1.0f);
        const auto hole = passes (*phaser, 1000.0), low = passes (*phaser, 60.0);
        check (hole < -25.0f && low > -2.0f, "Phaser, 1 tacca a 1 kHz: lì il buco (" + db (hole) + "), lontano passa (" + db (low) + ")");

        set (*phaser, "notches", 3.0f);
        set (*phaser, "feedback", 0.4f);
        auto worst = 0.0f;

        for (auto hz : { 200.0, 700.0, 1500.0, 4000.0 })
            worst = std::max (worst, std::abs (passes (*phaser, hz) - PhaserProcessor::curveDb (3, 0.4f, 0.5f, 1000.0, hz)));

        check (worst < 1.5f, "Phaser: la curva sullo schermo è quella che si sente (al massimo " + db (worst) + ")");

        // Notches: quante tacche (buchi sotto -20 dB) da 20 Hz a 20 kHz
        auto counted = true;

        for (int count = 1; count <= PhaserProcessor::maxNotches; ++count)
        {
            auto dips = 0;
            auto previous = 0.0f, beforePrevious = 0.0f;

            for (int i = 0; i < 2000; ++i)
            {
                const auto hz = 20.0 * std::pow (1000.0, i / 1999.0);
                const auto now = PhaserProcessor::curveDb (count, 0.0f, 0.5f, 1000.0, hz);

                if (i >= 2 && previous < beforePrevious && previous < now && previous < -20.0f)
                    ++dips;

                beforePrevious = previous;
                previous = now;
            }

            counted = counted && dips == count;
        }

        check (counted, "Phaser: Notches da 1 a 6, tante tacche quante dice");

        const auto positive = PhaserProcessor::curveDb (4, 0.7f, 0.5f, 1000.0, 1000.0), negative = PhaserProcessor::curveDb (4, -0.7f, 0.5f, 1000.0, 1000.0);
        check (std::abs (positive - negative) > 3.0f, "Phaser: Feedback positivo e negativo hanno un carattere diverso (" + db (positive) + " / " + db (negative) + ")");
    }

    {
        // Flanger fermo a 1 ms: il primo buco a 500 Hz, a 1 kHz passa; la curva è quella che si sente
        auto flanger = makeStill<FlangerProcessor>();
        set (*flanger, "delay", 1.0f);
        const auto hole = passes (*flanger, 500.0), peak = passes (*flanger, 1000.0);
        check (hole < -25.0f && std::abs (peak) < 1.0f, "Flanger a 1 ms: il buco a 500 Hz (" + db (hole) + "), a 1 kHz passa (" + db (peak) + ")");

        set (*flanger, "feedback", 0.5f);
        set (*flanger, "damp", 0.0f);
        auto worst = 0.0f;

        for (auto hz : { 300.0, 750.0, 1250.0 })
            worst = std::max (worst, std::abs (passes (*flanger, hz) - FlangerProcessor::curveDb (0.5f, 0.5f, 1.0, hz)));

        check (worst < 1.5f, "Flanger: la curva sullo schermo è quella che si sente (al massimo " + db (worst) + ")");

        const auto positive = FlangerProcessor::curveDb (0.7f, 0.5f, 1.0, 1000.0), negative = FlangerProcessor::curveDb (-0.7f, 0.5f, 1.0, 1000.0);
        check (positive > negative + 6.0f, "Flanger: Feedback positivo = picchi sulle armoniche, negativo = vuoto (" + db (positive) + " / " + db (negative) + ")");
    }

    {
        // Damp: con tanto feedback, gli acuti che risuonano calano
        const auto highs = [&] (float amount)
        {
            auto flanger = makeStill<FlangerProcessor>();
            set (*flanger, "delay", 1.0f);
            set (*flanger, "feedback", 0.9f);
            set (*flanger, "damp", amount);
            set (*flanger, "mix", 1.0f);
            flanger->reset();
            return passes (*flanger, 9000.0);
        };

        const auto open = highs (0.0f), dark = highs (1.0f);
        check (dark < open - 6.0f, "Flanger: Damp scurisce il jet (9 kHz: " + db (open) + " -> " + db (dark) + ")");
    }

    {
        // Through zero: il pulito in ritardo di quanto dichiarato; fermo allo zero la copia coincide con il pulito
        auto flanger = makeStill<FlangerProcessor>();
        set (*flanger, "throughZero", 1.0f);
        set (*flanger, "mix", 0.0f);
        flanger->reset();
        const auto input = [] (int sample, int) { return 0.4f * (float) std::sin (sample * 0.37); };
        run (*flanger, 0.2, input, left, right);
        const auto latency = flanger->getLatencySamples();
        auto aligned = latency > 0;

        for (size_t i = (size_t) latency; i < left.size(); ++i)
            aligned = aligned && std::abs (left[i] - input ((int) i - latency, 0)) < 1.0e-6f;

        check (aligned && std::abs (latency - juce::roundToInt (0.006 * rate)) <= 1,
               "Through zero: il suono è in ritardo di " + juce::String (latency) + " campioni (6 ms, dichiarati)");

        set (*flanger, "mix", 0.5f);
        flanger->reset();
        const auto together = passes (*flanger, 2345.0);
        check (std::abs (together) < 0.5f, "Through zero: allo zero la copia coincide con il pulito (" + db (together) + ", nessun buco)");

        set (*flanger, "throughZero", 0.0f);
        run (*flanger, 0.05, input, left, right);
        check (flanger->getLatencySamples() == 0, "Through zero spento: nessun ritardo");
    }

    {
        auto phaser = makeStill<PhaserProcessor>();
        set (*phaser, "notches", 5.0f);
        set (*phaser, "endless", 2.0f);
        set (*phaser, "center", 1500.0f);
        auto flanger = makeStill<FlangerProcessor>();
        set (*flanger, "throughZero", 1.0f);
        set (*flanger, "damp", 0.8f);
        juce::MemoryBlock phaserState, flangerState;
        phaser->getStateInformation (phaserState);
        flanger->getStateInformation (flangerState);
        PhaserProcessor phaserAgain;
        FlangerProcessor flangerAgain;
        phaserAgain.setStateInformation (phaserState.getData(), (int) phaserState.getSize());
        flangerAgain.setStateInformation (flangerState.getData(), (int) flangerState.getSize());
        const auto value = [] (SweepEffect& e, const char* id) { return e.parameters.getRawParameterValue (id)->load(); };
        check ((int) value (phaserAgain, "notches") == 5 && (int) value (phaserAgain, "endless") == 2 && std::abs (value (phaserAgain, "center") - 1500.0f) < 1.0f
                   && value (flangerAgain, "throughZero") > 0.5f && std::abs (value (flangerAgain, "damp") - 0.8f) < 0.01f,
               "Il brano ricorda Phaser e Flanger");
    }

    check (Effects::create ("phaser") != nullptr && Effects::nameOf ("phaser") == "Phaser" && Effects::create ("flanger") != nullptr
               && Effects::nameOf ("flanger") == "Flanger",
           "Phaser e Flanger sono nel menu degli effetti (due effetti separati)");
}
