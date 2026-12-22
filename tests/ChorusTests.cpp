// Test del Chorus: con Mix a 0 il suono passa identico; sommato in mono il coro è sempre lo stesso, qualunque siano
// Width e Motion (niente si cancella); Width allarga, a 0 è mono; la correlazione resta sopra lo zero; Depth fa
// ondeggiare il tono; Sync segue il tempo del brano; Low cut lascia il basso asciutto e al centro; Voices accende le
// voci; Mono check somma i lati; niente esplode; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/ChorusProcessor.h"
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

    struct SongHead final : public juce::AudioPlayHead
    {
        double bpm = 120.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            return info;
        }
    };

    std::unique_ptr<ChorusProcessor> makeChorus (int mode = 0)
    {
        auto chorus = std::make_unique<ChorusProcessor>();
        chorus->prepareToPlay (rate, blockSize);
        set (*chorus, "mode", (float) mode);
        chorus->reset();
        return chorus;
    }

    void run (ChorusProcessor& chorus, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft, std::vector<float>& outRight)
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

            chorus.processBlock (buffer, midi);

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

    double correlationOf (const std::vector<float>& left, const std::vector<float>& right, double from, double to)
    {
        double lr = 0.0, ll = 0.0, rr = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (left.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
        {
            lr += (double) left[i] * right[i];
            ll += (double) left[i] * left[i];
            rr += (double) right[i] * right[i];
        }

        return lr / std::sqrt (std::max (1.0e-20, ll * rr));
    }

    // Quanto cambia la frequenza di un seno (dal tempo tra un passaggio per lo zero e l'altro), in percentuale
    double pitchWobble (const std::vector<float>& samples, double from, double to)
    {
        std::vector<double> crossings;

        for (auto i = (size_t) (from * rate); i + 1 < std::min (samples.size(), (size_t) (to * rate)); ++i)
            if (samples[i] <= 0.0f && samples[i + 1] > 0.0f)
                crossings.push_back ((double) i + samples[i] / (double) (samples[i] - samples[i + 1]));

        auto shortest = 1.0e9, longest = 0.0;

        for (size_t k = 1; k < crossings.size(); ++k)
        {
            shortest = std::min (shortest, crossings[k] - crossings[k - 1]);
            longest = std::max (longest, crossings[k] - crossings[k - 1]);
        }

        return crossings.size() < 3 ? 0.0 : 100.0 * (longest - shortest) / (0.5 * (longest + shortest));
    }

    // Lo stesso rumore sui due lati (un suono mono), sempre uguale
    std::function<float (int, int)> monoNoise()
    {
        return [] (int sample, int)
        {
            auto n = (juce::uint32) sample * 2654435761u;
            n ^= n >> 13;
            n *= 0x5bd1e995u;
            n ^= n >> 15;
            return 0.3f * ((float) (n & 0xffffu) / 32767.5f - 1.0f);
        };
    }
}

