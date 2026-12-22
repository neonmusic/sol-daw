// Test del Delay: con Mix a 0 il suono passa uguale; la ripetizione arriva al tempo giusto (in millisecondi e a tempo
// col brano); il Feedback abbassa ogni ripetizione di quanto dice; Ping-pong alterna i lati; Width 0 tutto in mezzo;
// oltre il 100 % non esplode; Freeze tiene le ripetizioni e non fa entrare il suono nuovo; Wear scurisce; il Low cut
// nel giro; Duck; i punti di partenza; il brano ricorda tutto.

#include "../src/effects/DelayProcessor.h"
#include "../src/effects/Effects.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    // Un delay "da laboratorio": pulito, senza onde né consumo, solo le ripetizioni
    std::unique_ptr<DelayProcessor> makeDelay (float ms = 250.0f, float amount = 0.0f)
    {
        auto delay = std::make_unique<DelayProcessor>();
        delay->prepareToPlay (rate, blockSize);
        set (*delay, "mode", 0.0f);
        set (*delay, "sync", 0.0f);
        set (*delay, "timeLeft", ms);
        set (*delay, "feedback", amount);
        set (*delay, "wow", 0.0f);
        set (*delay, "wear", 0.0f);
        set (*delay, "drive", 0.0f);
        set (*delay, "lowCut", 20.0f);
        set (*delay, "highCut", 20000.0f);
        set (*delay, "mix", 1.0f);
        delay->reset();
        return delay;
    }

    void run (DelayProcessor& delay, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
              std::vector<float>& outRight, const std::function<void (int)>& beforeBlock = nullptr)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        outLeft.clear();
        outRight.clear();

        for (int start = 0; start < total; start += blockSize)
        {
            if (beforeBlock != nullptr)
                beforeBlock (start);

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (channel, i, input (start + i, channel));

            delay.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                outLeft.push_back (buffer.getSample (0, i));
                outRight.push_back (buffer.getSample (1, i));
            }
        }
    }

    // Un colpo di seno a 1 kHz di 20 ms
    float toneBurst (int sample, int)
    {
        return sample < (int) (0.02 * rate) ? 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * sample / rate) : 0.0f;
    }

    float energyDb (const std::vector<float>& samples, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += samples[i] * samples[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    struct FakeHead final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (120.0);
            return info;
        }
    };
}

