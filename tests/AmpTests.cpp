// Test dell'Amp: dichiara il ritardo del sovracampionamento e l'amp resta allineato; a Gain zero il Clean è pulito,
// più Gain più armoniche ma il volume resta vicino; le valvole storte danno le armoniche pari; Bass sposta i bassi;
// la cassa taglia gli acuti, il microfono al centro è più brillante che sul bordo, vicino ha più bassi; Power "si
// siede"; Mix a 0 è il suono pulito in ritardo; tutti i punti di partenza a un volume vicino; il brano ricorda.

#include "../src/effects/Effects.h"
#include "../src/effects/AmpProcessor.h"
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

    float get (AmpProcessor& amp, const juce::String& id) { return amp.parameters.getRawParameterValue (id)->load(); }

    std::unique_ptr<AmpProcessor> makeAmp (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto amp = std::make_unique<AmpProcessor>();

        for (const auto& [id, value] : values)
            set (*amp, id, value);

        amp->prepareToPlay (rate, blockSize);
        return amp;
    }

    std::vector<float> run (AmpProcessor& amp, double seconds, const std::function<float (int)>& input)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> out;

        for (int start = 0; start < (int) (seconds * rate); start += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
                for (int channel = 0; channel < 2; ++channel)
                    buffer.setSample (channel, i, input (start + i));

            amp.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
                out.push_back (buffer.getSample (0, i));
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

    float levelAt (const std::vector<float>& samples, double hz, double from, double to)
    {
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));
        const auto w = twoPi * hz / rate;
        double re = 0.0, im = 0.0;

        for (auto i = a; i < b; ++i)
        {
            const auto shape = 0.5 - 0.5 * std::cos (twoPi * (double) (i - a) / (double) (b - a));
            re += shape * samples[i] * std::cos (w * (double) i);
            im -= shape * samples[i] * std::sin (w * (double) i);
        }

        return (float) (20.0 * std::log10 (std::max (1.0e-12, 4.0 * std::sqrt (re * re + im * im) / (double) (b - a))));
    }

    // L'energia in una fascia (somma su punti distanti 25 Hz)
    float bandDb (const std::vector<float>& samples, double low, double high)
    {
        auto total = 0.0;

        for (auto hz = low; hz <= high; hz += 25.0)
            total += std::pow (10.0, levelAt (samples, hz, 0.5, 1.5) / 10.0);

        return (float) (10.0 * std::log10 (total + 1.0e-20));
    }

    // Un rumore bianco (sempre lo stesso)
    float noiseAt (int n)
    {
        static const std::vector<float> table = []
        {
            std::vector<float> values;
            juce::Random random (4321);

            for (int i = 0; i < (int) rate * 4; ++i)
                values.push_back (random.nextFloat() * 2.0f - 1.0f);

            return values;
        }();

        return table[(size_t) n % table.size()];
    }

    std::function<float (int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int n) { return amplitude * (float) std::sin (twoPi * hz * n / rate); };
    }

    float peakOf (const std::vector<float>& samples)
    {
        auto peak = 0.0f;

        for (auto x : samples)
            peak = std::isfinite (x) ? std::max (peak, std::abs (x)) : 1000.0f;

        return peak;
    }
}

