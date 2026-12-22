// Test del Reverb: con Mix a 0 il suono passa uguale; la coda dura quanto dice Decay (e di più con un Decay più
// lungo); Low cut, High × e Width fanno quello che dicono; il Pre-delay (anche a tempo col brano); Freeze tiene la
// coda; nessun modo esplode, neanche spinto al massimo; i modi suonano forti più o meno uguale; i punti di partenza;
// il brano ricorda tutto; la coda non è metallica (nessuna risonanza resta ferma). Il cassetto: Duck abbassa la coda mentre il suono entra, Gate la taglia, Drive sporca
// senza esplodere.

#include "../src/AudioEngine.h"
#include "../src/effects/Effects.h"
#include "../src/effects/ReverbProcessor.h"
#include <juce_dsp/juce_dsp.h>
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

    std::unique_ptr<ReverbProcessor> makeReverb (float decaySeconds = 2.0f, int mode = 2)
    {
        auto reverb = std::make_unique<ReverbProcessor>();
        reverb->prepareToPlay (rate, blockSize);
        set (*reverb, "mode", (float) mode);
        set (*reverb, "mix", 1.0f);         // solo riverbero
        set (*reverb, "decay", decaySeconds);
        set (*reverb, "preDelay", 0.0f);
        set (*reverb, "lowCut", 20.0f);
        set (*reverb, "highCut", 20000.0f);
        set (*reverb, "lowMult", 1.0f);
        set (*reverb, "highMult", 1.0f);
        reverb->reset();
        return reverb;
    }

    // Fa suonare il riverbero per seconds secondi: il suono che entra lo dà input (campione, lato), quello che esce va
    // in out (sinistra e destra)
    void run (ReverbProcessor& reverb, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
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

            reverb.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                outLeft.push_back (buffer.getSample (0, i));
                outRight.push_back (buffer.getSample (1, i));
            }
        }
    }

    // Un colpo di rumore di 50 ms, poi silenzio
    std::function<float (int, int)> burst()
    {
        auto random = std::make_shared<juce::Random> (3);
        return [random] (int sample, int) { return sample < (int) (0.05 * rate) ? random->nextFloat() * 2.0f - 1.0f : 0.0f; };
    }

    // L'energia (dB) fra due tempi
    float energyDb (const std::vector<float>& left, const std::vector<float>& right, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (left.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += left[i] * left[i] + right[i] * right[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    // Quanto ci mette la coda a scendere di 30 dB (da 0.15 s), per due = il tempo di 60 dB
    float measuredDecay (const std::vector<float>& left, const std::vector<float>& right)
    {
        const auto start = energyDb (left, right, 0.15, 0.25);

        for (double t = 0.25; t + 0.1 < (double) left.size() / rate; t += 0.02)
            if (energyDb (left, right, t, t + 0.1) < start - 30.0f)
                return (float) (t - 0.15) * 2.0f;

        return 1000.0f;
    }

    // Quanto le risonanze restano ferme nella coda (fra 1 e 6 kHz): lo spettro fine (meno la sua media su un sesto
    // d'ottava) in due finestre di 0.68 s una dopo l'altra, e quanto si somigliano. Una coda morbida cambia sempre
    // (vicino a 0); una metallica ha le stesse punte che suonano a lungo
    float persistence (const std::vector<float>& samples, int start)
    {
        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);

        const auto fine = [&] (int from)
        {
            std::vector<float> frame (2 * size, 0.0f);

            for (int i = 0; i < size; ++i)
                frame[(size_t) i] = samples[(size_t) (from + i)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

            fft.performFrequencyOnlyForwardTransform (frame.data());
            std::vector<double> db ((size_t) size / 2), result ((size_t) size / 2, 0.0);

            for (size_t k = 0; k < db.size(); ++k)
                db[k] = 20.0 * std::log10 (frame[k] + 1.0e-12);

            for (size_t k = 1; k < db.size(); ++k)
            {
                const auto low = (size_t) std::max (1.0, (double) k / 1.06), high = std::min (db.size() - 1, (size_t) ((double) k * 1.06) + 1);
                auto sum = 0.0;

                for (auto j = low; j <= high; ++j)
                    sum += db[j];

                result[k] = db[k] - sum / (double) (high - low + 1);
            }

            return result;
        };

        const auto first = fine (start), second = fine (start + size);
        double together = 0.0, one = 0.0, two = 0.0;

        for (auto k = (size_t) (1000.0 * size / rate); k < (size_t) (6000.0 * size / rate); ++k)
        {
            together += first[k] * second[k];
            one += first[k] * first[k];
            two += second[k] * second[k];
        }

        return (float) (together / std::sqrt (one * two));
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

void runReverbTests()
{
    std::cout << "\nReverb\n";
    std::vector<float> left, right;

    {
        auto reverb = makeReverb();
        set (*reverb, "mix", 0.0f);
        reverb->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
        run (*reverb, 0.2, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

        check (same, "Mix 0 %: il suono passa identico");
    }

    {
        for (auto [mode, seconds] : { std::pair { 2, 2.0f }, std::pair { 0, 1.0f }, std::pair { 3, 3.0f } })
        {
            auto reverb = makeReverb (seconds, mode);
            run (*reverb, seconds * 1.6 + 0.5, burst(), left, right);
            const auto measured = measuredDecay (left, right);
            check (measured > seconds * 0.65f && measured < seconds * 1.4f,
                   ReverbProcessor::modeName ((ReverbProcessor::Mode) mode) + ", Decay " + juce::String (seconds, 1) + " s: la coda dura "
                       + juce::String (measured, 2) + " s");
        }
    }

    {
        auto shortOne = makeReverb (1.0f);
        run (*shortOne, 2.5, burst(), left, right);
        const auto shortTail = energyDb (left, right, 1.8, 2.2);
        auto longOne = makeReverb (6.0f);
        run (*longOne, 2.5, burst(), left, right);
        const auto longTail = energyDb (left, right, 1.8, 2.2);
        check (longTail > shortTail + 25.0f, "Decay più lungo: a 2 secondi la coda suona ancora (" + juce::String (longTail - shortTail, 1) + " dB in più)");
    }

    {
        const auto lowTail = [&] (float cut)
        {
            auto reverb = makeReverb (2.0f);
            set (*reverb, "lowCut", cut);
            reverb->reset();
            run (*reverb, 1.0, [] (int sample, int) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * sample / rate); }, left, right);
            return energyDb (left, right, 0.5, 1.0);
        };

        const auto open = lowTail (20.0f), cut = lowTail (400.0f);
        check (cut < open - 25.0f, "Low cut a 400 Hz: i 50 Hz quasi spariscono dal riverbero (" + juce::String (cut - open, 1) + " dB)");
    }

    {
        // High × basso: gli acuti si spengono prima. Si misura quanto "frizza" la coda (la differenza fra un campione
        // e il successivo) rispetto a quanto suona
        const auto brightness = [&] (float multiplier)
        {
            auto reverb = makeReverb (3.0f);
            set (*reverb, "highMult", multiplier);
            set (*reverb, "highFreq", 2000.0f);
            reverb->reset();
            run (*reverb, 1.5, burst(), left, right);
            double edges = 0.0, power = 0.0;

            for (auto i = (size_t) (1.0 * rate); i < left.size(); ++i)
            {
                edges += (left[i] - left[i - 1]) * (left[i] - left[i - 1]);
                power += left[i] * left[i];
            }

            return (float) (10.0 * std::log10 (edges / power));
        };

        const auto bright = brightness (1.0f), dark = brightness (0.2f);
        check (dark < bright - 6.0f, "High × 0.2: la coda diventa scura (" + juce::String (dark - bright, 1) + " dB di acuti)");
    }

    {
        auto reverb = makeReverb (2.0f);
        set (*reverb, "width", 0.0f);
        reverb->reset();
        juce::Random random (9);
        run (*reverb, 0.5, [&] (int, int) { return random.nextFloat() - 0.5f; }, left, right);
        auto mono = true;

        for (size_t i = 0; i < left.size(); ++i)
            mono = mono && std::abs (left[i] - right[i]) < 1.0e-6f;

        check (mono, "Width 0 %: il riverbero sta tutto in mezzo");
    }

    {
        const auto firstSound = [&] (float preMs)
        {
            auto reverb = makeReverb (2.0f);
            set (*reverb, "preDelay", preMs);
            reverb->reset();
            run (*reverb, 0.6, [] (int sample, int) { return sample == 0 ? 1.0f : 0.0f; }, left, right);

            for (size_t i = 0; i < left.size(); ++i)
                if (std::abs (left[i]) > 1.0e-4f || std::abs (right[i]) > 1.0e-4f)
                    return (float) i / (float) rate * 1000.0f;

            return 10000.0f;
        };

        const auto none = firstSound (0.0f), late = firstSound (200.0f);
        check (none < 30.0f && late >= 199.0f && late < 230.0f,
               "Pre-delay 200 ms: il riverbero comincia dopo 200 ms (" + juce::String (none, 1) + " / " + juce::String (late, 1) + " ms)");
    }

    {
        auto reverb = makeReverb();
        FakeHead head;
        reverb->setPlayHead (&head);
        set (*reverb, "preSync", 1.0f);
        set (*reverb, "preNote", 5.0f); // 1/8
        run (*reverb, 0.05, [] (int, int) { return 0.0f; }, left, right);
        check (std::abs (reverb->preDelayMs() - 250.0f) < 0.1f, "Pre-delay a tempo: un ottavo a 120 BPM = 250 ms");
        reverb->setPlayHead (nullptr);
    }

    {
        // Freeze: dopo il colpo la coda resta, e il suono nuovo non entra
        auto reverb = makeReverb (1.0f);
        run (*reverb, 4.0, burst(), left, right, [&] (int sample)
        {
            if (sample >= (int) (0.3 * rate))
                set (*reverb, "freeze", 1.0f);
        });

        const auto early = energyDb (left, right, 0.6, 1.0), late = energyDb (left, right, 3.5, 4.0);
        check (std::abs (late - early) < 3.0f, "Freeze: la coda resta ferma (" + juce::String (late - early, 1) + " dB in 3 secondi)");

        set (*reverb, "freeze", 0.0f);
        run (*reverb, 2.0, [] (int, int) { return 0.0f; }, left, right);
        check (energyDb (left, right, 1.5, 2.0) < late - 30.0f, "Freeze spento: la coda si spegne di nuovo");
    }

    {
        // Nessun modo esplode, neanche con tutto al massimo (30 s, bassi lunghi, rumore forte, poi Freeze): con il
        // Freeze la coda resta com'è, non cresce da sola
        auto healthy = true;
        auto loudest = 0.0f, growth = -100.0f;

        for (int mode = 0; mode < ReverbProcessor::numModes; ++mode)
        {
            auto reverb = makeReverb (30.0f, mode);
            set (*reverb, "lowMult", 2.0f);
            set (*reverb, "highMult", 1.0f);
            set (*reverb, "modAmount", 1.0f);
            set (*reverb, "size", 1.0f);
            set (*reverb, "diffusion", 1.0f);
            reverb->reset();
            juce::Random random (mode);
            run (*reverb, 8.0, [&] (int sample, int) { return sample < (int) (3.0 * rate) ? random.nextFloat() * 2.0f - 1.0f : 0.0f; }, left, right,
                 [&] (int sample) { set (*reverb, "freeze", sample > (int) (3.0 * rate) ? 1.0f : 0.0f); });
            growth = std::max (growth, energyDb (left, right, 7.5, 8.0) - energyDb (left, right, 3.5, 4.0));

            for (size_t i = 0; i < left.size(); ++i)
            {
                healthy = healthy && std::isfinite (left[i]) && std::isfinite (right[i]);
                loudest = std::max ({ loudest, std::abs (left[i]), std::abs (right[i]) });
            }
        }

        check (healthy && growth < 2.0f, "Tutti i modi al massimo, poi Freeze: niente esplode, la coda non cresce da sola (picco "
                                             + juce::String (loudest, 2) + ", " + juce::String (growth, 1) + " dB in 4 s)");
    }

    {
        // Non metallica: nelle stanze piccole (Room, Chamber, Plate) nessuna risonanza resta ferma nella coda
        juce::String values;
        auto worst = 0.0f;

        for (auto mode : { 0, 1, 3 })
        {
            auto reverb = makeReverb (2.5f, mode);
            set (*reverb, "early", 0.0f);
            run (*reverb, 1.6, [] (int sample, int) { return sample == 0 ? 1.0f : 0.0f; }, left, right);
            const auto value = persistence (left, (int) (0.1 * rate));
            worst = std::max (worst, value);
            values << ReverbProcessor::modeName ((ReverbProcessor::Mode) mode) << " " << juce::String (value, 3) << "  ";
        }

        check (worst < 0.09f, "La coda non è metallica: le risonanze non restano ferme (" + values.trim() + ", prima del ritocco 0.12-0.14)");
    }

    {
        // I modi suonano forti più o meno uguale: un colpo di rumore, l'energia del primo secondo
        juce::String levels;
        auto lowest = 1000.0f, highest = -1000.0f;

        for (int mode = 0; mode < ReverbProcessor::numModes; ++mode)
        {
            auto reverb = makeReverb (2.0f, mode);
            run (*reverb, 1.2, burst(), left, right);
            const auto level = energyDb (left, right, 0.0, 1.2);
            lowest = std::min (lowest, level);
            highest = std::max (highest, level);
            levels << ReverbProcessor::modeName ((ReverbProcessor::Mode) mode) << " " << juce::String (level, 1) << "  ";
        }

        std::cout << "        (" << levels << ")\n";
        check (highest - lowest < 6.0f, "I modi suonano forti più o meno uguale (" + juce::String (highest - lowest, 1) + " dB fra il più piano e il più forte)");
    }

    {
        auto reverb = makeReverb();
        set (*reverb, "mix", 0.3f);
        reverb->applyStartingPoint (ReverbProcessor::startingPoints().front());
        check ((int) reverb->parameters.getRawParameterValue ("mode")->load() == (int) ReverbProcessor::Mode::plate
                   && std::abs (reverb->parameters.getRawParameterValue ("mix")->load() - 0.22f) < 0.01f,
               "Punto di partenza \"Vocal plate\": la lastra, con il suo Mix");

        set (*reverb, "mix", 1.0f);
        reverb->applyStartingPoint (ReverbProcessor::startingPoints().back());
        check (reverb->parameters.getRawParameterValue ("mix")->load() > 0.99f, "...su un ritorno (Mix 100 %) il Mix resta al 100 %");
    }

    {
        auto reverb = makeReverb (4.5f, 5);
        set (*reverb, "color", 2.0f);
        set (*reverb, "preSync", 1.0f);
        juce::MemoryBlock state;
        reverb->getStateInformation (state);
        auto again = std::make_unique<ReverbProcessor>();
        again->setStateInformation (state.getData(), (int) state.getSize());
        const auto value = [&] (const char* id) { return again->parameters.getRawParameterValue (id)->load(); };
        check ((int) value ("mode") == 5 && (int) value ("color") == 2 && std::abs (value ("decay") - 4.5f) < 0.01f && value ("preSync") > 0.5f,
               "Il brano ricorda il riverbero");
    }

    check (Effects::create ("reverb") != nullptr && Effects::nameOf ("reverb") == "Reverb", "Il Reverb è nel menu degli effetti");

    {
        // Duck: mentre suona un tono forte la coda scende di circa Amount; finito il tono torna
        const auto measure = [&] (bool duck)
        {
            auto reverb = makeReverb (3.0f);
            set (*reverb, "duckOn", duck ? 1.0f : 0.0f);
            set (*reverb, "duckAmount", 12.0f);
            set (*reverb, "duckRelease", 100.0f);
            reverb->reset();
            run (*reverb, 2.0, [] (int sample, int)
            {
                return sample < (int) rate ? 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * sample / rate) : 0.0f;
            }, left, right);
            return std::pair { energyDb (left, right, 0.6, 1.0), energyDb (left, right, 1.5, 1.9) };
        };

        const auto [playingFree, pauseFree] = measure (false);
        const auto [playingDucked, pauseDucked] = measure (true);
        check (playingDucked < playingFree - 9.0f && playingDucked > playingFree - 14.0f,
               "Duck 12 dB: mentre il suono entra la coda scende (" + juce::String (playingDucked - playingFree, 1) + " dB)");
        check (std::abs (pauseDucked - pauseFree) < 2.0f, "...e nella pausa torna su (" + juce::String (pauseDucked - pauseFree, 1) + " dB)");
    }

    {
        // Gate: dopo il colpo e Hold la coda si chiude
        const auto tailAfter = [&] (bool gate)
        {
            auto reverb = makeReverb (3.0f);
            set (*reverb, "gateOn", gate ? 1.0f : 0.0f);
            set (*reverb, "gateThreshold", -30.0f);
            set (*reverb, "gateHold", 150.0f);
            reverb->reset();
            run (*reverb, 1.0, burst(), left, right);
            return std::pair { energyDb (left, right, 0.06, 0.18), energyDb (left, right, 0.5, 1.0) };
        };

        const auto [holdFree, tailFree] = tailAfter (false);
        const auto [holdGated, tailGated] = tailAfter (true);
        check (std::abs (holdGated - holdFree) < 1.0f && tailGated < tailFree - 60.0f,
               "Gate: la coda resta durante Hold, poi si chiude (" + juce::String (juce::roundToInt (tailGated - tailFree)) + " dB)");
    }

    {
        using Drive = ReverbProcessor::Drive;
        auto bounded = true;

        for (auto type : { Drive::tape, Drive::tube, Drive::fuzz })
            for (auto amount : { 0.0f, 0.5f, 1.0f })
                bounded = bounded && std::abs (ReverbProcessor::saturate (type, 20.0f, amount)) < 1.5f
                                  && std::abs (ReverbProcessor::saturate (type, 0.001f, amount) / 0.001f) < 1.8f;

        check (bounded, "Drive: anche un suono enorme resta contenuto, uno piccolo sale al massimo di 5 dB");
        check (std::abs (ReverbProcessor::saturate (Drive::tube, 0.5f, 0.8f) + ReverbProcessor::saturate (Drive::tube, -0.5f, 0.8f)) > 0.01f,
               "Tube: le punte sopra e sotto si piegano diverse (armoniche pari)");

        auto reverb = makeReverb (2.0f);
        set (*reverb, "driveOn", 1.0f);
        set (*reverb, "drive", 1.0f);
        set (*reverb, "driveType", 2.0f);
        reverb->reset();
        run (*reverb, 1.0, burst(), left, right);
        auto finite = true;

        for (size_t i = 0; i < left.size(); ++i)
            finite = finite && std::isfinite (left[i]) && std::abs (left[i]) < 4.0f;

        check (finite, "Fuzz al massimo sulla coda: niente esplode");
    }

    {
        // Su un ritorno ci stanno più effetti: il Reverb e dopo il Compressor (e uno in mezzo)
        AudioEngine engine;
        auto& chain = engine.getReturn (0).effects;
        chain.add ("reverb");
        chain.add ("compressor");
        chain.add ("eq", 1);
        const auto& slots = chain.getSlots();
        check (slots.size() == 3 && slots[0]->type == "reverb" && slots[1]->type == "eq" && slots[2]->type == "compressor",
               "Un ritorno tiene più effetti: Reverb, EQ aggiunto dopo il Reverb, Compressor");
    }
}
