// Test di Pitch: il ritardo dichiarato (solo col Pitch acceso); a zero (e con Mix a 0) il suono identico, solo in
// ritardo; Poly porta una nota e un accordo dove devono andare, allo stesso volume; Mono porta una voce (ricca di
// armoniche) all'ottava; Keep formants tiene il colore; Freq Shift sposta di tanti Hz su o giù, il Feedback non
// esplode; Ring Mod fa le due bande, Balance ne tiene una; Parallel resta allineato; i punti di partenza non
// superano 0 dB; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/PitchProcessor.h"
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

    float get (PitchProcessor& pitch, const juce::String& id) { return pitch.parameters.getRawParameterValue (id)->load(); }

    // Un Pitch con i tre moduli spenti; poi i valori che servono al test
    std::unique_ptr<PitchProcessor> makePitch (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto pitch = std::make_unique<PitchProcessor>();
        set (*pitch, "pitchOn", 0.0f);

        for (const auto& [id, value] : values)
            set (*pitch, id, value);

        pitch->prepareToPlay (rate, blockSize);
        return pitch;
    }

    struct Stereo
    {
        std::vector<float> left, right;
    };

    Stereo run (PitchProcessor& pitch, double seconds, const std::function<float (int, int)>& input)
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

            pitch.processBlock (buffer, midi);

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

    // La frequenza di un seno, contando gli zeri (con la frazione fra un campione e l'altro)
    double sineFrequency (const std::vector<float>& samples, double from, double to)
    {
        double first = -1.0, last = -1.0;
        auto count = 0;

        for (auto i = (size_t) (from * rate); i < std::min (samples.size(), (size_t) (to * rate)); ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
            {
                const auto at = (double) i - 1.0 + samples[i - 1] / (samples[i - 1] - samples[i]);

                if (first < 0.0)
                    first = at;

                last = at;
                ++count;
            }

        return count > 1 ? (count - 1) * rate / (last - first) : 0.0;
    }

    // La nota di un suono con le armoniche: il primo picco dell'autocorrelazione normalizzata
    double harmonicFrequency (const std::vector<float>& samples, double from)
    {
        const auto start = (size_t) (from * rate);
        const auto window = 4096;
        auto bestLag = 0;
        auto best = 0.0;

        for (int lag = 40; lag < 1200; ++lag)
        {
            double sum = 0.0, energyA = 0.0, energyB = 0.0;

            for (int j = 0; j < window; ++j)
            {
                const auto a = samples[start + (size_t) j], b = samples[start + (size_t) (j + lag)];
                sum += a * b;
                energyA += a * a;
                energyB += b * b;
            }

            const auto value = sum / std::sqrt (energyA * energyB + 1.0e-20);

            if (value > best + 1.0e-9 && value > 0.8)
            {
                best = value;
                bestLag = lag;
            }
            else if (bestLag > 0 && value < best - 0.05)
            {
                break;
            }
        }

        return bestLag > 0 ? rate / bestLag : 0.0;
    }

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int n, int) { return amplitude * (float) std::sin (twoPi * hz * n / rate); };
    }

    // Una "voce": un'onda a dente di sega a 150 Hz (tante armoniche) che passa per una risonanza a 1 kHz (un formante)
    std::vector<float> voice (double seconds, double hz = 150.0)
    {
        std::vector<float> samples ((size_t) (seconds * rate));
        double phase = 0.0, low = 0.0, band = 0.0;
        const auto f = 2.0 * std::sin (juce::MathConstants<double>::pi * 1000.0 / rate), damping = 0.15;

        for (auto& value : samples)
        {
            phase += hz / rate;
            phase -= std::floor (phase);
            const auto saw = 2.0 * phase - 1.0;
            low += f * band;
            const auto high = saw - low - damping * band;
            band += f * high;
            value = (float) (0.1 * (0.3 * saw + band));
        }

        return samples;
    }

    float bandEnergy (const std::vector<float>& samples, double lowHz, double highHz)
    {
        auto total = 0.0;

        for (auto hz = lowHz; hz <= highHz; hz += 25.0)
            total += std::pow (10.0, levelAt (samples, hz, 1.0, 2.0) / 10.0);

        return (float) (10.0 * std::log10 (total + 1.0e-20));
    }
}

