// Test del Gate: con Mix 0 il suono passa identico; il suono forte passa uguale e quello debole scende di Range;
// Hysteresis tiene aperto sulle code, Hold aspetta, Release chiude nel suo tempo (Soft parte più piano di Hard),
// Attack apre nel suo tempo; Lookahead non perde l'attacco e dichiara il ritardo; Expand abbassa col Ratio (fino a
// Range), Duck fa il contrario; il filtro del key, il key da un altro canale e Listen; Rhythm apre solo sui passi
// accesi; la curva; niente esplode; i punti di partenza; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/GateProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    using Signal = std::function<float (int, int)>;

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    float get (GateProcessor& gate, const char* id) { return gate.parameters.getRawParameterValue (id)->load(); }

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

    // Un gate pronto, con i tempi corti e Hard (i test misurano senza aspettare)
    std::unique_ptr<GateProcessor> make (std::initializer_list<std::pair<const char*, float>> values = {})
    {
        auto gate = std::make_unique<GateProcessor>();

        for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> { { "character", 1 }, { "attack", 0.1f }, { "hold", 0 }, { "release", 5 } })
            set (*gate, id, value);

        for (const auto& [id, value] : values)
            set (*gate, id, value);

        gate->prepareToPlay (rate, blockSize);
        return gate;
    }

    // key: se c'è, arriva nei canali 2 e 3 (come il sidechain dal motore)
    void run (GateProcessor& gate, double seconds, const Signal& input, std::vector<float>& outLeft, std::vector<float>& outRight,
              const Signal& key = nullptr, SongHead* head = nullptr)
    {
        juce::AudioBuffer<float> buffer (key != nullptr ? 4 : 2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        const auto startPpq = head != nullptr ? head->ppq : 0.0;
        gate.setPlayHead (head);
        outLeft.clear();
        outRight.clear();

        for (int start = 0; start < total; start += blockSize)
        {
            if (head != nullptr)
                head->ppq = startPpq + start / rate * head->bpm / 60.0;

            for (int i = 0; i < blockSize; ++i)
                for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                    buffer.setSample (channel, i, channel < 2 ? input (start + i, channel) : key (start + i, channel - 2));

            gate.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                outLeft.push_back (buffer.getSample (0, i));
                outRight.push_back (buffer.getSample (1, i));
            }
        }

        gate.setPlayHead (nullptr);
    }

    float rmsDb (const std::vector<float>& samples, double from, double to)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * rate), b = std::min (samples.size(), (size_t) (to * rate));

        for (auto i = a; i < b; ++i)
            sum += samples[i] * samples[i];

        return (float) (10.0 * std::log10 (std::max (1.0e-20, sum / (double) std::max<size_t> (1, b - a))));
    }

    float amplitude (float db) { return juce::Decibels::decibelsToGain (db); }

    Signal sine (double hz, float db)
    {
        return [hz, level = amplitude (db)] (int sample, int) { return level * (float) std::sin (twoPi * hz * sample / rate); };
    }

    // Un suono a un livello fino a "until" secondi, poi a un altro
    Signal twoLevels (double hz, float firstDb, double until, float secondDb)
    {
        return [hz, first = amplitude (firstDb), second = amplitude (secondDb), until] (int sample, int)
        {
            return (sample < until * rate ? first : second) * (float) std::sin (twoPi * hz * sample / rate);
        };
    }

    // Quanto il gate ha cambiato il suono (dB) fra from e to: l'uscita meno l'entrata
    float changeDb (const std::vector<float>& out, const Signal& input, double from, double to)
    {
        std::vector<float> in;

        for (int i = 0; i < (int) out.size(); ++i)
            in.push_back (input (i, 0));

        return rmsDb (out, from, to) - rmsDb (in, from, to);
    }

    juce::String db (float value) { return juce::String (value, 1) + " dB"; }
}

