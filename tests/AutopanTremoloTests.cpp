// Test dell'Autopan e del Tremolo (la stessa famiglia, lo stesso motore LFO): con Mix 0 (o Depth 0) il suono passa
// identico; l'Autopan sposta il suono a tempo, a potenza costante, segue il Pattern, Width 0 fa un punto, Bass
// center tiene il basso al centro; il Tremolo pulsa a tempo (anche dalla battuta del brano), Vintage non si spegne
// mai del tutto, Optical sale in fretta e scende piano, Chop resta acceso quanto dice Symmetry, Stereo 180 alterna i
// lati, mai scatti, Low keep tiene fermo il basso; Mono check; niente esplode; il brano ricorda tutto.

#include "../src/effects/Effects.h"
#include "../src/effects/AutopanProcessor.h"
#include "../src/effects/TremoloProcessor.h"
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

    template <typename Effect>
    std::unique_ptr<Effect> make()
    {
        auto effect = std::make_unique<Effect>();
        effect->prepareToPlay (rate, blockSize);
        return effect;
    }

    void run (MotionEffect& effect, double seconds, const std::function<float (int, int)>& input, std::vector<float>& outLeft,
              std::vector<float>& outRight, SongHead* head = nullptr)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        const auto total = (int) (seconds * rate);
        const auto startPpq = head != nullptr ? head->ppq : 0.0;
        outLeft.clear();
        outRight.clear();

        for (int start = 0; start < total; start += blockSize)
        {
            if (head != nullptr)
                head->ppq = startPpq + start / rate * head->bpm / 60.0;

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (channel, i, input (start + i, channel));

            effect.processBlock (buffer, midi);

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

    std::function<float (int, int)> sine (double hz, float amplitude)
    {
        return [hz, amplitude] (int sample, int) { return amplitude * (float) std::sin (twoPi * hz * sample / rate); };
    }

    juce::String db (float value) { return juce::String (value, 1) + " dB"; }

    // Uguali per i due: Mix 0, Mono check, niente esplode
    void familyTests (const juce::String& name, const std::function<std::unique_ptr<MotionEffect>()>& makeOne)
    {
        std::vector<float> left, right;

        {
            auto effect = makeOne();
            set (*effect, "depth", 1.0f);
            set (*effect, "mix", 0.0f);
            set (*effect, "lowKeep", 150.0f);
            effect->reset();
            const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.37 + channel); };
            run (*effect, 0.2, input, left, right);
            auto same = true;

            for (size_t i = 0; i < left.size(); ++i)
                same = same && juce::exactlyEqual (left[i], input ((int) i, 0)) && juce::exactlyEqual (right[i], input ((int) i, 1));

            check (same, name + ", Mix 0 %: il suono passa identico");
        }

        {
            auto effect = makeOne();
            set (*effect, "depth", 1.0f);
            effect->setMonoCheck (true);
            run (*effect, 0.3, [] (int sample, int channel) { return 0.3f * (float) std::sin (sample * 0.05 + channel * 2.0); }, left, right);
            effect->setMonoCheck (false);
            auto same = true;

            for (size_t i = 0; i < left.size(); ++i)
                same = same && juce::exactlyEqual (left[i], right[i]);

            check (same, name + ": Mono check, sinistra e destra uguali");
        }

        {
            auto healthy = true;
            auto loudest = 0.0f;

            for (int shape = 0; shape < MotionEffect::numShapes; ++shape)
            {
                auto effect = makeOne();
                set (*effect, "shape", (float) shape);
                set (*effect, "depth", 1.0f);
                set (*effect, "sync", 0.0f);
                set (*effect, "rate", 20.0f);
                set (*effect, "output", 12.0f);
                effect->reset();
                juce::Random random (shape);
                run (*effect, 0.5, [&] (int, int) { return random.nextFloat() * 2.0f - 1.0f; }, left, right);

                for (auto* side : { &left, &right })
                    for (auto sample : *side)
                    {
                        healthy = healthy && std::isfinite (sample);
                        loudest = std::max (loudest, std::abs (sample));
                    }
            }

            check (healthy && loudest < 8.0f, name + ": ogni forma al massimo, veloce: niente esplode (picco " + juce::String (loudest, 2) + ")");
        }
    }
}

