// Test dell'Auto Filter: i quattro tipi tagliano dove devono, le pendenze più ripide tagliano di più, la risonanza
// alza il picco, la curva sullo schermo è quella che si sente; l'LFO va a tempo (e segue la battuta del brano),
// Spread separa sinistra e destra, l'Envelope apre con il volume (anche di un altro canale), il Rhythm segue i passi;
// Movement range tiene il movimento tra From e To; Mix 0 lascia il suono identico; Auto gain tiene il volume; niente
// esplode; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/AutoFilterProcessor.h"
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

    // Il brano che suona: tempo e posizione (in battiti) li decide il test
    struct SongHead final : public juce::AudioPlayHead
    {
        double bpm = 120.0, ppq = 0.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setPpqPosition (ppq);
            info.setIsPlaying (true);
            return info;
        }
    };

    // Un filtro fermo (niente movimento, niente Auto gain): ogni test accende quello che gli serve
    std::unique_ptr<AutoFilterProcessor> makeFilter (int type, float cutoff, int slope = 1)
    {
        auto filter = std::make_unique<AutoFilterProcessor>();
        filter->prepareToPlay (rate, blockSize);
        set (*filter, "type", (float) type);
        set (*filter, "cutoff", cutoff);
        set (*filter, "slope", (float) slope);
        set (*filter, "resonance", 0.0f);
        set (*filter, "lfoOn", 0.0f);
        set (*filter, "autoGain", 0.0f);
        filter->reset();
        return filter;
    }

    void run (AutoFilterProcessor& filter, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
              std::vector<float>* outRight = nullptr, SongHead* head = nullptr, const std::function<float (int)>& sidechain = {})
    {
        juce::AudioBuffer<float> buffer (sidechain ? 4 : 2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        const auto startPpq = head != nullptr ? head->ppq : 0.0;
        outLeft.clear();

        if (outRight != nullptr)
            outRight->clear();

        for (int start = 0; start < total; start += blockSize)
        {
            if (head != nullptr)
                head->ppq = startPpq + start / rate * head->bpm / 60.0;

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                {
                    buffer.setSample (channel, i, input (start + i, channel));

                    if (sidechain)
                        buffer.setSample (channel + 2, i, sidechain (start + i));
                }

            filter.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                outLeft.push_back (buffer.getSample (0, i));

                if (outRight != nullptr)
                    outRight->push_back (buffer.getSample (1, i));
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

    // Quanto passa un seno a quella frequenza (dB), a filtro fermo
    float passes (AutoFilterProcessor& filter, double hz)
    {
        std::vector<float> out;
        filter.reset();
        run (filter, 0.5, sine (hz, 0.1f), out);
        return rmsDb (out, 0.3, 0.5) - 20.0f * std::log10 (0.1f / std::sqrt (2.0f));
    }

    juce::String db (float value) { return juce::String (value, 1) + " dB"; }
}

void runAutoFilterTests()
{
    std::cout << "\nAuto Filter\n";
    std::vector<float> out, right;
    using Type = AutoFilterProcessor::Type;

    {
        auto low = makeFilter (0, 1000.0f);
        const auto under = passes (*low, 100.0), over = passes (*low, 8000.0);
        check (std::abs (under) < 1.0f && over < -60.0f, "Low pass 24 dB a 1 kHz: 100 Hz passa (" + db (under) + "), 8 kHz no (" + db (over) + ")");

        auto high = makeFilter (1, 1000.0f);
        const auto lows = passes (*high, 100.0), highs = passes (*high, 10000.0);
        check (lows < -60.0f && std::abs (highs) < 1.0f, "High pass: 100 Hz via (" + db (lows) + "), 10 kHz passa (" + db (highs) + ")");

        auto band = makeFilter (2, 1000.0f);
        const auto centre = passes (*band, 1000.0), away = passes (*band, 4000.0);
        check (std::abs (centre) < 1.5f && away < -10.0f, "Band pass: al centro passa (" + db (centre) + "), due ottave sopra no (" + db (away) + ")");

        auto notch = makeFilter (3, 1000.0f);
        const auto hole = passes (*notch, 1000.0), aside = passes (*notch, 100.0);
        check (hole < -20.0f && std::abs (aside) < 1.0f, "Notch: al centro il buco (" + db (hole) + "), lontano passa (" + db (aside) + ")");
    }

    {
        auto gentle = makeFilter (0, 1000.0f, 0), steep = makeFilter (0, 1000.0f, 3);
        const auto a = passes (*gentle, 4000.0), b = passes (*steep, 4000.0);
        check (b < a - 40.0f, "48 dB taglia molto più di 12 dB, due ottave sopra (" + db (a) + " / " + db (b) + ")");
    }

    {
        auto flat = makeFilter (0, 1000.0f), peaked = makeFilter (0, 1000.0f);
        set (*peaked, "resonance", 0.8f);
        const auto a = passes (*flat, 1000.0), b = passes (*peaked, 1000.0);
        check (b > a + 6.0f, "Resonance: il picco al taglio sale (" + db (a) + " -> " + db (b) + ")");
    }

    {
        // La curva dello schermo è quella che si sente
        auto filter = makeFilter (0, 1000.0f);
        set (*filter, "resonance", 0.5f);
        auto worst = 0.0f;

        for (auto hz : { 300.0, 1000.0, 2000.0 })
            worst = std::max (worst, std::abs (passes (*filter, hz) - AutoFilterProcessor::magnitudeDb (Type::lowPass, 1, 0.5f, 1000.0, hz)));

        check (worst < 1.5f, "La curva sullo schermo è quella che si sente (al massimo " + db (worst) + " di differenza)");
    }

    {
        // LFO Square 1/4 a 120 BPM: mezzo battito aperto (4 kHz), mezzo chiuso (250 Hz); un seno a 2 kHz
        auto filter = makeFilter (0, 1000.0f);
        set (*filter, "lfoOn", 1.0f);
        set (*filter, "lfoShape", 4.0f);
        set (*filter, "lfoNote", 8.0f);
        set (*filter, "lfoAmount", 0.5f);
        filter->reset();
        run (*filter, 1.0, sine (2000.0, 0.1f), out);
        const auto open = rmsDb (out, 0.05, 0.2), closed = rmsDb (out, 0.3, 0.45), again = rmsDb (out, 0.55, 0.7);
        check (open > closed + 30.0f && again > closed + 30.0f, "LFO 1/4 a 120 BPM: si apre e si chiude ogni mezzo battito (" + db (open - closed) + ")");

        // A brano che suona segue la battuta: a metà del battito parte chiuso; a 60 BPM un giro dura un secondo
        SongHead head;
        head.bpm = 60.0;
        head.ppq = 0.5;
        filter->setPlayHead (&head);
        filter->reset();
        run (*filter, 1.0, sine (2000.0, 0.1f), out, nullptr, &head);
        filter->setPlayHead (nullptr);
        const auto first = rmsDb (out, 0.05, 0.4), second = rmsDb (out, 0.55, 0.9);
        check (second > first + 30.0f, "LFO a tempo col brano: segue la battuta (a metà battito parte chiuso, " + db (second - first) + ")");
    }

    {
        auto filter = makeFilter (0, 1000.0f);
        set (*filter, "lfoOn", 1.0f);
        set (*filter, "lfoShape", 4.0f);
        set (*filter, "lfoAmount", 0.5f);
        set (*filter, "lfoSpread", 180.0f);
        filter->reset();
        run (*filter, 0.25, sine (2000.0, 0.1f), out, &right);
        const auto l = rmsDb (out, 0.05, 0.2), r = rmsDb (right, 0.05, 0.2);
        check (l > r + 30.0f, "Spread 180: quando la sinistra è aperta la destra è chiusa (" + db (l - r) + ")");
    }

    {
        // Envelope: suonando forte il filtro si apre
        const auto gain = [&] (float amplitude)
        {
            auto filter = makeFilter (0, 200.0f);
            set (*filter, "envOn", 1.0f);
            set (*filter, "envAmount", 1.0f);
            filter->reset();
            run (*filter, 0.5, sine (2000.0, amplitude), out);
            return rmsDb (out, 0.3, 0.5) - 20.0f * std::log10 (amplitude / std::sqrt (2.0f));
        };

        const auto quiet = gain (0.01f), loud = gain (0.7f);
        check (loud > quiet + 20.0f, "Envelope: suonando forte il filtro si apre (" + db (quiet) + " -> " + db (loud) + ")");

        // ...e ascoltando un altro canale: il suono resta piano, ma la "cassa" del sidechain apre
        auto filter = makeFilter (0, 200.0f);
        set (*filter, "envOn", 1.0f);
        set (*filter, "envAmount", 1.0f);
        check (filter->request().kind == Sidechain::Kind::none, "Envelope su questa traccia: non chiede altri canali");
        filter->setEnvelopeSource (Sidechain::Kind::track, 3);
        check (filter->request().kind == Sidechain::Kind::track && filter->request().index == 3, "Envelope da un altro canale: lo chiede al motore");
        filter->reset();
        run (*filter, 0.5, sine (2000.0, 0.01f), out, nullptr, nullptr, [] (int sample) { return 0.7f * (float) std::sin (sample * 0.05); });
        const auto opened = rmsDb (out, 0.3, 0.5) - 20.0f * std::log10 (0.01f / std::sqrt (2.0f));
        check (opened > quiet + 20.0f, "Envelope dal sidechain: l'altro canale apre il filtro (" + db (opened) + ")");
        set (*filter, "envOn", 0.0f);
        check (filter->request().kind == Sidechain::Kind::none, "Envelope spento: non chiede niente");
    }

    {
        // Rhythm: passi alti e bassi alternati, 1/16 a 120 BPM (un passo dura 0.125 s)
        auto filter = makeFilter (0, 4000.0f);
        set (*filter, "rhythmOn", 1.0f);
        set (*filter, "rhythmNote", 2.0f);
        set (*filter, "rhythmAmount", 1.0f);
        set (*filter, "rhythmGlide", 0.0f);

        for (int i = 0; i < AutoFilterProcessor::numSteps; ++i)
            set (*filter, "step" + juce::String (i + 1), i % 2 == 0 ? 1.0f : 0.0f);

        filter->reset();
        run (*filter, 0.5, sine (2000.0, 0.1f), out);
        const auto tall = rmsDb (out, 0.02, 0.11), low = rmsDb (out, 0.145, 0.235), tallAgain = rmsDb (out, 0.27, 0.36);
        check (tall > low + 30.0f && tallAgain > low + 30.0f, "Rhythm: il filtro segue i passi, a tempo (" + db (tall - low) + ")");
    }

    {
        auto filter = makeFilter (0, 1000.0f);
        set (*filter, "lfoOn", 1.0f);
        set (*filter, "lfoShape", 4.0f);
        set (*filter, "lfoAmount", 1.0f);
        set (*filter, "rangeFrom", 500.0f);
        set (*filter, "rangeTo", 2000.0f);
        filter->reset();
        run (*filter, 2.0, sine (300.0, 0.1f), out);
        auto lowest = 1.0e9f, highest = 0.0f;

        for (int i = 0; i < AutoFilterProcessor::movementSize; ++i)
        {
            lowest = std::min (lowest, filter->getMovement (i));
            highest = std::max (highest, filter->getMovement (i));
        }

        check (lowest > 495.0f && highest < 2010.0f && highest > 1900.0f && lowest < 520.0f,
               "Movement range: il movimento resta tra From e To (" + juce::String (juce::roundToInt (lowest)) + " - " + juce::String (juce::roundToInt (highest)) + " Hz)");
    }

    {
        auto filter = makeFilter (0, 3000.0f);
        set (*filter, "lfoOn", 1.0f);
        set (*filter, "mix", 0.0f);
        filter->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
        run (*filter, 0.2, input, out);
        auto same = true;

        for (size_t i = 0; i < out.size(); ++i)
            same = same && juce::exactlyEqual (out[i], input ((int) i, 0));

        check (same, "Mix 0 %: il suono passa identico (nessun ritardo)");
    }

    {
        const auto level = [&] (bool automatic)
        {
            auto filter = makeFilter (0, 2000.0f);
            set (*filter, "drive", 18.0f);
            set (*filter, "autoGain", automatic ? 1.0f : 0.0f);
            filter->reset();
            run (*filter, 8.0, sine (100.0, 0.02f), out);
            return rmsDb (out, 7.0, 8.0);
        };

        const auto in = 20.0f * std::log10 (0.02f / std::sqrt (2.0f));
        const auto compensated = level (true), raw = level (false);
        check (std::abs (compensated - in) < 1.5f && raw > in + 6.0f, "Auto gain: con il Drive il volume resta quello (" + db (compensated - in)
                                                                          + "; senza: +" + db (raw - in) + ")");
    }

    {
        auto healthy = true;
        auto loudest = 0.0f;

        for (int which = 0; which < AutoFilterProcessor::numTypes; ++which)
            for (int warm = 0; warm < 2; ++warm)
            {
                auto filter = makeFilter (which, 800.0f, 3);
                set (*filter, "resonance", 1.0f);
                set (*filter, "character", (float) warm);
                set (*filter, "drive", 24.0f);
                set (*filter, "lfoOn", 1.0f);
                set (*filter, "lfoShape", 5.0f);
                set (*filter, "lfoNote", 16.0f);
                set (*filter, "lfoAmount", 1.0f);
                set (*filter, "envOn", 1.0f);
                set (*filter, "envAmount", 1.0f);
                set (*filter, "autoGain", 1.0f);
                filter->reset();
                juce::Random random (which * 2 + warm);
                run (*filter, 1.0, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, out);

                for (auto value : out)
                {
                    healthy = healthy && std::isfinite (value);
                    loudest = std::max (loudest, std::abs (value));
                }
            }

        check (healthy && loudest < 8.0f, "Tutto al massimo, ogni tipo, Clean e Warm: niente esplode (picco " + juce::String (loudest, 2) + ")");
    }

    {
        auto filter = makeFilter (2, 700.0f, 2);
        set (*filter, "rhythmOn", 1.0f);
        set (*filter, "step5", 0.25f);
        set (*filter, "lfoShape", 3.0f);
        filter->setEnvelopeSource (Sidechain::Kind::group, 1);
        juce::MemoryBlock state;
        filter->getStateInformation (state);
        AutoFilterProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        const auto value = [&] (const char* id) { return again.parameters.getRawParameterValue (id)->load(); };
        const auto [kind, index] = again.getEnvelopeSource();
        check ((int) value ("type") == 2 && std::abs (value ("cutoff") - 700.0f) < 1.0f && (int) value ("slope") == 2 && value ("rhythmOn") > 0.5f
                   && std::abs (value ("step5") - 0.25f) < 0.01f && (int) value ("lfoShape") == 3 && kind == Sidechain::Kind::group && index == 1,
               "Il brano ricorda il filtro, i passi e il canale dell'Envelope");
    }

    check (Effects::create ("autoFilter") != nullptr && Effects::nameOf ("autoFilter") == "Auto Filter", "L'Auto Filter è nel menu degli effetti");
}