void runDelayTests()
{
    std::cout << "\nDelay\n";
    std::vector<float> left, right;

    {
        auto delay = makeDelay();
        set (*delay, "mix", 0.0f);
        delay->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
        run (*delay, 0.2, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

        check (same, "Mix 0 %: il suono passa identico");
    }

    {
        auto delay = makeDelay (250.0f);
        run (*delay, 0.6, [] (int sample, int) { return sample == 0 ? 1.0f : 0.0f; }, left, right);
        const auto loudest = std::distance (left.begin(), std::max_element (left.begin(), left.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }));
        const auto ms = (float) loudest / (float) rate * 1000.0f;
        check (std::abs (ms - 250.0f) < 1.0f, "Time 250 ms: la ripetizione arriva dopo 250 ms (" + juce::String (ms, 1) + ")");
    }

    {
        auto delay = makeDelay();
        FakeHead head;
        delay->setPlayHead (&head);
        set (*delay, "sync", 1.0f);
        set (*delay, "noteLeft", 4.0f); // 1/8 puntato
        run (*delay, 0.05, [] (int, int) { return 0.0f; }, left, right);
        const auto dotted = delay->timeMs (false);
        set (*delay, "noteLeft", 8.0f); // 1/4 terzina
        const auto triplet = delay->timeMs (false);
        check (std::abs (dotted - 375.0f) < 0.1f && std::abs (triplet - 333.33f) < 0.1f,
               "Sync a 120 BPM: 1/8 puntato = 375 ms, 1/4 terzina = 333 ms");
        delay->setPlayHead (nullptr);
    }

    {
        auto delay = makeDelay (200.0f, 0.5f);
        run (*delay, 1.0, toneBurst, left, right);
        const auto first = energyDb (left, 0.2, 0.22), second = energyDb (left, 0.4, 0.42);
        check (std::abs ((second - first) + 6.0f) < 1.0f, "Feedback 50 %: ogni ripetizione 6 dB sotto la precedente (" + juce::String (second - first, 1) + " dB)");
    }

    {
        auto delay = makeDelay (200.0f, 0.5f);
        set (*delay, "stereo", 2.0f);
        delay->reset();
        run (*delay, 0.7, toneBurst, left, right);
        const auto firstLeft = energyDb (left, 0.2, 0.22), firstRight = energyDb (right, 0.2, 0.22);
        const auto secondLeft = energyDb (left, 0.4, 0.42), secondRight = energyDb (right, 0.4, 0.42);
        check (firstLeft > firstRight + 40.0f && secondRight > secondLeft + 40.0f, "Ping-pong: la prima ripetizione a sinistra, la seconda a destra");
    }

    {
        auto delay = makeDelay (150.0f, 0.4f);
        set (*delay, "width", 0.0f);
        delay->reset();
        juce::Random random (3);
        run (*delay, 0.5, [&] (int, int) { return random.nextFloat() - 0.5f; }, left, right);
        auto mono = true;

        for (size_t i = 0; i < left.size(); ++i)
            mono = mono && std::abs (left[i] - right[i]) < 1.0e-6f;

        check (mono, "Width 0 %: le ripetizioni stanno tutte in mezzo");
    }

    {
        // Oltre il 100 %: le ripetizioni crescono, ma il giro le arrotonda e non esplodono (si guarda dopo che il suono
        // è finito: le ripetizioni da sole)
        auto healthy = true;
        auto loudest = 0.0f;

        for (int mode = 0; mode < DelayProcessor::numModes; ++mode)
        {
            auto delay = makeDelay (120.0f, 1.1f);
            set (*delay, "mode", (float) mode);
            set (*delay, "wow", 1.0f);
            delay->reset();
            juce::Random random (mode);
            run (*delay, 8.0, [&] (int sample, int) { return sample < (int) (0.5 * rate) ? random.nextFloat() * 2.0f - 1.0f : 0.0f; }, left, right);

            for (size_t i = 0; i < left.size(); ++i)
            {
                healthy = healthy && std::isfinite (left[i]) && std::isfinite (right[i]);

                if (i > (size_t) (6.0 * rate))
                    loudest = std::max ({ loudest, std::abs (left[i]), std::abs (right[i]) });
            }
        }

        check (healthy && loudest < 1.2f, "Feedback 110 % in tutti i caratteri: niente esplode (picco " + juce::String (loudest, 2) + ")");
    }

    {
        // Freeze: le ripetizioni restano; il suono nuovo non entra
        const auto frozenRun = [&] (bool newSound)
        {
            auto delay = makeDelay (180.0f, 0.3f);
            run (*delay, 4.0, [&] (int sample, int)
            {
                if (sample < (int) (0.1 * rate))
                    return 0.5f * (float) std::sin (sample * 0.13);

                return newSound && sample > (int) (1.0 * rate) ? 0.5f * (float) std::sin (sample * 0.05) : 0.0f;
            }, left, right, [&] (int sample) { set (*delay, "freeze", sample >= (int) (0.15 * rate) ? 1.0f : 0.0f); });
            return std::pair { energyDb (left, 0.5, 1.0), energyDb (left, 3.5, 4.0) };
        };

        const auto [early, late] = frozenRun (false);
        const auto [earlyWithSound, lateWithSound] = frozenRun (true);
        check (std::abs (late - early) < 3.0f, "Freeze: le ripetizioni restano (" + juce::String (late - early, 1) + " dB in 3 secondi)");
        check (std::abs (lateWithSound - late) < 1.0f, "...e il suono nuovo non entra");
        juce::ignoreUnused (earlyWithSound);
    }

    {
        // Wear: le ripetizioni dopo qualche giro sono più scure
        const auto brightness = [&] (float worn)
        {
            auto delay = makeDelay (100.0f, 0.7f);
            set (*delay, "wear", worn);
            delay->reset();
            juce::Random random (4);
            run (*delay, 0.6, [&] (int sample, int) { return sample < (int) (0.02 * rate) ? random.nextFloat() - 0.5f : 0.0f; }, left, right);
            double edges = 0.0, power = 0.0;

            for (auto i = (size_t) (0.4 * rate); i < (size_t) (0.43 * rate); ++i)
            {
                edges += (left[i] - left[i - 1]) * (left[i] - left[i - 1]);
                power += left[i] * left[i];
            }

            return (float) (10.0 * std::log10 (edges / power));
        };

        const auto fresh = brightness (0.0f), worn = brightness (0.8f);
        check (worn < fresh - 10.0f, "Wear: alla quarta ripetizione gli acuti sono andati (" + juce::String (worn - fresh, 1) + " dB)");
    }

    {
        const auto lowEchoes = [&] (float cut)
        {
            auto delay = makeDelay (100.0f, 0.6f);
            set (*delay, "lowCut", cut);
            delay->reset();
            run (*delay, 0.8, [] (int sample, int)
            {
                return sample < (int) (0.08 * rate) ? 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * sample / rate) : 0.0f;
            }, left, right);
            return energyDb (left, 0.4, 0.8);
        };

        const auto open = lowEchoes (20.0f), cut = lowEchoes (400.0f);
        check (cut < open - 30.0f, "Low cut nel giro: i 50 Hz spariscono dalle ripetizioni (" + juce::String (cut - open, 1) + " dB)");
    }

    {
        const auto measure = [&] (bool duck)
        {
            auto delay = makeDelay (150.0f, 0.5f);
            set (*delay, "duckOn", duck ? 1.0f : 0.0f);
            set (*delay, "duckAmount", 12.0f);
            delay->reset();
            run (*delay, 1.0, [] (int sample, int) { return 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * sample / rate); }, left, right);
            return energyDb (left, 0.6, 1.0);
        };

        const auto free = measure (false), ducked = measure (true);
        check (ducked < free - 9.0f && ducked > free - 14.0f, "Duck 12 dB: mentre il suono entra le ripetizioni scendono (" + juce::String (ducked - free, 1) + " dB)");
    }

    {
        auto delay = makeDelay();
        set (*delay, "mix", 0.3f);
        delay->applyStartingPoint (DelayProcessor::startingPoints()[1]);
        const auto value = [&] (const char* id) { return delay->parameters.getRawParameterValue (id)->load(); };
        check (DelayProcessor::startingPoints()[1].name == "Vocal 1/8 dotted" && (int) value ("noteLeft") == 4 && value ("duckOn") > 0.5f
                   && std::abs (value ("mix") - 0.2f) < 0.01f,
               "Punto di partenza \"Vocal 1/8 dotted\": 1/8 puntato, Duck acceso, il suo Mix");

        set (*delay, "stereo", 2.0f);
        set (*delay, "link", 0.0f);
        set (*delay, "noteRight", 7.0f);
        juce::MemoryBlock state;
        delay->getStateInformation (state);
        DelayProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        const auto restored = [&] (const char* id) { return again.parameters.getRawParameterValue (id)->load(); };
        check ((int) restored ("stereo") == 2 && restored ("link") < 0.5f && (int) restored ("noteRight") == 7, "Il brano ricorda il delay");
    }

    check (Effects::create ("delay") != nullptr && Effects::nameOf ("delay") == "Delay", "Il Delay è nel menu degli effetti");
}
