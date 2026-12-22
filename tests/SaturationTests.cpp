// Test della Saturation: con Mix a 0 il suono passa identico (solo in ritardo, quanto dichiarato); i quattro caratteri
// hanno armoniche diverse (Tube le pari, Transistor e Hard le dispari, Hard le più alte); Transistor è più pulito
// suonando piano; Tape si mangia gli acuti spingendo; Auto gain tiene il volume; Low cut lascia i bassi puliti; niente
// esplode; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/SaturationProcessor.h"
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

    std::unique_ptr<SaturationProcessor> makeSaturation (int mode = 0, float drive = 0.3f, bool automatic = true)
    {
        auto saturation = std::make_unique<SaturationProcessor>();
        saturation->prepareToPlay (rate, blockSize);
        set (*saturation, "mode", (float) mode);
        set (*saturation, "drive", drive);
        set (*saturation, "autoGain", automatic ? 1.0f : 0.0f);
        saturation->reset();
        return saturation;
    }

    void run (SaturationProcessor& saturation, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        outLeft.clear();

        for (int start = 0; start < total; start += blockSize)
        {
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (channel, i, input (start + i, channel));

            saturation.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
                outLeft.push_back (buffer.getSample (0, i));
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
        return [hz, amplitude] (int sample, int) { return amplitude * (float) std::sin (twoPi * hz * sample / rate); };
    }
}

void runSaturationTests()
{
    std::cout << "\nSaturation\n";
    std::vector<float> out;
    using Mode = SaturationProcessor::Mode;

    {
        auto saturation = makeSaturation (3, 0.9f);
        set (*saturation, "mix", 0.0f);
        saturation->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
        run (*saturation, 0.2, input, out);
        const auto latency = saturation->getLatencySamples();
        auto same = latency > 0;

        for (size_t i = (size_t) latency; i < out.size(); ++i)
            same = same && juce::exactlyEqual (out[i], input ((int) i - latency, 0));

        check (same, "Mix 0 %: il suono passa identico, in ritardo di " + juce::String (latency) + " campioni (quanto dichiarato)");
    }

    {
        const auto harmonicsOf = [] (int mode, float bias = 0.0f)
        {
            auto saturation = makeSaturation (mode, 0.6f);
            set (*saturation, "bias", bias);
            return saturation->harmonics (0.5f);
        };

        const auto tube = harmonicsOf (0), tape = harmonicsOf (1), transistor = harmonicsOf (2), hard = harmonicsOf (3);
        check (tube[1] > tube[2] + 3.0f, "Tube: la 2ª armonica (pari) più forte della 3ª (" + juce::String (juce::roundToInt (tube[1])) + " / " + juce::String (juce::roundToInt (tube[2])) + " dB)");
        check (transistor[2] > transistor[1] + 20.0f && hard[2] > hard[1] + 20.0f, "Transistor e Hard: le dispari, senza Bias quasi niente pari");
        check (hard[8] > tape[8] + 6.0f, "Hard: molte più armoniche alte del Tape (9ª: " + juce::String (juce::roundToInt (hard[8])) + " / " + juce::String (juce::roundToInt (tape[8])) + " dB)");
        const auto biased = harmonicsOf (2, 0.8f);
        check (biased[1] > transistor[1] + 15.0f, "Bias: l'asimmetria porta le armoniche pari");
    }

    {
        auto saturation = makeSaturation (2, 0.5f);
        const auto soft = saturation->harmonics (0.02f), loud = saturation->harmonics (0.8f);
        check (soft[2] < loud[2] - 20.0f, "Transistor: suonando piano è molto più pulito (3ª: " + juce::String (juce::roundToInt (soft[2])) + " / " + juce::String (juce::roundToInt (loud[2])) + " dB)");
    }

    {
        // Tape spinto si mangia gli acuti (un suono piccolo, niente saturazione: solo il nastro)
        auto saturation = makeSaturation (1, 1.0f, false);
        run (*saturation, 0.5, [] (int sample, int) { return 0.0005f * (float) (std::sin (twoPi * 1000.0 * sample / rate) + std::sin (twoPi * 12000.0 * sample / rate)); }, out);
        const auto lows = levelAt (out, 1000.0, 0.2, 0.5), highs = levelAt (out, 12000.0, 0.2, 0.5);
        check (highs < lows - 6.0f, "Tape spinto: gli acuti calano (" + juce::String (highs - lows, 1) + " dB a 12 kHz)");
    }

    {
        const auto level = [&] (bool automatic)
        {
            auto saturation = makeSaturation (0, 0.8f, automatic);
            run (*saturation, 2.0, sine (440.0, 0.25f), out);
            return rmsDb (out, 1.5, 2.0);
        };

        const auto in = 20.0f * std::log10 (0.25f / std::sqrt (2.0f));
        const auto compensated = level (true), raw = level (false);
        check (std::abs (compensated - in) < 1.5f && raw > in + 6.0f, "Auto gain: con tanto Drive il volume resta quello (" + juce::String (compensated - in, 1)
                                                                          + " dB; senza: +" + juce::String (raw - in, 1) + " dB)");
    }

    {
        // Low cut: un basso a 50 Hz spinto forte; con Low cut a 150 Hz le sue armoniche (150 Hz) quasi spariscono
        const auto third = [&] (float cut)
        {
            auto saturation = makeSaturation (3, 0.9f);
            set (*saturation, "lowCut", cut);
            saturation->reset();
            run (*saturation, 1.0, sine (50.0, 0.5f), out);
            return levelAt (out, 150.0, 0.5, 1.0) - levelAt (out, 50.0, 0.5, 1.0);
        };

        const auto dirty = third (20.0f), clean = third (150.0f);
        check (clean < dirty - 15.0f, "Low cut 150 Hz: il basso sotto resta pulito (3ª armonica " + juce::String (juce::roundToInt (dirty)) + " → " + juce::String (juce::roundToInt (clean)) + " dB)");
    }

    {
        auto healthy = true;
        auto loudest = 0.0f;

        for (int mode = 0; mode < SaturationProcessor::numModes; ++mode)
        {
            auto saturation = makeSaturation (mode, 1.0f);
            set (*saturation, "bias", 1.0f);
            set (*saturation, "color", 1.0f);
            saturation->reset();
            juce::Random random (mode);
            run (*saturation, 1.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, out);

            for (auto value : out)
            {
                healthy = healthy && std::isfinite (value);
                loudest = std::max (loudest, std::abs (value));
            }
        }

        check (healthy && loudest < 8.0f, "Tutto al massimo in tutti i caratteri: niente esplode (picco " + juce::String (loudest, 2) + ")");
    }

    {
        auto saturation = makeSaturation (2, 0.55f);
        set (*saturation, "lowCut", 120.0f);
        set (*saturation, "tone", -0.3f);
        juce::MemoryBlock state;
        saturation->getStateInformation (state);
        SaturationProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        const auto value = [&] (const char* id) { return again.parameters.getRawParameterValue (id)->load(); };
        check ((int) value ("mode") == (int) Mode::transistor && std::abs (value ("drive") - 0.55f) < 0.01f && std::abs (value ("lowCut") - 120.0f) < 1.0f,
               "Il brano ricorda la saturazione");
    }

    check (Effects::create ("saturation") != nullptr && Effects::nameOf ("saturation") == "Saturation", "La Saturation è nel menu degli effetti");
}