void runChorusTests()
{
    std::cout << "\nChorus\n";
    std::vector<float> left, right, left2, right2;

    {
        auto chorus = makeChorus (2);
        set (*chorus, "mix", 0.0f);
        chorus->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
        run (*chorus, 0.2, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

        check (same, "Mix 0 %: il suono passa identico (nessun ritardo)");
    }

    {
        // Il mono senza sorprese: lo stesso coro con Width e Motion a zero o al massimo, sommato in mono, è uguale
        const auto monoSum = [&] (float spread, float moving, std::vector<float>& sum)
        {
            auto chorus = makeChorus (2);
            set (*chorus, "voices", 6.0f);
            set (*chorus, "depth", 0.8f);
            set (*chorus, "feedback", 0.5f);
            set (*chorus, "mix", 1.0f);
            set (*chorus, "width", spread);
            set (*chorus, "motion", moving);
            chorus->reset();
            run (*chorus, 1.0, monoNoise(), left, right);
            sum.resize (left.size());

            for (size_t i = 0; i < left.size(); ++i)
                sum[i] = 0.5f * (left[i] + right[i]);
        };

        std::vector<float> narrow, wide;
        monoSum (0.0f, 0.0f, narrow);
        monoSum (1.0f, 1.0f, wide);
        auto difference = 0.0f;

        for (size_t i = 0; i < narrow.size(); ++i)
            difference = std::max (difference, std::abs (narrow[i] - wide[i]));

        check (difference < 1.0e-4f, "In mono il coro è sempre lo stesso, anche con Width e Motion al massimo (differenza " + juce::String (difference, 6) + ")");
    }

    {
        auto chorus = makeChorus (2);
        set (*chorus, "voices", 8.0f);
        set (*chorus, "width", 1.0f);
        set (*chorus, "motion", 1.0f);
        set (*chorus, "depth", 1.0f);
        set (*chorus, "mix", 1.0f);
        chorus->reset();
        run (*chorus, 2.0, monoNoise(), left, right);
        auto lowest = 1.0;

        for (double from = 0.2; from < 1.95; from += 0.1)
            lowest = std::min (lowest, correlationOf (left, right, from, from + 0.1));

        const auto wide = correlationOf (left, right, 0.2, 2.0);
        check (wide < 0.9 && lowest > 0.0, "Width al massimo: il coro è largo (correlazione " + juce::String (wide, 2) + "), ma mai sotto zero (minimo "
                                               + juce::String (lowest, 2) + ")");
        check (chorus->getCorrelation() > 0.0f, "La barra MONO lo vede (" + juce::String (chorus->getCorrelation(), 2) + ")");

        set (*chorus, "width", 0.0f);
        chorus->reset();
        run (*chorus, 0.5, monoNoise(), left, right);
        check (correlationOf (left, right, 0.2, 0.5) > 0.999, "Width 0: tutte le voci al centro (un chorus mono)");
    }

    {
        const auto wobble = [&] (float amount)
        {
            auto chorus = makeChorus (3);
            set (*chorus, "rate", 5.0f);
            set (*chorus, "depth", amount);
            set (*chorus, "delay", 3.0f);
            set (*chorus, "mix", 1.0f);
            set (*chorus, "lowCut", 20.0f);
            set (*chorus, "warmth", 0.0f);
            chorus->reset();
            run (*chorus, 1.0, [] (int sample, int) { return 0.3f * (float) std::sin (twoPi * 1000.0 * sample / rate); }, left, right);
            return pitchWobble (left, 0.2, 1.0);
        };

        const auto still = wobble (0.0f), moving = wobble (0.5f);
        check (moving > 2.0 && still < 0.1, "Vibrato: Depth fa ondeggiare il tono (" + juce::String (moving, 1) + " %, senza Depth " + juce::String (still, 2) + " %)");
    }

    {
        auto chorus = makeChorus();
        SongHead head;
        head.bpm = 90.0;
        chorus->setPlayHead (&head);
        set (*chorus, "sync", 1.0f);
        set (*chorus, "note", 5.0f);
        run (*chorus, 0.05, monoNoise(), left, right);
        chorus->setPlayHead (nullptr);
        check (std::abs (ChorusProcessor::syncedHz (5, 120.0) - 2.0) < 1.0e-9 && std::abs (chorus->getRateHz() - 1.5) < 1.0e-9,
               "Sync: 1/4 a 120 BPM sono 2 giri al secondo, a 90 BPM 1.5 (" + juce::String (chorus->getRateHz(), 2) + ")");
    }

    {
        // Low cut a 150 Hz: un basso a 50 Hz esce intero e al centro, anche con Mix al 100 % e il coro largo
        auto chorus = makeChorus (2);
        set (*chorus, "lowCut", 150.0f);
        set (*chorus, "mix", 1.0f);
        set (*chorus, "width", 1.0f);
        set (*chorus, "motion", 1.0f);
        chorus->reset();
        run (*chorus, 1.0, [] (int sample, int) { return 0.3f * (float) std::sin (twoPi * 50.0 * sample / rate); }, left, right);
        const auto in = 20.0f * std::log10 (0.3f / std::sqrt (2.0f));
        const auto level = rmsDb (left, 0.5, 1.0) - in;
        check (std::abs (level) < 1.0f && correlationOf (left, right, 0.5, 1.0) > 0.99,
               "Low cut: il basso sotto resta intero (" + juce::String (level, 1) + " dB) e al centro");
    }

    {
        auto chorus = makeChorus();
        set (*chorus, "voices", 6.0f);
        run (*chorus, 0.3, monoNoise(), left, right);
        auto present = 0;

        for (int v = 0; v < ChorusProcessor::maxVoices; ++v)
            present += chorus->getVoice (v).presence > 0.9f ? 1 : 0;

        check (present == 6, "Voices 6: sei voci accese (" + juce::String (present) + ")");
    }

    {
        auto chorus = makeChorus (2);
        set (*chorus, "width", 1.0f);
        chorus->setMonoCheck (true);
        run (*chorus, 0.3, monoNoise(), left, right);
        chorus->setMonoCheck (false);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], right[i]);

        check (same, "Mono check: sinistra e destra uguali (si ascolta in mono)");
    }

    {
        auto healthy = true;
        auto loudest = 0.0f;

        for (int which = 0; which < ChorusProcessor::numModes; ++which)
            for (auto back : { -0.9f, 0.9f })
            {
                auto chorus = makeChorus (which);
                set (*chorus, "voices", 8.0f);
                set (*chorus, "depth", 1.0f);
                set (*chorus, "rate", 10.0f);
                set (*chorus, "feedback", back);
                set (*chorus, "warmth", 1.0f);
                set (*chorus, "tone", 1.0f);
                set (*chorus, "mix", 1.0f);
                chorus->reset();
                juce::Random random (which);
                run (*chorus, 1.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right);

                for (auto* side : { &left, &right })
                    for (auto value : *side)
                    {
                        healthy = healthy && std::isfinite (value);
                        loudest = std::max (loudest, std::abs (value));
                    }
            }

        check (healthy && loudest < 8.0f, "Tutto al massimo, ogni carattere, Feedback +/-90 %: niente esplode (picco " + juce::String (loudest, 2) + ")");
    }

    {
        auto chorus = makeChorus (1);
        set (*chorus, "voices", 5.0f);
        set (*chorus, "motion", 0.7f);
        set (*chorus, "lowCut", 180.0f);
        juce::MemoryBlock state;
        chorus->getStateInformation (state);
        ChorusProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        const auto value = [&] (const char* id) { return again.parameters.getRawParameterValue (id)->load(); };
        check ((int) value ("mode") == 1 && (int) value ("voices") == 5 && std::abs (value ("motion") - 0.7f) < 0.01f && std::abs (value ("lowCut") - 180.0f) < 1.0f,
               "Il brano ricorda il chorus");
    }

    check (Effects::create ("chorus") != nullptr && Effects::nameOf ("chorus") == "Chorus", "Il Chorus è nel menu degli effetti");
}