void runAmpTests()
{
    std::cout << "\nAmp\n";

    {
        auto created = Effects::create ("amp");
        auto amp = makeAmp();
        check (dynamic_cast<AmpProcessor*> (created.get()) != nullptr && Effects::nameOf ("amp") == "Amp" && amp->getLatencySamples() > 0
                   && amp->getLatencySamples() < 64,
               "Si crea; dichiara il ritardo del sovracampionamento (" + juce::String (amp->getLatencySamples()) + " campioni)");
    }

    {
        // L'amp è allineato al ritardo dichiarato: un colpo esce proprio lì
        auto amp = makeAmp ({ { "model", 0 }, { "gain", 0.0f }, { "cabinetOn", 0.0f }, { "power", 0.0f } });
        const auto out = run (*amp, 0.1, [] (int n) { return n == 100 ? 0.05f : 0.0f; });
        auto where = 0;

        for (int n = 0; n < (int) out.size(); ++n)
            if (std::abs (out[(size_t) n]) > std::abs (out[(size_t) where]))
                where = n;

        check (std::abs (where - 100 - amp->getLatencySamples()) <= 2, "Il colpo esce dopo il ritardo dichiarato (" + juce::String (where - 100) + " campioni)");
    }

    {
        // Clean a Gain 0, piano: pulito e allo stesso volume
        auto amp = makeAmp ({ { "model", 0 }, { "gain", 0.0f }, { "cabinetOn", 0.0f }, { "power", 0.0f } });
        const auto out = run (*amp, 1.0, sine (1000.0, 0.05f));
        const auto fundamental = levelAt (out, 1000.0, 0.3, 1.0), third = levelAt (out, 3000.0, 0.3, 1.0);
        const auto change = fundamental - juce::Decibels::gainToDecibels (0.05f);
        check (fundamental - third > 40.0f && std::abs (change) < 4.0f,
               "Clean a Gain 0: pulito (terza armonica " + juce::String (third - fundamental, 1) + " dB), volume " + juce::String (change, 1) + " dB");
    }

    {
        // Più Gain: molte più armoniche, ma il volume resta vicino
        const auto measure = [] (float amount)
        {
            auto amp = makeAmp ({ { "model", 3 }, { "gain", amount }, { "cabinetOn", 0.0f } });
            const auto out = run (*amp, 1.0, sine (500.0, 0.1f));
            const auto harmonics = 10.0f * std::log10 (std::pow (10.0f, levelAt (out, 1500.0, 0.3, 1.0) / 10.0f) + std::pow (10.0f, levelAt (out, 2500.0, 0.3, 1.0) / 10.0f));
            return std::pair<float, float> { harmonics - levelAt (out, 500.0, 0.3, 1.0), rmsDb (out, 0.3, 1.0) };
        };

        const auto [cleanDirt, cleanLevel] = measure (0.0f);
        const auto [dirtyDirt, dirtyLevel] = measure (1.0f);
        check (dirtyDirt - cleanDirt > 20.0f && std::abs (dirtyLevel - cleanLevel) < 6.0f,
               "Rock: Gain al massimo, " + juce::String (dirtyDirt - cleanDirt, 1) + " dB di armoniche in più, il volume cambia di "
                   + juce::String (dirtyLevel - cleanLevel, 1) + " dB");
    }

    {
        // Le valvole storte: le armoniche pari (il calore)
        auto amp = makeAmp ({ { "model", 2 }, { "gain", 0.6f }, { "cabinetOn", 0.0f } });
        const auto out = run (*amp, 1.0, sine (400.0, 0.1f));
        const auto second = levelAt (out, 800.0, 0.3, 1.0) - levelAt (out, 400.0, 0.3, 1.0);
        check (second > -40.0f, "Blues: c'è la seconda armonica (" + juce::String (second, 1) + " dB)");
    }

    {
        // Bass: i bassi su e giù
        const auto low = [] (float amount)
        {
            auto amp = makeAmp ({ { "model", 0 }, { "gain", 0.0f }, { "cabinetOn", 0.0f }, { "bass", amount } });
            return levelAt (run (*amp, 1.0, sine (90.0, 0.05f)), 90.0, 0.3, 1.0);
        };

        const auto difference = low (1.0f) - low (0.0f);
        check (difference > 10.0f, "Bass: da 0 a 10 i bassi salgono di " + juce::String (difference, 1) + " dB");
    }

    {
        // La cassa taglia gli acuti (sopra 8 kHz) e i bassissimi
        const auto bands = [] (bool cabinet)
        {
            auto amp = makeAmp ({ { "model", 0 }, { "gain", 0.0f }, { "cabinetOn", cabinet ? 1.0f : 0.0f }, { "cabinet", 3 } });
            const auto out = run (*amp, 1.5, [] (int n) { return 0.1f * noiseAt (n); });
            return std::pair<float, float> { bandDb (out, 8000.0, 12000.0), bandDb (out, 25.0, 40.0) };
        };

        const auto [highWith, lowWith] = bands (true);
        const auto [highWithout, lowWithout] = bands (false);
        check (highWithout - highWith > 20.0f && lowWithout - lowWith > 6.0f,
               "Cabinet 4x12: sopra 8 kHz " + juce::String (highWithout - highWith, 1) + " dB in meno, sotto 40 Hz " + juce::String (lowWithout - lowWith, 1) + " dB in meno");
    }

    {
        // Il microfono: al centro più brillante che sul bordo; vicino più bassi che lontano
        const auto bands = [] (float where, float away)
        {
            auto amp = makeAmp ({ { "model", 0 }, { "gain", 0.0f }, { "cabinet", 2 }, { "position", where }, { "distance", away } });
            const auto out = run (*amp, 1.5, [] (int n) { return 0.1f * noiseAt (n); });
            return std::pair<float, float> { bandDb (out, 2500.0, 5000.0), bandDb (out, 100.0, 200.0) };
        };

        const auto centre = bands (0.0f, 0.0f).first, edge = bands (1.0f, 0.0f).first;
        const auto close = bands (0.3f, 0.0f).second, far = bands (0.3f, 1.0f).second;
        check (centre - edge > 6.0f && close - far > 3.0f,
               "Il microfono: al centro " + juce::String (centre - edge, 1) + " dB più acuti che sul bordo, vicino " + juce::String (close - far, 1) + " dB più bassi");
    }

    {
        // Power: forte, il finale "si siede"
        auto amp = makeAmp ({ { "model", 3 }, { "power", 1.0f } });
        run (*amp, 0.3, sine (200.0, 0.5f));
        check (amp->getSag() > 0.1f, "Power al massimo: il finale si siede (" + juce::String (amp->getSag(), 2) + ")");
    }

    {
        // Mix 0: il suono pulito, solo in ritardo
        auto amp = makeAmp ({ { "mix", 0.0f } });
        const auto out = run (*amp, 0.3, [] (int n) { return 0.3f * noiseAt (n); });
        const auto delay = amp->getLatencySamples();
        auto worst = 0.0f;

        for (int n = delay; n < (int) out.size(); ++n)
            worst = std::max (worst, std::abs (out[(size_t) n] - 0.3f * noiseAt (n - delay)));

        check (worst < 1.0e-6f, "Mix 0: il suono pulito, allineato al ritardo");
    }

    {
        // Tutti i punti di partenza: un suono a -20 dB esce vicino, niente esplosioni
        auto lowest = 100.0f, highest = -100.0f, peak = 0.0f;
        juce::String quiet, loud;

        for (const auto& point : AmpProcessor::startingPoints())
        {
            AmpProcessor amp;
            amp.applyStartingPoint (point);
            amp.prepareToPlay (rate, blockSize);
            const auto out = run (amp, 1.5, [] (int n) { return 0.1f * std::sqrt (3.0f) * noiseAt (n); });
            const auto change = rmsDb (out, 0.3, 1.5) + 20.0f;
            peak = std::max (peak, peakOf (out));

            if (change < lowest) { lowest = change; quiet = point.name; }
            if (change > highest) { highest = change; loud = point.name; }
        }

        check (lowest > -10.0f && highest < 8.0f && peak < 2.0f,
               "I " + juce::String ((int) AmpProcessor::startingPoints().size()) + " punti di partenza: da " + juce::String (lowest, 1) + " dB (" + quiet + ") a "
                   + juce::String (highest, 1) + " dB (" + loud + "), picco " + juce::String (peak, 2));
    }

    {
        auto first = makeAmp ({ { "model", 5 }, { "gain", 0.8f }, { "cabinet", 1 }, { "mic", 2 }, { "position", 0.7f } });
        juce::MemoryBlock state;
        first->getStateInformation (state);
        AmpProcessor second;
        second.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) get (second, "model") == 5 && (int) get (second, "cabinet") == 1 && (int) get (second, "mic") == 2
                   && std::abs (get (second, "gain") - 0.8f) < 0.001f && std::abs (get (second, "position") - 0.7f) < 0.001f,
               "Il brano ricorda l'amp, la cassa, il microfono e dove sta");
    }
}
