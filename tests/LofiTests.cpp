// Test del Lo-fi: tutto spento o Mix a 0 il suono passa identico; Redux arrotonda ai suoi bit e tiene i campioni,
// Aliasing lascia passare (o no) le frequenze sbagliate, Crush a 0 è pulito; Vinyl: il rumore non tocca il suono,
// Wow fa ondeggiare l'intonazione, crepitii e polvere arrivano, Wear si mangia gli alti, Age stringe lo stereo;
// Erosion lavora dove dice Freq e rosicchia di più con Depth; l'ordine conta; Low cut e High cut; Auto gain tiene
// il volume; i punti di partenza non fanno esplodere niente; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/LofiProcessor.h"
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

    float get (LofiProcessor& lofi, const juce::String& id) { return lofi.parameters.getRawParameterValue (id)->load(); }

    // Un Lo-fi con i tre motori spenti e senza Auto gain; poi i valori che servono al test
    std::unique_ptr<LofiProcessor> makeLofi (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto lofi = std::make_unique<LofiProcessor>();
        lofi->prepareToPlay (rate, blockSize);

        for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> {
                 { "reduxOn", 0.0f }, { "vinylOn", 0.0f }, { "erosionOn", 0.0f }, { "autoGain", 0.0f },
                 { "noise", 0.0f }, { "crackle", 0.0f }, { "dust", 0.0f }, { "wow", 0.0f }, { "flutter", 0.0f }, { "wear", 0.0f }, { "age", 0.0f },
                 { "erosionNoise", 0.0f }, { "modulation", 0.0f }, { "depth", 0.0f } })
            set (*lofi, id, value);

        for (const auto& [id, value] : values)
            set (*lofi, id, value);

        lofi->reset();
        return lofi;
    }

    struct Stereo
    {
        std::vector<float> left, right;
    };

    Stereo run (LofiProcessor& lofi, double seconds, const std::function<float (int, int)>& input)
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

            lofi.processBlock (buffer, midi);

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

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int n, int) { return amplitude * (float) std::sin (twoPi * hz * n / rate); };
    }

    std::function<float (int, int)> silence()
    {
        return [] (int, int) { return 0.0f; };
    }

    // Un po' di musica: tre note e un po' di rumore (per l'Auto gain e i punti di partenza)
    float music (int n, int channel)
    {
        const auto t = n / rate;
        const auto noise = (float) (std::sin (n * 12.9898 + channel * 78.233) * 43758.5453);
        return 0.25f * (float) (std::sin (twoPi * 220.0 * t) + 0.6 * std::sin (twoPi * 660.0 * t) + 0.3 * std::sin (twoPi * 3300.0 * t))
             + 0.02f * (noise - std::floor (noise) - 0.5f);
    }

    // Quanto cambia la distanza fra uno zero e l'altro (in percentuale): l'intonazione che ondeggia
    float periodSpread (const std::vector<float>& samples, double from, double to)
    {
        std::vector<double> crossings;

        for (auto i = (size_t) (from * rate); i < std::min (samples.size(), (size_t) (to * rate)); ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                crossings.push_back ((double) i - 1.0 + samples[i - 1] / (samples[i - 1] - samples[i]));

        auto shortest = 1.0e9, longest = 0.0;

        for (size_t i = 1; i < crossings.size(); ++i)
        {
            shortest = std::min (shortest, crossings[i] - crossings[i - 1]);
            longest = std::max (longest, crossings[i] - crossings[i - 1]);
        }

        return crossings.size() < 3 ? 0.0f : (float) ((longest - shortest) / shortest * 100.0);
    }
}

