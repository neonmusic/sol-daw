// Test del Limiter: sotto il tetto il suono passa uguale (solo in ritardo, quanto dichiarato); Gain alza; nessun
// campione supera il Ceiling; True peak ferma anche le punte fra un campione e l'altro; la Release torna su, Auto più
// piano quando ha schiacciato a lungo; Link; Saturate fa più forte con meno riduzione; cambiare Attack mentre suona;
// la loudness; il brano ricorda tutto.

#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "../src/effects/Effects.h"
#include "../src/effects/LimiterProcessor.h"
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

    std::unique_ptr<LimiterProcessor> makeLimiter()
    {
        auto limiter = std::make_unique<LimiterProcessor>();
        limiter->prepareToPlay (rate, blockSize);
        return limiter;
    }

    void run (LimiterProcessor& limiter, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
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

            limiter.processBlock (buffer, midi);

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

    float peakOf (const std::vector<float>& samples, double from = 0.0)
    {
        auto peak = 0.0f;

        for (auto i = (size_t) (from * rate); i < samples.size(); ++i)
            peak = std::max (peak, std::abs (samples[i]));

        return peak;
    }

    // La punta vera di un suono (anche fra un campione e l'altro): rifatto a 4 volte i campioni
    float truePeakOf (const std::vector<float>& samples, double from)
    {
        const auto start = (size_t) (from * rate);
        const auto count = samples.size() - start;
        juce::dsp::Oversampling<float> oversampling (1, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversampling.initProcessing (count);
        juce::AudioBuffer<float> copy (1, (int) count);
        copy.copyFrom (0, 0, samples.data() + start, (int) count);
        juce::dsp::AudioBlock<float> block (copy);
        const auto up = oversampling.processSamplesUp (block);
        auto peak = 0.0f;

        for (size_t i = up.getNumSamples() / 4; i < up.getNumSamples(); ++i) // senza l'inizio del filtro
            peak = std::max (peak, std::abs (up.getSample (0, (int) i)));

        return peak;
    }

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int sample, int) { return amplitude * (float) std::sin (twoPi * hz * sample / rate); };
    }
}