void runAutopanTremoloTests()
{
    std::cout << "\nAutopan e Tremolo\n";
    std::vector<float> left, right;

    familyTests ("Autopan", [] { return std::unique_ptr<MotionEffect> (make<AutopanProcessor>()); });
    familyTests ("Tremolo", [] { return std::unique_ptr<MotionEffect> (make<TremoloProcessor>()); });

    // --- Autopan ---
    {
        auto pan = make<AutopanProcessor>();
        set (*pan, "depth", 0.0f);
        pan->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.11 + channel * 1.3); };
        run (*pan, 0.2, input, left, right);
        auto worst = 0.0f;

        for (size_t i = 0; i < left.size(); ++i)
            worst = std::max ({ worst, std::abs (left[i] - input ((int) i, 0)), std::abs (right[i] - input ((int) i, 1)) });

        check (worst < 1.0e-5f, "Autopan, Depth 0: il suono resta dov'è (stereo compreso)");
    }

    {
        // Square 1/4 a 120 BPM: mezzo battito a destra, mezzo a sinistra; la potenza resta quella del centro
        auto pan = make<AutopanProcessor>();
        set (*pan, "shape", 2.0f);
        set (*pan, "note", 7.0f);
        set (*pan, "depth", 1.0f);
        pan->reset();
        run (*pan, 1.0, sine (440.0, 0.3f), left, right);
        const auto rightFirst = rmsDb (right, 0.05, 0.2) - rmsDb (left, 0.05, 0.2), leftThen = rmsDb (left, 0.3, 0.45) - rmsDb (right, 0.3, 0.45);
        check (rightFirst > 40.0f && leftThen > 40.0f, "Autopan Square 1/4: mezzo battito a destra, mezzo a sinistra (" + db (rightFirst) + ")");

        std::vector<float> sumSide (left.size());

        for (size_t i = 0; i < left.size(); ++i)
            sumSide[i] = std::sqrt (left[i] * left[i] + right[i] * right[i]);

        const auto atSide = rmsDb (sumSide, 0.05, 0.2), centre = 20.0f * std::log10 (0.3f / std::sqrt (2.0f)) + 3.01f;
        check (std::abs (atSide - centre) < 0.3f, "Autopan: potenza costante, su un lato forte come al centro (" + db (atSide - centre) + ")");
    }

    {
        // Pattern: L, R, L, R a 1/8 (un passo ogni 0.25 s a 120 BPM)
        auto pan = make<AutopanProcessor>();
        set (*pan, "pattern", 1.0f);
        set (*pan, "note", 10.0f);
        set (*pan, "depth", 1.0f);
        pan->setSteps (AutopanProcessor::patterns()[0].second);
        pan->reset();
        run (*pan, 1.0, sine (440.0, 0.3f), left, right);
        const auto first = rmsDb (left, 0.03, 0.22) - rmsDb (right, 0.03, 0.22), second = rmsDb (right, 0.28, 0.47) - rmsDb (left, 0.28, 0.47);
        check (first > 40.0f && second > 40.0f, "Autopan Pattern L/R a 1/8: il primo passo a sinistra, il secondo a destra");
    }

    {
        // Width 0: un suono stereo diventa un punto (al centro: uguale ai due lati)
        auto pan = make<AutopanProcessor>();
        set (*pan, "depth", 0.0f);
        set (*pan, "width", 0.0f);
        pan->reset();
        run (*pan, 0.2, [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.11 + channel * 1.3); }, left, right);
        auto worst = 0.0f;

        for (size_t i = 0; i < left.size(); ++i)
            worst = std::max (worst, std::abs (left[i] - right[i]));

        check (worst < 1.0e-6f, "Autopan Width 0: un suono stereo diventa un punto");
    }

    {
        // Bass center: un basso a 50 Hz resta in mezzo mentre tutto il resto va da un lato all'altro
        auto pan = make<AutopanProcessor>();
        set (*pan, "shape", 2.0f);
        set (*pan, "note", 7.0f);
        set (*pan, "depth", 1.0f);
        set (*pan, "lowKeep", 150.0f);
        pan->reset();
        run (*pan, 1.0, sine (50.0, 0.3f), left, right);
        const auto difference = std::abs (rmsDb (left, 0.3, 0.45) - rmsDb (right, 0.3, 0.45));
        check (difference < 1.0f, "Autopan Bass center 150 Hz: il basso resta al centro (" + db (difference) + " tra i lati)");
    }

    // --- Tremolo ---
    {
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "depth", 0.0f);
        tremolo->reset();
        const auto input = [] (int sample, int channel) { return 0.4f * (float) std::sin (sample * 0.11 + channel * 1.3); };
        run (*tremolo, 0.2, input, left, right);
        auto same = true;

        for (size_t i = 0; i < left.size(); ++i)
            same = same && juce::exactlyEqual (left[i], input ((int) i, 0));

        check (same, "Tremolo, Depth 0: il suono passa identico");
    }

    {
        // Hard, Square 1/8 a 120 BPM: un ottavo dura 0.25 s, metà acceso e metà spento
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 2.0f);
        set (*tremolo, "shape", 2.0f);
        set (*tremolo, "note", 10.0f);
        set (*tremolo, "depth", 1.0f);
        tremolo->reset();
        run (*tremolo, 1.0, sine (440.0, 0.3f), left, right);
        const auto on = rmsDb (left, 0.02, 0.1), off = rmsDb (left, 0.15, 0.23), again = rmsDb (left, 0.27, 0.35);
        check (on > off + 40.0f && again > off + 40.0f, "Tremolo Hard 1/8: acceso e spento a tempo (" + db (on - off) + ")");

        // Dalla battuta del brano: a metà di un ottavo parte spento
        SongHead head;
        head.ppq = 0.25;
        tremolo->setPlayHead (&head);
        tremolo->reset();
        run (*tremolo, 0.5, sine (440.0, 0.3f), left, right, &head);
        tremolo->setPlayHead (nullptr);
        const auto startsOff = rmsDb (left, 0.02, 0.1), thenOn = rmsDb (left, 0.15, 0.23);
        check (thenOn > startsOff + 40.0f, "Tremolo a tempo col brano: segue la battuta (a metà dell'ottavo parte spento)");
    }

    {
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 0.0f);
        set (*tremolo, "note", 7.0f);
        set (*tremolo, "depth", 1.0f);
        tremolo->reset();
        run (*tremolo, 1.0, sine (440.0, 0.3f), left, right);
        auto quietest = 100.0f, loudest = -100.0f;

        for (double from = 0.0; from < 0.98; from += 0.01)
        {
            quietest = std::min (quietest, rmsDb (left, from, from + 0.01));
            loudest = std::max (loudest, rmsDb (left, from, from + 0.01));
        }

        check (loudest - quietest > 18.0f && loudest - quietest < 25.0f, "Tremolo Vintage: pulsa ma non si spegne mai del tutto (" + db (quietest - loudest) + ")");
    }

    {
        // Optical: sale in fretta, scende piano (una continua a 0.5: esce 0.5 x il volume)
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 1.0f);
        set (*tremolo, "shape", 2.0f);
        set (*tremolo, "note", 7.0f);
        set (*tremolo, "depth", 1.0f);
        tremolo->reset();
        run (*tremolo, 1.0, [] (int, int) { return 0.5f; }, left, right);
        const auto timeTo = [&] (double from, std::function<bool (float)> reached)
        {
            for (auto i = (size_t) (from * rate); i < left.size(); ++i)
                if (reached (left[i]))
                    return 1000.0 * ((double) i / rate - from);

            return 1000.0;
        };

        const auto falling = timeTo (0.25, [] (float v) { return v < 0.5f * (0.01f + 0.1f * 0.99f); });
        const auto rising = timeTo (0.5, [] (float v) { return v > 0.5f * 0.9f; });
        check (rising < 10.0 && falling > 3.0 * rising, "Tremolo Optical: sale in fretta (" + juce::String (rising, 1) + " ms), scende piano ("
                                                             + juce::String (falling, 1) + " ms)");
    }

    {
        // Chop con Symmetry -0.5: acceso il 27.5 % del giro; i fronti senza scatti
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 3.0f);
        set (*tremolo, "note", 10.0f);
        set (*tremolo, "depth", 1.0f);
        set (*tremolo, "symmetry", -0.5f);
        tremolo->reset();
        run (*tremolo, 2.0, [] (int, int) { return 0.5f; }, left, right);
        auto on = 0;
        auto jump = 0.0f;

        for (size_t i = 0; i < left.size(); ++i)
        {
            on += left[i] > 0.25f ? 1 : 0;

            if (i > 0)
                jump = std::max (jump, std::abs (left[i] - left[i - 1]));
        }

        const auto fraction = (float) on / (float) left.size();
        check (std::abs (fraction - 0.275f) < 0.02f, "Tremolo Chop, Symmetry -50 %: acceso il " + juce::String (juce::roundToInt (fraction * 100.0f)) + " % del giro");
        check (jump < 0.02f, "Tremolo Chop: i tagli senza scatti (salto massimo " + juce::String (jump, 4) + " su 0.5)");
    }

    {
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 2.0f);
        set (*tremolo, "shape", 2.0f);
        set (*tremolo, "note", 7.0f);
        set (*tremolo, "depth", 1.0f);
        set (*tremolo, "stereo", 180.0f);
        tremolo->reset();
        run (*tremolo, 1.0, sine (440.0, 0.3f), left, right);
        const auto first = rmsDb (left, 0.05, 0.2) - rmsDb (right, 0.05, 0.2), second = rmsDb (right, 0.3, 0.45) - rmsDb (left, 0.3, 0.45);
        check (first > 40.0f && second > 40.0f, "Tremolo Stereo 180: quando la sinistra suona la destra tace, e poi il contrario");
    }

    {
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 2.0f);
        set (*tremolo, "shape", 2.0f);
        set (*tremolo, "note", 10.0f);
        set (*tremolo, "depth", 1.0f);
        set (*tremolo, "lowKeep", 150.0f);
        tremolo->reset();
        run (*tremolo, 1.0, sine (50.0, 0.3f), left, right);
        auto quietest = 100.0f, loudest = -100.0f;

        for (double from = 0.3; from < 0.95; from += 0.04)
        {
            quietest = std::min (quietest, rmsDb (left, from, from + 0.04));
            loudest = std::max (loudest, rmsDb (left, from, from + 0.04));
        }

        check (loudest - quietest < 1.0f, "Tremolo Low keep 150 Hz: il basso non pulsa (" + db (loudest - quietest) + ")");
    }

    {
        auto pan = make<AutopanProcessor>();
        set (*pan, "pattern", 1.0f);
        set (*pan, "step3", 0.5f);
        set (*pan, "width", 0.4f);
        auto tremolo = make<TremoloProcessor>();
        set (*tremolo, "mode", 3.0f);
        set (*tremolo, "symmetry", 0.3f);
        set (*tremolo, "note", 13.0f);
        juce::MemoryBlock panState, tremoloState;
        pan->getStateInformation (panState);
        tremolo->getStateInformation (tremoloState);
        AutopanProcessor panAgain;
        TremoloProcessor tremoloAgain;
        panAgain.setStateInformation (panState.getData(), (int) panState.getSize());
        tremoloAgain.setStateInformation (tremoloState.getData(), (int) tremoloState.getSize());
        const auto value = [] (MotionEffect& e, const char* id) { return e.parameters.getRawParameterValue (id)->load(); };
        check (value (panAgain, "pattern") > 0.5f && std::abs (value (panAgain, "step3") - 0.5f) < 0.01f && std::abs (value (panAgain, "width") - 0.4f) < 0.01f
                   && (int) value (tremoloAgain, "mode") == 3 && std::abs (value (tremoloAgain, "symmetry") - 0.3f) < 0.01f && (int) value (tremoloAgain, "note") == 13,
               "Il brano ricorda Autopan e Tremolo");
    }

    check (Effects::create ("autopan") != nullptr && Effects::nameOf ("autopan") == "Autopan" && Effects::create ("tremolo") != nullptr
               && Effects::nameOf ("tremolo") == "Tremolo",
           "Autopan e Tremolo sono nel menu degli effetti (due effetti separati)");
}