void runLofiTests()
{
    std::cout << "\nLo-fi\n";

    {
        auto created = Effects::create ("lofi");
        check (dynamic_cast<LofiProcessor*> (created.get()) != nullptr && Effects::nameOf ("lofi") == "Lo-fi" && created->getLatencySamples() == 0,
               "Si crea dalla lista degli effetti, senza ritardo");
    }

    {
        // Tutto spento, poi tutto acceso ma Mix a 0: il suono identico
        const auto identical = [] (LofiProcessor& lofi)
        {
            const auto out = run (lofi, 1.0, music);
            auto worst = 0.0f;

            for (size_t i = 0; i < out.left.size(); ++i)
                worst = std::max ({ worst, std::abs (out.left[i] - music ((int) i, 0)), std::abs (out.right[i] - music ((int) i, 1)) });

            return worst;
        };

        auto off = makeLofi();
        auto dry = makeLofi ({ { "reduxOn", 1 }, { "vinylOn", 1 }, { "erosionOn", 1 }, { "noise", 1 }, { "crackle", 1 }, { "depth", 1 }, { "mix", 0 } });
        check (identical (*off) < 1.0e-6f && identical (*dry) < 1.0e-6f, "Motori spenti, o Mix a 0: il suono passa identico");
    }

    {
        // Redux: Crush a 0 è pulito; al massimo i valori stanno sui gradini dei bit e restano fermi per i campioni tenuti
        auto clean = makeLofi ({ { "reduxOn", 1 }, { "bits", 4 }, { "rate", 2000 }, { "crush", 0 } });
        const auto cleanOut = run (*clean, 0.5, sine (440.0, 0.5f));
        auto worst = 0.0f;

        for (size_t i = 0; i < cleanOut.left.size(); ++i)
            worst = std::max (worst, std::abs (cleanOut.left[i] - sine (440.0, 0.5f) ((int) i, 0)));

        check (worst < 1.0e-5f, "Redux con Crush a 0: pulito (differenza " + juce::String (worst) + ")");

        auto stepped = makeLofi ({ { "reduxOn", 1 }, { "bits", 4 }, { "rate", 48000 }, { "crush", 1 }, { "aliasing", 1 } });
        const auto steppedOut = run (*stepped, 0.5, sine (440.0, 0.5f));
        auto offGrid = 0.0f;

        for (auto value : steppedOut.left)
            offGrid = std::max (offGrid, std::abs (value / 0.125f - std::round (value / 0.125f)));

        auto held = makeLofi ({ { "reduxOn", 1 }, { "bits", 16 }, { "rate", 4000 }, { "crush", 1 }, { "aliasing", 1 } });
        const auto heldOut = run (*held, 0.5, sine (300.0, 0.5f));
        auto changes = 0;

        for (size_t i = 12000; i < 24000; ++i)
            if (heldOut.left[i] != heldOut.left[i - 1])
                ++changes;

        check (offGrid < 1.0e-5f && std::abs (changes - 1000) < 30,
               "Redux: 4 bit = 16 gradini, 4000 campioni al secondo (" + juce::String (changes * 4) + " al secondo)");
    }

    {
        // Aliasing: un La a 5 kHz con 8000 campioni si ripiega a 3 kHz; a 0 % i filtri lo tolgono
        const auto foldedWith = [] (float amount)
        {
            auto lofi = makeLofi ({ { "reduxOn", 1 }, { "bits", 16 }, { "rate", 8000 }, { "crush", 1 }, { "aliasing", amount } });
            const auto out = run (*lofi, 1.0, sine (5000.0, 0.5f));
            return levelAt (out.left, 3000.0, 0.3, 0.9);
        };

        const auto raw = foldedWith (1.0f), smooth = foldedWith (0.0f);
        check (raw > -16.0f && smooth < raw - 20.0f, "Aliasing: la frequenza sbagliata a " + juce::String (raw, 1) + " dB, filtrata " + juce::String (smooth, 1) + " dB");
    }

    {
        // Vinyl: il fruscio da solo non tocca il suono; Wow fa ondeggiare l'intonazione
        auto noisy = makeLofi ({ { "vinylOn", 1 }, { "noise", 1 } });
        const auto noisyOut = run (*noisy, 1.0, sine (1000.0, 0.5f));
        const auto tone = levelAt (noisyOut.left, 1000.0, 0.2, 0.9) - juce::Decibels::gainToDecibels (0.5f);
        auto hiss = makeLofi ({ { "vinylOn", 1 }, { "noise", 1 } });
        const auto hissLevel = rmsDb (run (*hiss, 1.0, silence()).left, 0.2, 0.9);
        check (std::abs (tone) < 0.1f && hissLevel > -50.0f && hissLevel < -20.0f,
               "Vinyl Noise: il fruscio c'è (" + juce::String (hissLevel, 1) + " dB) e il suono resta quello (" + juce::String (tone, 2) + " dB)");

        auto steady = makeLofi ({ { "vinylOn", 1 } });
        auto wobbly = makeLofi ({ { "vinylOn", 1 }, { "wow", 1 } });
        const auto still = periodSpread (run (*steady, 4.0, sine (1000.0, 0.5f)).left, 0.5, 3.9);
        const auto moving = periodSpread (run (*wobbly, 4.0, sine (1000.0, 0.5f)).left, 0.5, 3.9);
        check (still < 0.1f && moving > 0.8f, "Wow: l'intonazione ondeggia (" + juce::String (moving, 2) + " %, senza " + juce::String (still, 2) + " %)");
    }

    {
        // Crepitii e polvere: arrivano, la polvere più rara e più forte
        auto crackling = makeLofi ({ { "vinylOn", 1 }, { "crackle", 1 } });
        auto dusty = makeLofi ({ { "vinylOn", 1 }, { "dust", 1 } });
        const auto crackleOut = run (*crackling, 4.0, silence());
        const auto dustOut = run (*dusty, 4.0, silence());
        const auto peakOf = [] (const std::vector<float>& samples)
        {
            auto peak = 0.0f;

            for (auto value : samples)
                peak = std::max (peak, std::abs (value));

            return peak;
        };

        check (crackling->getCrackles() > 200 && crackling->getCrackles() < 450 && dusty->getDust() >= 4 && dusty->getDust() <= 24
                   && peakOf (dustOut.left) > peakOf (crackleOut.left),
               "Crackle e Dust: " + juce::String (crackling->getCrackles()) + " crepitii e " + juce::String (dusty->getDust()) + " colpi di polvere in 4 secondi");
    }

    {
        // Wear si mangia gli alti; Age stringe lo stereo
        const auto highWith = [] (float worn)
        {
            auto lofi = makeLofi ({ { "vinylOn", 1 }, { "wear", worn } });
            return levelAt (run (*lofi, 1.0, sine (10000.0, 0.1f)).left, 10000.0, 0.3, 0.9);
        };

        const auto loss = highWith (0.0f) - highWith (1.0f);
        check (loss > 10.0f, "Wear: gli alti giù di " + juce::String (loss, 1) + " dB");

        auto old = makeLofi ({ { "vinylOn", 1 }, { "age", 1 } });
        const auto out = run (*old, 1.0, [] (int n, int channel) { return (channel == 0 ? 0.3f : -0.3f) * (float) std::sin (twoPi * 1000.0 * n / rate); });
        const auto side = levelAt (out.left, 1000.0, 0.3, 0.9) - juce::Decibels::gainToDecibels (0.3f);
        check (side < -7.0f, "Age: quasi mono (il lato " + juce::String (side, 1) + " dB)");
    }

    {
        // Erosion: il rumore va dove dice Freq; Depth rosicchia (sporco fuori dalla nota)
        const auto bandWith = [] (float hz, double probe)
        {
            auto lofi = makeLofi ({ { "erosionOn", 1 }, { "erosionNoise", 1 }, { "frequency", hz }, { "width", 1.0f } });
            return levelAt (run (*lofi, 1.0, sine (200.0, 0.5f)).left, probe, 0.3, 0.9);
        };

        check (bandWith (4000.0f, 4000.0) > bandWith (4000.0f, 500.0) + 10.0f && bandWith (500.0f, 500.0) > bandWith (500.0f, 4000.0) + 10.0f,
               "Erosion Freq: il rumore sta dove lo metti");

        const auto dirtWith = [] (float amount, int type)
        {
            auto lofi = makeLofi ({ { "erosionOn", 1 }, { "depth", amount }, { "erosionType", (float) type }, { "texture", 0.5f } });
            const auto out = run (*lofi, 1.0, sine (300.0, 0.5f));
            return rmsDb (out.left, 0.3, 0.9) - (levelAt (out.left, 300.0, 0.3, 0.9) - 3.01f);
        };

        auto allTypes = true;

        for (int type = 0; type < LofiProcessor::numTypes; ++type)
            allTypes = allTypes && dirtWith (1.0f, type) > dirtWith (0.0f, type) + 0.02f;

        const auto clean = makeLofi ({ { "erosionOn", 1 }, { "depth", 0.0f } });
        auto worst = 0.0f;
        const auto cleanOut = run (*clean, 0.5, sine (300.0, 0.5f));

        for (size_t i = 0; i < cleanOut.left.size(); ++i)
            worst = std::max (worst, std::abs (cleanOut.left[i] - sine (300.0, 0.5f) ((int) i, 0)));

        check (allTypes && worst < 1.0e-6f, "Erosion Depth: rosicchia con tutti e quattro i tipi; a 0 il suono resta identico");
    }

    {
        // L'ordine conta: il fruscio prima del Redux a 2 bit sparisce (sotto il primo gradino), dopo si sente
        const auto hissWith = [] (int which)
        {
            auto lofi = makeLofi ({ { "reduxOn", 1 }, { "vinylOn", 1 }, { "order", (float) which }, { "bits", 2 }, { "crush", 1 }, { "noise", 0.5f } });
            return rmsDb (run (*lofi, 1.0, silence()).left, 0.2, 0.9);
        };

        const auto reduxFirst = hissWith (0), vinylFirst = hissWith (2);
        check (reduxFirst > -70.0f && vinylFirst < -150.0f,
               "L'ordine: Redux > Vinyl il fruscio resta (" + juce::String (reduxFirst, 0) + " dB), Vinyl > Redux sparisce");
    }

    {
        // Low cut e High cut: la vecchia radio
        auto radio = makeLofi ({ { "lowCut", 400.0f }, { "highCut", 3500.0f } });
        const auto out = run (*radio, 1.0, [] (int n, int) { return 0.2f * (float) (std::sin (twoPi * 100.0 * n / rate) + std::sin (twoPi * 1200.0 * n / rate)
                                                                                     + std::sin (twoPi * 10000.0 * n / rate)); });
        const auto low = levelAt (out.left, 100.0, 0.3, 0.9), middle = levelAt (out.left, 1200.0, 0.3, 0.9), high = levelAt (out.left, 10000.0, 0.3, 0.9);
        check (low < middle - 20.0f && high < middle - 20.0f, "Low cut e High cut: restano i medi");
    }

    {
        // Auto gain: anche distruggendo, il volume resta quello che entra
        const auto levelWith = [] (bool automatic)
        {
            auto lofi = makeLofi ({ { "reduxOn", 1 }, { "erosionOn", 1 }, { "bits", 3 }, { "rate", 4000 }, { "crush", 1 }, { "aliasing", 0 },
                                    { "depth", 1 }, { "lowCut", 500 }, { "highCut", 2000 }, { "output", -6 }, { "autoGain", automatic ? 1.0f : 0.0f } });
            return rmsDb (run (*lofi, 4.0, music).left, 2.0, 4.0) - rmsDb (run (*makeLofi(), 4.0, music).left, 2.0, 4.0);
        };

        const auto with = levelWith (true), without = levelWith (false);
        check (std::abs (with + 6.0f) < 1.0f && std::abs (without + 6.0f) > 2.0f,
               "Auto gain: il volume resta (con Output -6 dB: " + juce::String (with, 1) + " dB; senza Auto gain " + juce::String (without, 1) + " dB)");
    }

    {
        // I punti di partenza: niente esplode
        auto worst = 0.0f;
        auto finite = true;

        for (const auto& point : LofiProcessor::startingPoints())
        {
            auto lofi = makeLofi();
            lofi->applyStartingPoint (point);
            const auto out = run (*lofi, 2.0, music);

            for (auto value : out.left)
            {
                finite = finite && std::isfinite (value);
                worst = std::max (worst, std::abs (value));
            }
        }

        check (LofiProcessor::startingPoints().size() == 10 && finite && worst < 4.0f,
               "10 punti di partenza: niente esplode (picco " + juce::String (worst, 2) + ")");
    }

    {
        // Il brano ricorda tutto
        auto first = makeLofi ({ { "erosionOn", 1 }, { "order", 4 }, { "bits", 6.5f }, { "erosionType", 3 }, { "wow", 0.4f }, { "highCut", 5000.0f } });
        first->applyStartingPoint (LofiProcessor::startingPoints()[3]);
        set (*first, "order", 5);
        juce::MemoryBlock state;
        first->getStateInformation (state);
        LofiProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) get (second, "order") == 5 && get (second, "reduxOn") > 0.5f && std::abs (get (second, "bits") - 11.0f) < 0.05f
                   && second.parameters.state.getProperty ("startingPoint").toString() == "Lo-Fi Piano",
               "Il brano ricorda l'ordine, i motori, i valori e il punto di partenza");
    }
}