void runGateTests()
{
    std::cout << "\nGate\n";
    std::vector<float> left, right;

    {
        auto gate = make ({ { "mix", 0 }, { "keyLow", 200 } });
        const auto input = [] (int sample, int channel) { return 0.01f * (float) std::sin (sample * 0.37 + channel); };
        run (*gate, 0.3, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

        check (same, "Mix 0 %: il suono passa identico (anche col gate chiuso)");
    }

    {
        auto gate = make ({ { "threshold", -40 } });
        const auto input = sine (220.0, -6.0f);
        run (*gate, 0.3, input, left, right);
        auto largest = 0.0f;

        for (size_t i = (size_t) (0.05 * rate); i < left.size(); ++i)
            largest = std::max (largest, std::abs (left[i] - input ((int) i, 0)));

        check (largest < 1.0e-5f, "Sopra la soglia il suono passa uguale (differenza " + juce::String (largest, 7) + ")");
    }

    {
        auto gate = make ({ { "threshold", -40 }, { "range", -40 } });
        const auto input = sine (220.0, -60.0f);
        run (*gate, 0.4, input, left, right);
        const auto change = changeDb (left, input, 0.1, 0.4);
        check (std::abs (change + 40.0f) < 1.0f, "Sotto la soglia scende di Range: " + db (change) + " (atteso -40)");
    }

    {
        // Un colpo forte, poi la coda a -43 dB: con Hysteresis 6 (chiude a -46) resta aperto, senza si chiude
        const auto input = twoLevels (200.0, -10.0f, 0.2, -43.0f);
        auto with = make ({ { "threshold", -40 }, { "hysteresis", 6 } });
        run (*with, 0.6, input, left, right);
        const auto open = changeDb (left, input, 0.3, 0.6);
        auto without = make ({ { "threshold", -40 }, { "hysteresis", 0 } });
        run (*without, 0.6, input, left, right);
        const auto closed = changeDb (left, input, 0.3, 0.6);
        check (std::abs (open) < 0.5f && closed < -40.0f,
               "Hysteresis: la coda sotto la soglia resta aperta (" + db (open) + "), senza Hysteresis si chiude (" + db (closed) + ")");
    }

    {
        // Dopo il colpo il suono scende a -55 dB: Hold 100 ms lo tiene aperto, poi si chiude
        const auto input = twoLevels (200.0, -10.0f, 0.2, -55.0f);
        auto gate = make ({ { "threshold", -40 }, { "range", -60 }, { "hold", 100 }, { "release", 10 } });
        run (*gate, 0.6, input, left, right);
        const auto holding = changeDb (left, input, 0.24, 0.29);
        const auto closed = changeDb (left, input, 0.40, 0.55);
        check (std::abs (holding) < 0.5f && std::abs (closed + 60.0f) < 2.0f,
               "Hold: dopo il colpo resta aperto (" + db (holding) + "), poi si chiude (" + db (closed) + ")");
    }

    {
        // Release 200 ms: a metà strada è ancora in viaggio, alla fine è chiuso; Soft parte più piano di Hard
        const auto input = twoLevels (200.0, -10.0f, 0.2, -50.0f);
        auto hard = make ({ { "threshold", -40 }, { "range", -60 }, { "release", 200 } });
        run (*hard, 0.8, input, left, right);
        const auto hardEarly = changeDb (left, input, 0.26, 0.27);
        const auto hardMiddle = changeDb (left, input, 0.31, 0.33);
        const auto hardEnd = changeDb (left, input, 0.5, 0.8);
        auto soft = make ({ { "threshold", -40 }, { "range", -60 }, { "release", 200 }, { "character", 0 } });
        run (*soft, 0.8, input, left, right);
        const auto softEarly = changeDb (left, input, 0.26, 0.27);
        check (hardMiddle < -10.0f && hardMiddle > -50.0f && std::abs (hardEnd + 60.0f) < 2.0f,
               "Release 200 ms: a metà " + db (hardMiddle) + ", alla fine " + db (hardEnd));
        check (softEarly > hardEarly + 2.0f, "Soft chiude con la curva morbida: all'inizio " + db (softEarly) + " contro " + db (hardEarly) + " di Hard");
    }

    {
        // Attack 10 ms (Hard: dritto in ampiezza): a metà il suono è circa a metà, dopo è pieno
        const auto input = twoLevels (1000.0, -80.0f, 0.2, -6.0f);
        auto gate = make ({ { "threshold", -40 }, { "range", -80 }, { "attack", 10 } });
        run (*gate, 0.4, input, left, right);
        const auto middle = changeDb (left, input, 0.2045, 0.2055);
        const auto after = changeDb (left, input, 0.215, 0.3);
        check (middle > -9.0f && middle < -3.0f && std::abs (after) < 0.1f, "Attack 10 ms: a metà " + db (middle) + ", dopo " + db (after));
    }

    {
        // Lookahead 2 ms: l'attacco del colpo esce intero (il gate è già aperto), e il ritardo è dichiarato
        const auto input = [] (int sample, int) { return sample < (int) (0.1 * rate) ? 0.0f : 0.5f * (float) std::sin (twoPi * 3000.0 * sample / rate); };
        auto gate = make ({ { "threshold", -40 }, { "range", -80 }, { "attack", 1 }, { "lookahead", 3 } });
        run (*gate, 0.2, input, left, right);
        const auto latency = gate->getLatencySamples();
        auto largest = 0.0f;

        for (int i = (int) (0.1 * rate); i < (int) (0.103 * rate); ++i)
            largest = std::max (largest, std::abs (left[(size_t) (i + latency)] - input (i, 0)));

        auto plain = make ({ { "threshold", -40 }, { "range", -80 }, { "attack", 1 } });
        run (*plain, 0.2, input, left, right);
        const auto lost = changeDb (left, input, 0.1, 0.1005);
        check (latency == 96, "Lookahead 2 ms: ritardo dichiarato " + juce::String (latency) + " campioni (attesi 96)");
        check (largest < 1.0e-3f && lost < -6.0f,
               "Lookahead: l'attacco esce intero (differenza " + juce::String (largest, 5) + "), senza si perde (" + db (lost) + ")");
        set (*gate, "lookahead", 0);
        run (*gate, 0.02, input, left, right);
        check (gate->getLatencySamples() == 0, "Lookahead Off: nessun ritardo");
    }

    {
        // Expand: 10 dB sotto la soglia con 1:2 scende di altri 10 dB; Range ferma la discesa
        const auto input = sine (200.0, -50.0f);
        auto gate = make ({ { "mode", 1 }, { "threshold", -40 }, { "ratio", 2 }, { "range", -80 }, { "release", 20 } });
        run (*gate, 0.5, input, left, right);
        const auto two = changeDb (left, input, 0.3, 0.5);
        auto limited = make ({ { "mode", 1 }, { "threshold", -40 }, { "ratio", 4 }, { "range", -20 }, { "release", 20 } });
        run (*limited, 0.5, input, left, right);
        const auto stopped = changeDb (left, input, 0.3, 0.5);
        auto above = make ({ { "mode", 1 }, { "threshold", -40 }, { "ratio", 4 } });
        const auto loud = sine (200.0, -20.0f);
        run (*above, 0.3, loud, left, right);
        const auto untouched = changeDb (left, loud, 0.1, 0.3);
        check (std::abs (two + 10.0f) < 1.0f, "Expand 1:2, 10 dB sotto la soglia: " + db (two) + " (atteso -10)");
        check (std::abs (stopped + 20.0f) < 1.0f, "Expand 1:4 con Range -20: si ferma a " + db (stopped));
        check (std::abs (untouched) < 0.1f, "Expand: sopra la soglia non tocca niente (" + db (untouched) + ")");
    }

    {
        // Duck: abbassa quando il suono c'è, lascia stare quando non c'è
        auto gate = make ({ { "mode", 2 }, { "threshold", -30 }, { "range", -12 } });
        const auto loud = sine (200.0, -10.0f);
        run (*gate, 0.3, loud, left, right);
        const auto ducked = changeDb (left, loud, 0.1, 0.3);
        auto quietGate = make ({ { "mode", 2 }, { "threshold", -30 }, { "range", -12 } });
        const auto quiet = sine (200.0, -40.0f);
        run (*quietGate, 0.3, quiet, left, right);
        const auto alone = changeDb (left, quiet, 0.1, 0.3);
        check (std::abs (ducked + 12.0f) < 0.5f && std::abs (alone) < 0.1f,
               "Duck: col suono forte " + db (ducked) + ", senza " + db (alone));
    }

    {
        // Il filtro del key: un charleston (8 kHz) forte non apre il gate se High cut è a 1 kHz; il basso non lo
        // apre se Low cut è a 1 kHz
        const auto hats = sine (8000.0, -10.0f);
        auto filtered = make ({ { "threshold", -30 }, { "range", -60 }, { "keyHigh", 1000 } });
        run (*filtered, 0.3, hats, left, right);
        const auto shut = changeDb (left, hats, 0.1, 0.3);
        auto open = make ({ { "threshold", -30 }, { "range", -60 } });
        run (*open, 0.3, hats, left, right);
        const auto through = changeDb (left, hats, 0.1, 0.3);
        const auto bass = sine (60.0, -10.0f);
        auto lowCut = make ({ { "threshold", -30 }, { "range", -60 }, { "keyLow", 1000 } });
        run (*lowCut, 0.3, bass, left, right);
        const auto bassShut = changeDb (left, bass, 0.1, 0.3);
        check (shut < -50.0f && std::abs (through) < 0.1f && bassShut < -50.0f,
               "Key filter: High cut ignora gli acuti (" + db (shut) + ", senza " + db (through) + "), Low cut ignora i bassi (" + db (bassShut) + ")");
    }

    {
        // Il key da un altro canale: un suono debole si apre quando suona la sorgente
        const auto quiet = sine (300.0, -50.0f);
        const auto kick = sine (60.0, -6.0f);
        auto keyed = make ({ { "threshold", -30 }, { "range", -60 } });
        keyed->setKeySource (Sidechain::Kind::track, 2);
        run (*keyed, 0.3, quiet, left, right, kick);
        const auto opened = changeDb (left, quiet, 0.1, 0.3);
        auto own = make ({ { "threshold", -30 }, { "range", -60 } });
        run (*own, 0.3, quiet, left, right, kick);
        const auto closed = changeDb (left, quiet, 0.1, 0.3);
        const auto request = keyed->request();
        check (std::abs (opened) < 0.1f && closed < -50.0f && request.kind == Sidechain::Kind::track && request.index == 2 && keyed->isReceivingKey(),
               "Key da un altro canale: si apre con la sorgente (" + db (opened) + "), senza sorgente resta chiuso (" + db (closed) + ")");
    }

    {
        auto gate = make ({ { "listen", 1 }, { "threshold", -10 } });
        const auto input = [] (int sample, int channel) { return 0.02f * (float) std::sin (sample * 0.11 + channel); };
        run (*gate, 0.1, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

        check (same, "Listen: si sente il key (senza filtri: il suono stesso, anche col gate chiuso)");
    }

    {
        // Rhythm: a 120 bpm un passo da 1/16 dura 0.125 s; con un passo sì e uno no si sente solo sui passi accesi
        SongHead head;
        auto gate = make ({ { "rhythm", 1 }, { "note", 3 }, { "threshold", -80 }, { "hysteresis", 0 }, { "range", -80 } });
        gate->setSteps (GateProcessor::rhythmPatterns()[2].second);
        const auto pad = sine (300.0, -10.0f);
        run (*gate, 0.5, pad, left, right, nullptr, &head);
        const auto on = changeDb (left, pad, 0.02, 0.12);
        const auto off = changeDb (left, pad, 0.145, 0.25);
        const auto onAgain = changeDb (left, pad, 0.27, 0.37);
        check (std::abs (on) < 0.5f && off < -60.0f && std::abs (onAgain) < 0.5f,
               "Rhythm: passo acceso " + db (on) + ", spento " + db (off) + ", acceso " + db (onAgain));
    }

    {
        using Mode = GateProcessor::Mode;
        const auto gateOpen = GateProcessor::curveDb (Mode::gate, false, -20.0f, -40.0f, 6.0f, -60.0f, 2.0f, true);
        const auto gateHyst = GateProcessor::curveDb (Mode::gate, false, -43.0f, -40.0f, 6.0f, -60.0f, 2.0f, false);
        const auto gateRise = GateProcessor::curveDb (Mode::gate, false, -43.0f, -40.0f, 6.0f, -60.0f, 2.0f, true);
        const auto expand = GateProcessor::curveDb (Mode::expand, false, -50.0f, -40.0f, 6.0f, -80.0f, 3.0f, true);
        const auto softKnee = GateProcessor::curveDb (Mode::expand, true, -40.0f, -40.0f, 6.0f, -80.0f, 3.0f, true);
        check (juce::exactlyEqual (gateOpen, -20.0f) && juce::exactlyEqual (gateHyst, -43.0f) && juce::exactlyEqual (gateRise, -103.0f)
                   && std::abs (expand + 70.0f) < 0.01f && softKnee < -40.0f && softKnee > -43.0f,
               "La curva: il gradino, il giro dell'Hysteresis, l'Expand col Ratio e il ginocchio morbido");
    }

    {
        auto healthy = true;
        juce::Random random (7);

        for (int round = 0; round < 12; ++round)
        {
            auto gate = make ({ { "mode", (float) (round % 3) }, { "character", (float) (round % 2) }, { "threshold", -70.0f + 5.0f * round },
                                { "attack", 0.01f + round * 3.0f }, { "release", 5.0f + round * 50.0f }, { "lookahead", (float) (round % 6) },
                                { "rhythm", (float) (round % 2) }, { "keyLow", 20.0f + round * 100.0f }, { "keyHigh", 20000.0f - round * 1500.0f },
                                { "output", 12 } });
            run (*gate, 0.2, [&random] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right);

            for (size_t i = 0; i < left.size(); ++i)
                healthy = healthy && std::isfinite (left[i]) && std::isfinite (right[i]) && std::abs (left[i]) < 5.0f;
        }

        check (healthy, "Niente esplode (tutti i modi, a caso)");
    }

    {
        const auto& points = GateProcessor::startingPoints();
        juce::StringArray names;
        auto healthy = true;

        for (const auto& point : points)
        {
            names.addIfNotAlreadyThere (point.name);
            auto gate = make();
            gate->applyStartingPoint (point);
            run (*gate, 0.1, sine (200.0, -20.0f), left, right);

            for (auto sample : left)
                healthy = healthy && std::isfinite (sample);
        }

        auto trance = make();
        trance->applyStartingPoint (points.back());
        check (points.size() == 10 && names.size() == 10 && healthy && get (*trance, "rhythm") > 0.5f,
               "I 10 punti di partenza (Trance Gate accende Rhythm)");
    }

    {
        auto gate = make ({ { "threshold", -33 }, { "mode", 1 }, { "ratio", 4 }, { "lookahead", 4 }, { "rhythm", 1 } });
        gate->setKeySource (Sidechain::Kind::group, 1);
        gate->setSteps (GateProcessor::rhythmPatterns()[3].second);
        juce::MemoryBlock saved;
        gate->getStateInformation (saved);
        auto copy = std::make_unique<GateProcessor>();
        copy->setStateInformation (saved.getData(), (int) saved.getSize());
        const auto source = copy->getKeySource();
        check (std::abs (get (*copy, "threshold") + 33.0f) < 0.01f && (int) get (*copy, "mode") == 1 && std::abs (get (*copy, "ratio") - 4.0f) < 0.01f
                   && (int) get (*copy, "lookahead") == 4 && get (*copy, "rhythm") > 0.5f && get (*copy, "step3") > 0.5f && get (*copy, "step1") < 0.5f
                   && source.first == Sidechain::Kind::group && source.second == 1,
               "Il brano ricorda tutto (anche la sorgente del key e i passi)");
    }

    {
        auto effect = Effects::create ("gate");
        check (dynamic_cast<GateProcessor*> (effect.get()) != nullptr && Effects::nameOf ("gate") == "Gate", "Il Gate è nella lista degli effetti");
    }
}