void runLimiterTests()
{
    std::cout << "\nLimiter\n";
    std::vector<float> left, right;
    const auto minusOne = juce::Decibels::decibelsToGain (-1.0f);

    {
        auto limiter = makeLimiter();
        run (*limiter, 1.0, sine (440.0, 0.316f), left, right);
        const auto in = 20.0f * std::log10 (0.316f / std::sqrt (2.0f)), out = rmsDb (left, 0.5, 1.0);
        check (std::abs (out - in) < 0.05f && limiter->getReduction (0) < 0.01f, "Sotto il tetto il suono passa uguale (" + juce::String (out - in, 3) + " dB)");
    }

    {
        auto limiter = makeLimiter();
        run (*limiter, 0.2, [] (int sample, int) { return sample == 100 ? 0.1f : 0.0f; }, left, right);
        const auto loudest = (int) std::distance (left.begin(), std::max_element (left.begin(), left.end()));
        check (std::abs (loudest - 100 - limiter->getLatencySamples()) <= 1,
               "Il ritardo dichiarato è quello vero (" + juce::String (limiter->getLatencySamples()) + " campioni, "
                   + juce::String (limiter->getLatencySamples() / rate * 1000.0, 1) + " ms)");
    }

    {
        auto limiter = makeLimiter();
        set (*limiter, "gain", 6.0f);
        limiter->reset();
        run (*limiter, 1.0, sine (440.0, 0.1f), left, right);
        const auto in = 20.0f * std::log10 (0.1f / std::sqrt (2.0f));
        check (std::abs (rmsDb (left, 0.5, 1.0) - in - 6.0f) < 0.1f, "Gain +6 dB: il suono sale di 6 dB");
    }

    {
        // Rumore fortissimo: nessun campione oltre -1 dB, in tutti e tre gli Attack
        auto worst = 0.0f;

        for (int speed = 0; speed < 3; ++speed)
        {
            auto limiter = makeLimiter();
            set (*limiter, "gain", 12.0f);
            set (*limiter, "attack", (float) speed);
            limiter->reset();
            juce::Random random (speed);
            run (*limiter, 2.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right);
            worst = std::max ({ worst, peakOf (left), peakOf (right) });
        }

        check (worst <= minusOne + 1.0e-6f, "Rumore +12 dB, Ceiling -1 dB: nessun campione lo supera (picco "
                                               + juce::String (juce::Decibels::gainToDecibels (worst), 2) + " dB)");
    }

    {
        // Un seno a un quarto dei campioni, sfasato: i campioni stanno sotto la punta vera (che è fra l'uno e l'altro)
        const auto shifted = [] (int sample, int) { return 0.98f * (float) std::sin (twoPi * 0.25 * sample + 0.25 * juce::MathConstants<double>::pi); };
        auto withTruePeak = makeLimiter();
        run (*withTruePeak, 0.5, shifted, left, right);
        const auto on = juce::Decibels::gainToDecibels (truePeakOf (left, 0.2));
        auto without = makeLimiter();
        set (*without, "truePeak", 0.0f);
        without->reset();
        run (*without, 0.5, shifted, left, right);
        const auto off = juce::Decibels::gainToDecibels (truePeakOf (left, 0.2));
        check (on < -0.8f && off > -0.5f, "True peak: anche la punta fra i campioni resta sotto il tetto (" + juce::String (on, 2) + " dB; senza: "
                                              + juce::String (off, 2) + " dB)");
    }

    {
        // Release: dopo un colpo forte il suono piano torna com'era
        auto limiter = makeLimiter();
        set (*limiter, "autoRelease", 0.0f);
        set (*limiter, "release", 50.0f);
        limiter->reset();
        run (*limiter, 1.2, [] (int sample, int)
        {
            const auto amplitude = sample < (int) (0.5 * rate) ? 2.0f : 0.1f;
            return amplitude * (float) std::sin (twoPi * 300.0 * sample / rate);
        }, left, right);
        const auto expected = 20.0f * std::log10 (0.1f / std::sqrt (2.0f));
        check (std::abs (rmsDb (left, 0.9, 1.2) - expected) < 0.2f, "Release 50 ms: dopo il colpo il suono piano torna uguale");

        // Auto: dopo un colpo breve torna prima che dopo aver schiacciato a lungo
        const auto stillDown = [&] (double loudSeconds)
        {
            auto automatic = makeLimiter();
            run (*automatic, loudSeconds + 0.15, [loudSeconds] (int sample, int)
            {
                const auto amplitude = sample < (int) (loudSeconds * rate) ? 2.0f : 0.1f;
                return amplitude * (float) std::sin (twoPi * 300.0 * sample / rate);
            }, left, right);

            // Quanto manca ancora, 100 ms dopo la fine del colpo (il suono esce con il suo ritardo)
            const auto at = loudSeconds + 0.1 + automatic->getLatencySamples() / rate;
            return expected - rmsDb (left, at, at + 0.02);
        };

        const auto afterHit = stillDown (0.05), afterSqueeze = stillDown (2.0);
        check (afterSqueeze > afterHit + 1.0f, "Auto release: dopo un colpo torna in fretta, dopo una lunga compressione piano ("
                                                   + juce::String (afterHit, 1) + " / " + juce::String (afterSqueeze, 1) + " dB)");
    }

    {
        // Link: la sinistra fortissima, la destra piano
        const auto rightLevel = [&] (float amount)
        {
            auto limiter = makeLimiter();
            set (*limiter, "link", amount);
            limiter->reset();
            run (*limiter, 1.0, [] (int sample, int channel)
            {
                return (channel == 0 ? 2.0f : 0.1f) * (float) std::sin (twoPi * 300.0 * sample / rate);
            }, left, right);
            return rmsDb (right, 0.5, 1.0);
        };

        const auto alone = rightLevel (0.0f), linked = rightLevel (1.0f);
        const auto expected = 20.0f * std::log10 (0.1f / std::sqrt (2.0f));
        check (std::abs (alone - expected) < 0.2f && linked < alone - 5.0f,
               "Link: a 0 % la destra resta com'è, a 100 % scende con la sinistra (" + juce::String (linked - alone, 1) + " dB)");
    }

    {
        // Saturate: le punte arrotondate prima, il limiter schiaccia meno e il suono resta più forte
        const auto measure = [&] (float amount)
        {
            auto limiter = makeLimiter();
            set (*limiter, "gain", 10.0f);
            set (*limiter, "saturate", amount);
            limiter->reset();
            juce::Random random (8);
            run (*limiter, 1.5, [&] (int sample, int)
            {
                const auto beat = (sample % 12000) / 12000.0f;
                return 0.5f * std::exp (-beat * 12.0f) * (random.nextFloat() * 2.0f - 1.0f);
            }, left, right);
            return std::pair { rmsDb (left, 0.5, 1.5), peakOf (left, 0.5) };
        };

        const auto [clean, cleanPeak] = measure (0.0f);
        const auto [saturated, saturatedPeak] = measure (1.0f);
        check (saturated > clean + 0.5f && saturatedPeak <= minusOne + 1.0e-6f,
               "Saturate: più forte (" + juce::String (saturated - clean, 1) + " dB) e sempre sotto il tetto");
    }

    {
        auto limiter = makeLimiter();
        set (*limiter, "gain", 12.0f);
        limiter->reset();
        juce::Random random (2);
        run (*limiter, 2.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right,
             [&] (int sample) { set (*limiter, "attack", (float) ((sample / 9600) % 3)); });
        auto healthy = true;

        for (auto value : left)
            healthy = healthy && std::isfinite (value);

        check (healthy && peakOf (left) <= minusOne + 1.0e-6f, "Cambiare Attack mentre suona: niente salti oltre il tetto");

        std::vector<double> steps;
        limiter->getLoudness().takeSteps (steps);
        check (steps.size() >= 15, "La loudness si misura mentre suona (" + juce::String ((int) steps.size()) + " pezzi da 100 ms)");
    }

    {
        auto limiter = makeLimiter();
        set (*limiter, "ceiling", -0.3f);
        set (*limiter, "attack", 0.0f);
        set (*limiter, "autoRelease", 0.0f);
        juce::MemoryBlock state;
        limiter->getStateInformation (state);
        LimiterProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        const auto value = [&] (const char* id) { return again.parameters.getRawParameterValue (id)->load(); };
        check (std::abs (value ("ceiling") + 0.3f) < 0.01f && (int) value ("attack") == 0 && value ("autoRelease") < 0.5f, "Il brano ricorda il limiter");
    }

    check (Effects::create ("limiter") != nullptr && Effects::nameOf ("limiter") == "Limiter", "Il Limiter è nel menu degli effetti");

    {
        // Il Master ha la sua catena di effetti, e il brano la ricorda
        AudioEngine engine;
        engine.masterEffects.add ("eq");
        auto* slot = engine.masterEffects.add ("limiter");
        set (*slot->processor, "ceiling", -0.5f);
        auto read = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()));
        AudioEngine loaded;

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        const auto& slots = loaded.masterEffects.getSlots();
        const auto* limiter = slots.size() == 2 ? dynamic_cast<LimiterProcessor*> (slots[1]->processor.get()) : nullptr;
        check (limiter != nullptr && slots[0]->type == "eq" && std::abs (limiter->parameters.getRawParameterValue ("ceiling")->load() + 0.5f) < 0.01f,
               "Il Master ha i suoi effetti (EQ e Limiter) e il brano li ricorda");
    }
}