void runPitchTests()
{
    std::cout << "\nPitch\n";

    {
        auto created = Effects::create ("pitch");
        auto plain = makePitch ({ { "shiftOn", 1 }, { "ringOn", 1 } });
        auto shifting = makePitch ({ { "pitchOn", 1 } });
        auto mono = makePitch ({ { "pitchOn", 1 }, { "pitchMode", 1 } });
        check (dynamic_cast<PitchProcessor*> (created.get()) != nullptr && Effects::nameOf ("pitch") == "Pitch" && plain->getLatencySamples() == 0
                   && shifting->getLatencySamples() == 2048 && mono->getLatencySamples() > 2048,
               "Si crea; ritardo solo col Pitch acceso (Standard " + juce::String (shifting->getLatencySamples()) + " campioni, Mono "
                   + juce::String (mono->getLatencySamples()) + ")");
    }

    {
        // A zero: identico, solo in ritardo (Poly e Mono); Mix a 0 lo stesso
        const auto identical = [] (std::initializer_list<std::pair<const char*, float>> values)
        {
            auto pitch = makePitch (values);
            const auto latency = (size_t) pitch->getLatencySamples();
            const auto input = sine (440.0, 0.5f);
            const auto out = run (*pitch, 1.0, input);
            auto worst = 0.0f;

            for (size_t i = latency; i < out.left.size(); ++i)
                worst = std::max (worst, std::abs (out.left[i] - input ((int) (i - latency), 0)));

            return worst;
        };

        check (identical ({ { "pitchOn", 1 } }) < 1.0e-5f && identical ({ { "pitchOn", 1 }, { "pitchMode", 1 } }) < 1.0e-6f
                   && identical ({ { "pitchOn", 1 }, { "shiftOn", 1 }, { "ringOn", 1 }, { "pitch", 7 }, { "mix", 0 } }) < 1.0e-6f,
               "Pitch a zero (Poly e Mono) e Mix a 0: il suono identico, solo in ritardo");
    }

    {
        // Poly: una nota va esattamente dove deve, allo stesso volume
        const auto measure = [] (float semitones, float cents, int quality)
        {
            auto pitch = makePitch ({ { "pitchOn", 1 }, { "pitch", semitones }, { "cents", cents }, { "quality", (float) quality } });
            const auto out = run (*pitch, 2.0, sine (440.0, 0.5f));
            const auto expected = 440.0 * std::pow (2.0, (semitones + cents / 100.0) / 12.0);
            return std::make_pair (sineFrequency (out.left, 0.5, 1.9) / expected - 1.0, rmsDb (out.left, 0.5, 1.9) - rmsDb (run (*makePitch(), 2.0, sine (440.0, 0.5f)).left, 0.5, 1.9));
        };

        auto worstPitch = 0.0, worstLevel = 0.0;

        for (const auto& [semitones, cents, quality] : std::initializer_list<std::tuple<float, float, int>> { { 7, 0, 1 }, { -12, 0, 1 }, { 12, 0, 3 },
                                                                                                               { 3, 50, 0 }, { -24, 0, 2 }, { 24, 0, 1 } })
        {
            const auto [error, level] = measure (semitones, cents, quality);
            worstPitch = std::max (worstPitch, std::abs (error));
            worstLevel = std::max (worstLevel, (double) std::abs (level));
        }

        check (worstPitch < 0.002 && worstLevel < 1.5, "Poly: la nota esatta (errore " + juce::String (worstPitch * 100.0, 3) + " %) e lo stesso volume ("
                                                           + juce::String (worstLevel, 2) + " dB), da -24 a +24, con i cents");
    }

    {
        // Poly, un accordo un'ottava su: ci sono le tre note nuove, le vecchie no
        auto pitch = makePitch ({ { "pitchOn", 1 }, { "pitch", 12 } });
        const auto out = run (*pitch, 2.0, [] (int n, int) { return 0.2f * (float) (std::sin (twoPi * 220.0 * n / rate) + std::sin (twoPi * 277.18 * n / rate)
                                                                                     + std::sin (twoPi * 329.63 * n / rate)); });
        const auto lowest = std::min ({ levelAt (out.left, 440.0, 0.5, 1.9), levelAt (out.left, 554.37, 0.5, 1.9), levelAt (out.left, 659.26, 0.5, 1.9) });
        const auto old = std::max ({ levelAt (out.left, 220.0, 0.5, 1.9), levelAt (out.left, 277.18, 0.5, 1.9), levelAt (out.left, 329.63, 0.5, 1.9) });
        check (lowest > -20.0f && old < lowest - 25.0f, "Poly: un accordo all'ottava (le note nuove " + juce::String (lowest, 1) + " dB, le vecchie " + juce::String (old, 1) + " dB)");
    }

    {
        // Gli attacchi: un colpo secco spostato di una quarta resta secco (poco suono prima del colpo)
        const auto clicks = [] (int n, int)
        {
            const auto t = std::fmod (n / rate, 0.5);
            return t < 0.02 ? 0.8f * (float) (std::sin (twoPi * 2000.0 * t) * std::exp (-t / 0.004)) : 0.0f;
        };

        const auto smear = [&clicks] (int mode)
        {
            auto pitch = makePitch ({ { "pitchOn", 1 }, { "pitch", 5 }, { "pitchMode", (float) mode } });
            const auto out = run (*pitch, 2.5, clicks).left;
            // Dove esce davvero il colpo (il Mono lo può spostare di un paio di millisecondi)
            auto at = 1.5 + pitch->getLatencySamples() / rate;
            auto loudest = 0.0f;
            const auto expected = (size_t) (at * rate);

            for (auto i = expected - 720; i < expected + 720; ++i)
                if (std::abs (out[i]) > loudest)
                {
                    loudest = std::abs (out[i]);
                    at = (double) i / rate;
                }

            return rmsDb (out, at - 0.03, at - 0.003) - rmsDb (out, at - 0.001, at + 0.01);
        };

        const auto poly = smear (0), mono = smear (1);
        check (poly < -20.0f && mono < -20.0f, "Gli attacchi restano secchi (prima del colpo: Poly " + juce::String (poly, 1) + " dB, Mono " + juce::String (mono, 1) + " dB)");
    }

    {
        // Mono: una voce ricca di armoniche all'ottava e alla quinta sotto
        const auto source = voice (2.0);
        const auto input = [&source] (int n, int) { return n < (int) source.size() ? source[(size_t) n] : 0.0f; };
        auto up = makePitch ({ { "pitchOn", 1 }, { "pitchMode", 1 }, { "pitch", 12 } });
        auto down = makePitch ({ { "pitchOn", 1 }, { "pitchMode", 1 }, { "pitch", -7 } });
        const auto upHz = harmonicFrequency (run (*up, 2.0, input).left, 1.0);
        const auto downHz = harmonicFrequency (run (*down, 2.0, input).left, 1.0);
        const auto expectedDown = 150.0 * std::pow (2.0, -7.0 / 12.0);
        check (std::abs (upHz / 300.0 - 1.0) < 0.01 && std::abs (downHz / expectedDown - 1.0) < 0.01,
               "Mono: la voce a " + juce::String (upHz, 1) + " Hz (300) e a " + juce::String (downHz, 1) + " Hz (" + juce::String (expectedDown, 1) + ")");
    }

    {
        // Keep formants: il formante resta a 1 kHz; senza, sale con la nota
        const auto source = voice (2.5);
        const auto input = [&source] (int n, int) { return n < (int) source.size() ? source[(size_t) n] : 0.0f; };
        const auto tilt = [&input] (int mode, bool keep)
        {
            auto pitch = makePitch ({ { "pitchOn", 1 }, { "pitchMode", (float) mode }, { "pitch", 7 }, { "keepFormants", keep ? 1.0f : 0.0f } });
            const auto out = run (*pitch, 2.5, input).left;
            return bandEnergy (out, 1350.0, 1650.0) - bandEnergy (out, 850.0, 1150.0);
        };

        const auto polyKept = tilt (0, true), polyMoved = tilt (0, false), monoKept = tilt (1, true), monoMoved = tilt (1, false);
        check (polyMoved > polyKept + 6.0f && monoMoved > monoKept + 6.0f,
               "Keep formants: il colore resta (Poly " + juce::String (polyKept, 1) + " contro " + juce::String (polyMoved, 1) + " dB, Mono "
                   + juce::String (monoKept, 1) + " contro " + juce::String (monoMoved, 1) + ")");
    }

    {
        // Freq Shift: 1000 Hz + 100 Hz = 1100 (non 1000 x qualcosa); Down: 900; Stereo: i due lati diversi
        const auto shifted = [] (int direction)
        {
            auto pitch = makePitch ({ { "shiftOn", 1 }, { "range", 1 }, { "shift", 0.2f }, { "direction", (float) direction } });
            return run (*pitch, 1.0, sine (1000.0, 0.5f));
        };

        const auto up = shifted (0), down = shifted (1);
        check (levelAt (up.left, 1100.0, 0.3, 0.9) > levelAt (up.left, 900.0, 0.3, 0.9) + 30.0f && levelAt (up.left, 1100.0, 0.3, 0.9) > -9.0f
                   && levelAt (down.left, 900.0, 0.3, 0.9) > levelAt (down.left, 1100.0, 0.3, 0.9) + 30.0f,
               "Freq Shift: 1000 Hz va a 1100 (Up) o a 900 (Down)");

        auto wide = makePitch ({ { "shiftOn", 1 }, { "range", 1 }, { "shift", 0.2f }, { "shiftStereo", 0.5f } });
        const auto out = run (*wide, 1.0, sine (1000.0, 0.5f));
        check (levelAt (out.left, 1075.0, 0.3, 0.9) > -9.0f && levelAt (out.right, 1125.0, 0.3, 0.9) > -9.0f, "Freq Shift Stereo: sinistra a 1075 Hz, destra a 1125");
    }

    {
        // Il Feedback al massimo su un suono forte: niente esplode, niente supera 0 dB
        auto pitch = makePitch ({ { "shiftOn", 1 }, { "range", 0 }, { "shift", 0.3f }, { "feedback", 0.95f } });
        const auto out = run (*pitch, 3.0, sine (300.0, 1.0f));
        auto peak = 0.0f;
        auto finite = true;

        for (auto value : out.left)
        {
            finite = finite && std::isfinite (value);
            peak = std::max (peak, std::abs (value));
        }

        check (finite && peak <= 1.0f && pitch->getClipHeld() > 0.0f, "Feedback al massimo: protetto (picco " + juce::String (peak, 3) + ")");
    }

    {
        // Ring Mod: 1000 Hz per 300 Hz = 700 e 1300, il 1000 sparisce; Balance tiene una banda sola
        const auto ring = [] (float balance)
        {
            auto pitch = makePitch ({ { "ringOn", 1 }, { "ringFrequency", 300.0f }, { "balance", balance } });
            const auto out = run (*pitch, 1.0, sine (1000.0, 0.5f));
            return std::make_tuple (levelAt (out.left, 700.0, 0.3, 0.9), levelAt (out.left, 1000.0, 0.3, 0.9), levelAt (out.left, 1300.0, 0.3, 0.9));
        };

        const auto [lower, middle, upper] = ring (0.0f);
        const auto [highLower, highMiddle, highUpper] = ring (1.0f);
        const auto [lowLower, lowMiddle, lowUpper] = ring (-1.0f);
        juce::ignoreUnused (highMiddle, lowMiddle);
        check (lower > -14.0f && upper > -14.0f && middle < lower - 40.0f, "Ring Mod: due bande a 700 e 1300 Hz, il 1000 sparisce");
        check (highUpper > highLower + 25.0f && lowLower > lowUpper + 25.0f, "Balance: High tiene solo 1300, Low solo 700");

        auto none = makePitch ({ { "ringOn", 1 }, { "depth", 0.0f } });
        const auto out = run (*none, 0.5, sine (1000.0, 0.5f));
        auto worst = 0.0f;

        for (size_t i = 0; i < out.left.size(); ++i)
            worst = std::max (worst, std::abs (out.left[i] - sine (1000.0, 0.5f) ((int) i, 0)));

        check (worst < 1.0e-6f, "Ring Mod con Depth a 0: il suono identico");
    }

    {
        // Parallel: i rami aspettano il Pitch, tutto resta allineato (Pitch a zero, Ring senza Depth: lo stesso suono)
        auto pitch = makePitch ({ { "pitchOn", 1 }, { "ringOn", 1 }, { "depth", 0.0f }, { "routing", 1 } });
        const auto latency = (size_t) pitch->getLatencySamples();
        const auto input = sine (440.0, 0.5f);
        const auto out = run (*pitch, 1.0, input);
        auto worst = 0.0f;

        for (size_t i = latency; i < out.left.size(); ++i)
            worst = std::max (worst, std::abs (out.left[i] - input ((int) (i - latency), 0)));

        check (worst < 1.0e-5f, "Parallel: i moduli restano allineati (differenza " + juce::String (worst) + ")");
    }

    {
        // Mono compatibile: con sinistra e destra uguali (e Stereo e Spread a zero) escono uguali
        auto pitch = makePitch ({ { "pitchOn", 1 }, { "shiftOn", 1 }, { "ringOn", 1 }, { "pitch", 5 }, { "balance", 0.5f } });
        const auto out = run (*pitch, 1.0, sine (440.0, 0.5f));
        auto worst = 0.0f;

        for (size_t i = 0; i < out.left.size(); ++i)
            worst = std::max (worst, std::abs (out.left[i] - out.right[i]));

        check (worst < 1.0e-6f, "Un suono mono resta mono, con i tre moduli accesi");
    }

    {
        // I punti di partenza: niente esplode, mai sopra 0 dB
        const auto source = voice (2.0);
        auto worst = 0.0f;
        auto finite = true;

        for (const auto& point : PitchProcessor::startingPoints())
        {
            auto pitch = makePitch();
            pitch->applyStartingPoint (point);
            const auto out = run (*pitch, 2.0, [&source] (int n, int) { return 6.0f * source[(size_t) std::min (n, (int) source.size() - 1)]; });

            for (auto value : out.left)
            {
                finite = finite && std::isfinite (value);
                worst = std::max (worst, std::abs (value));
            }
        }

        check (PitchProcessor::startingPoints().size() == 13 && finite && worst <= 1.0f,
               "13 punti di partenza: niente esplode, mai sopra 0 dB (picco " + juce::String (worst, 3) + ")");
    }

    {
        // Il brano ricorda tutto, anche il canale del Key
        auto first = makePitch ({ { "pitchOn", 1 }, { "routing", 2 }, { "order", 3 }, { "pitch", -5 }, { "quality", 3 }, { "range", 2 }, { "wave", 3 }, { "source", 1 } });
        first->setKeySource (Sidechain::Kind::track, 4);
        juce::MemoryBlock state;
        first->getStateInformation (state);
        PitchProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) get (second, "order") == 3 && (int) get (second, "routing") == 2 && std::abs (get (second, "pitch") + 5.0f) < 0.01f && (int) get (second, "quality") == 3
                   && (int) get (second, "wave") == 3 && second.getKeySource() == std::make_pair (Sidechain::Kind::track, 4) && second.request().index == 4,
               "Il brano ricorda moduli, ordine, valori e il canale del Key");
    }
}
