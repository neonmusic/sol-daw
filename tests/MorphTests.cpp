// Test di SOL MORPH (TEXTURE, GRAINS, RHYTHM, LAB, EVOLVE, i preset e GENERATE, RENDER): c'è fra gli effetti; a MORPH 0 esce il suono com'era (solo in
// ritardo, quanto dice); lo spettro smontato e rimontato senza toccarlo torna uguale; verso TEXTURE una batteria perde
// i colpi e riempie i vuoti; Tune porta il rumore sulle note della scala; Freeze tiene il suono anche quando smette;
// niente esplode.

#include "../src/effects/Effects.h"
#include "../src/effects/MorphProcessor.h"
#include "../src/effects/MorphEditor.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    void set (MorphProcessor& morph, const char* id, float value)
    {
        auto* parameter = morph.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Il suono (mono, uguale ai due lati) passa nell'effetto; esce il lato sinistro
    std::vector<float> run (MorphProcessor& morph, const std::vector<float>& input)
    {
        morph.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> out;

        for (size_t done = 0; done < input.size(); done += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const auto v = done + (size_t) i < input.size() ? input[done + (size_t) i] : 0.0f;
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, v);
            }

            morph.processBlock (buffer, midi);
            out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        out.resize (input.size());
        return out;
    }

    // Con Source B (LAB): il suono nei canali 0 e 1, B nei canali 2 e 3 (come li passa il motore)
    std::vector<float> runWithSource (MorphProcessor& morph, const std::vector<float>& input, const std::vector<float>& source)
    {
        morph.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (4, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> out;

        for (size_t done = 0; done < input.size(); done += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const auto at = done + (size_t) i;
                const auto v = at < input.size() ? input[at] : 0.0f, b = at < source.size() ? source[at] : 0.0f;
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, v);
                buffer.setSample (2, i, b);
                buffer.setSample (3, i, b);
            }

            morph.processBlock (buffer, midi);
            out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        out.resize (input.size());
        return out;
    }

    // Un brano che suona fermo in un punto (per EVOLVE): 120 bpm, 4/4
    struct StillHead final : public juce::AudioPlayHead
    {
        double ppq = 0.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (120.0);
            info.setPpqPosition (ppq);
            info.setTimeSignature (TimeSignature { 4, 4 });
            info.setIsPlaying (true);
            return info;
        }
    };

    std::vector<float> sine (int samples, double hertz, float level)
    {
        std::vector<float> v ((size_t) samples);

        for (size_t i = 0; i < v.size(); ++i)
            v[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * hertz * (double) i / sampleRate);

        return v;
    }

    float rms (const std::vector<float>& s, size_t from, size_t to)
    {
        double sum = 0.0;

        for (auto i = from; i < to; ++i)
            sum += s[i] * s[i];

        return (float) std::sqrt (sum / (double) std::max<size_t> (1, to - from));
    }

    float peak (const std::vector<float>& s, size_t from, size_t to)
    {
        auto top = 0.0f;

        for (auto i = from; i < to; ++i)
            top = std::max (top, std::isfinite (s[i]) ? std::abs (s[i]) : 1000.0f);

        return top;
    }

    // L'energia di una frequenza (Goertzel)
    double energyAt (const std::vector<float>& s, size_t from, size_t to, double hertz)
    {
        const auto w = juce::MathConstants<double>::twoPi * hertz / sampleRate;
        const auto coefficient = 2.0 * std::cos (w);
        double a = 0.0, b = 0.0;

        for (auto i = from; i < to; ++i)
        {
            const auto next = s[i] + coefficient * a - b;
            b = a;
            a = next;
        }

        return a * a + b * b - coefficient * a * b;
    }

    std::vector<float> noise (int samples, float level)
    {
        juce::Random random (42);
        std::vector<float> v ((size_t) samples);

        for (auto& x : v)
            x = (random.nextFloat() * 2.0f - 1.0f) * level;

        return v;
    }

    // Una batteria finta: un colpo (rumore che si spegne in 30 ms) ogni quarto di secondo
    std::vector<float> drums (int samples)
    {
        juce::Random random (7);
        std::vector<float> v ((size_t) samples, 0.0f);

        for (int start = 0; start < samples; start += (int) (0.25 * sampleRate))
            for (int i = 0; i < (int) (0.03 * sampleRate) && start + i < samples; ++i)
                v[(size_t) (start + i)] = (random.nextFloat() * 2.0f - 1.0f) * 0.8f * std::exp (-(float) i / (0.008f * (float) sampleRate));

        return v;
    }
}

void runMorphTests()
{
    std::cout << "SOL MORPH: TEXTURE\n";

    {
        auto created = Effects::create ("morph");
        check (created != nullptr && dynamic_cast<MorphProcessor*> (created.get()) != nullptr && Effects::nameOf ("morph") == "Morph",
               "Morph c'è fra gli effetti (famiglia Transform)");
    }

    {
        MorphProcessor morph;
        const auto input = noise ((int) sampleRate, 0.5f);
        const auto output = run (morph, input);
        const auto latency = morph.getLatencySamples();
        auto same = latency == MorphProcessor::fftSize;

        for (size_t i = (size_t) latency; i < input.size() && same; ++i)
            same = std::abs (output[i] - input[i - (size_t) latency]) < 1.0e-5f;

        check (same, "MORPH a 0: esce il suono com'era, in ritardo di " + juce::String (latency) + " campioni (Sol DAW li compensa)");

        set (morph, "quality", 0);
        run (morph, input);
        const auto eco = morph.getLatencySamples();
        set (morph, "quality", 2);
        run (morph, input);
        check (eco == MorphProcessor::fftSize && morph.getLatencySamples() == MorphProcessor::fftSize,
               "Quality cambia il passo dello spettro, il ritardo resta lo stesso");
    }

    {
        MorphProcessor morph;
        set (morph, "morph", 1.0f);
        set (morph, "soften", 0.0f);
        set (morph, "smear", 0.0f);
        set (morph, "tune", 0.0f);
        set (morph, "grains", 0.0f);
        const auto input = noise ((int) sampleRate, 0.5f);
        const auto output = run (morph, input);
        const auto latency = (size_t) morph.getLatencySamples();
        std::vector<float> error;

        for (size_t i = latency + 4096; i < input.size(); ++i)
            error.push_back (output[i] - input[i - latency]);

        const auto relative = rms (error, 0, error.size()) / 0.29f;
        check (relative < 0.02f, "lo spettro smontato e rimontato senza toccarlo torna uguale (differenza "
                                     + juce::String (relative * 100.0f, 2) + " %)");
    }

    {
        MorphProcessor morph;
        set (morph, "morph", 1.0f);
        set (morph, "tune", 0.0f);
        const auto input = drums ((int) (4.0 * sampleRate));
        const auto output = run (morph, input);
        const auto from = (size_t) (2.0 * sampleRate), to = (size_t) (4.0 * sampleRate);
        const auto inputCrest = peak (input, from, to) / rms (input, from, to);
        const auto outputCrest = peak (output, from, to) / rms (output, from, to);

        // I vuoti fra un colpo e l'altro: nell'ultima metà di ogni quarto di secondo
        double gapIn = 0.0, gapOut = 0.0;

        for (auto i = from; i < to; ++i)
            if (std::fmod ((double) i / sampleRate, 0.25) > 0.15)
            {
                gapIn += input[i] * input[i];
                gapOut += output[i] * output[i];
            }

        check (outputCrest < inputCrest * 0.5f, "verso TEXTURE la batteria perde i colpi (picchi/media da " + juce::String (inputCrest, 1)
                                                     + " a " + juce::String (outputCrest, 1) + ")");
        check (gapOut > gapIn * 20.0 + 1.0e-6, "e il suono riempie i vuoti fra un colpo e l'altro");
        check (peak (output, 0, output.size()) < 1.5f, "niente esplode");
    }

    {
        MorphProcessor morph;
        set (morph, "morph", 1.0f);
        set (morph, "tune", 1.0f);
        set (morph, "scale", 10); // Root only
        set (morph, "key", 9);    // A
        const auto input = noise ((int) (3.0 * sampleRate), 0.3f);
        const auto output = run (morph, input);
        const auto from = (size_t) (1.5 * sampleRate), to = (size_t) (3.0 * sampleRate);
        const auto onNote = energyAt (output, from, to, 440.0) + energyAt (output, from, to, 880.0);
        const auto between = energyAt (output, from, to, 554.37) + energyAt (output, from, to, 659.26);
        const auto inputRatio = (energyAt (input, from, to, 440.0) + energyAt (input, from, to, 880.0))
                              / (energyAt (input, from, to, 554.37) + energyAt (input, from, to, 659.26));
        check (onNote > between * 4.0 && inputRatio < 4.0, "Tune: il rumore va sulle note della scala (La: "
                                                               + juce::String (onNote / std::max (1.0e-12, between), 1) + " volte più forte)");
    }

    {
        MorphProcessor morph;
        set (morph, "morph", 0.4f);
        std::vector<float> input ((size_t) (4.0 * sampleRate), 0.0f);

        for (size_t i = 0; i < (size_t) sampleRate; ++i)
            input[i] = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) i / sampleRate);

        MorphProcessor still;
        set (still, "morph", 0.4f);
        const auto loose = run (still, input);

        // Freeze acceso mentre suona: dopo, il suono resta
        morph.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> output;

        for (size_t done = 0; done < input.size(); done += blockSize)
        {
            if (done >= (size_t) (0.8 * sampleRate))
                set (morph, "freeze", 1.0f);

            for (int i = 0; i < blockSize; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, input[std::min (input.size() - 1, done + (size_t) i)]);

            morph.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        const auto late = rms (output, (size_t) (3.0 * sampleRate), (size_t) (4.0 * sampleRate));
        check (late > 0.05f && late > rms (loose, (size_t) (3.0 * sampleRate), (size_t) (4.0 * sampleRate)) * 10.0f
                   && peak (output, 0, output.size()) < 1.0f,
               "Freeze: il suono resta anche quando chi suona smette (" + juce::String (late, 3) + ")");
    }

    {
        // GRAINS: un La che suona mezzo secondo e smette; i grani lo tengono vivo (pescano fino a due secondi indietro)
        // e con Pitch +12 lo portano un'ottava su
        std::vector<float> input ((size_t) (3.0 * sampleRate), 0.0f);

        for (size_t i = 0; i < (size_t) (2.0 * sampleRate); ++i)
            input[i] = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) i / sampleRate);

        auto grainy = [&input] (float pitch, float grainsAmount, float scatter)
        {
            MorphProcessor morph;

            for (const auto& [id, value] : { std::pair<const char*, float> { "morph", 1.0f }, { "soften", 0.0f }, { "smear", 0.0f },
                                             { "tune", 0.0f }, { "grains", grainsAmount }, { "grainPitch", pitch },
                                             { "grainScatter", scatter }, { "grainDensity", 0.6f } })
                set (morph, id, value);

            return run (morph, input);
        };

        const auto up = grainy (12.0f, 1.0f, 0.0f);
        const auto none = grainy (0.0f, 0.0f, 0.6f);
        const auto spread = grainy (0.0f, 1.0f, 0.6f);
        const auto from = (size_t) (1.0 * sampleRate), to = (size_t) (2.0 * sampleRate);
        check (energyAt (up, from, to, 440.0) > energyAt (none, from, to, 440.0) * 100.0 && energyAt (up, from, to, 220.0) < energyAt (none, from, to, 220.0) * 0.5,
               "GRAINS con Pitch +12: la nuvola suona un'ottava su");

        const auto tail = (size_t) (2.3 * sampleRate), end = (size_t) (2.9 * sampleRate);
        check (rms (spread, tail, end) > rms (none, tail, end) * 5.0f + 1.0e-4f && peak (spread, 0, spread.size()) < 1.0f && peak (up, 0, up.size()) < 1.0f,
               "i grani pescano dagli ultimi secondi: il suono continua dopo che è finito, senza saturare");
    }

    std::cout << "SOL MORPH: RHYTHM\n";

    {
        MorphProcessor morph;
        check (morph.patternName() == "Broken" && MorphProcessor::rhythmFor (0.0f).floor > 0.999f && MorphProcessor::rhythmFor (-1.0f).floor < 0.001f
                   && MorphProcessor::rhythmFor (1.0f).active < 0.001f,
               "RHYTHM parte dal disegno Broken; a MORPH 0 e verso TEXTURE non taglia niente");
        morph.setSteps (MorphProcessor::rhythmPatterns()[1].second);
        const auto straight = morph.patternName();
        auto steps = morph.getSteps();
        steps[3] = false;
        morph.setSteps (steps);
        check (straight == "Straight" && morph.patternName() == "Custom" && ! morph.getSteps()[3],
               "i disegni pronti si scrivono nei 16 passi; toccandone uno diventa Custom");
    }

    {
        // Un La fermo, tagliato a sedicesimi (120 bpm senza brano: un passo è 6000 campioni)
        std::vector<float> input ((size_t) (3.0 * sampleRate));

        for (size_t i = 0; i < input.size(); ++i)
            input[i] = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (double) i / sampleRate);

        auto chopped = [&input] (float morphValue, const juce::String& pattern, float pitch, float chance, float gate)
        {
            MorphProcessor morph;

            for (const auto& [id, value] : { std::pair<const char*, float> { "morph", morphValue }, { "rhythmGate", gate }, { "rhythmDecay", 0.0f },
                                             { "rhythmPitch", pitch }, { "rhythmChance", chance } })
                set (morph, id, value);

            for (const auto& [name, steps] : MorphProcessor::rhythmPatterns())
                if (name == pattern)
                    morph.setSteps (steps);

            if (pattern == "off")
                morph.setSteps ({});

            return run (morph, input);
        };

        constexpr size_t step = 6000, delay = MorphProcessor::fftSize; // i passi escono in ritardo, come il suono
        auto openAndClosed = [] (const std::vector<float>& s)
        {
            double open = 0.0, closed = 0.0;

            for (size_t k = 2; k < 10; ++k)
            {
                open += rms (s, k * step + delay + 400, k * step + delay + 2600);
                closed += rms (s, k * step + delay + 3400, k * step + delay + 5800);
            }

            return std::pair<float, float> { (float) open / 8.0f, (float) closed / 8.0f };
        };

        const auto [open, closed] = openAndClosed (chopped (-1.0f, "Straight", 0.0f, 0.0f, 0.5f));
        check (std::abs (open - 0.283f) < 0.03f && closed < open * 0.02f, "RHYTHM a fondo: il suono si apre sui passi e si chiude fra uno e l'altro (aperto "
                                                                              + juce::String (open, 3) + ", chiuso " + juce::String (closed, 4) + ")");

        const auto [halfOpen, halfClosed] = openAndClosed (chopped (-0.3f, "Straight", 0.0f, 0.0f, 0.5f));
        check (halfClosed > halfOpen * 0.3f && halfClosed < halfOpen * 0.75f, "a metà strada il suono pulsa, senza spegnersi");

        const auto silent = chopped (-1.0f, "off", 0.0f, 0.0f, 0.5f);
        check (rms (silent, 4 * step, 20 * step) < 0.001f, "con i passi spenti non suona niente");

        const auto up = chopped (-1.0f, "Straight", 12.0f, 0.0f, 1.0f);
        const auto flat = chopped (-1.0f, "Straight", 0.0f, 0.0f, 1.0f);
        // Quante volte l'onda passa per lo zero: all'inizio del colpo (più su: più spesso) e alla fine (sulla sua nota)
        auto crossings = [] (const std::vector<float>& s, size_t from, size_t to)
        {
            auto count = 0;

            for (auto i = from + 1; i < to; ++i)
                if ((s[i - 1] < 0.0f) != (s[i] < 0.0f))
                    ++count;

            return count;
        };

        auto early = 0, earlyFlat = 0, late = 0, lateFlat = 0;

        for (size_t k = 2; k < 10; ++k)
        {
            early += crossings (up, k * step + delay + 80, k * step + delay + 500);
            earlyFlat += crossings (flat, k * step + delay + 80, k * step + delay + 500);
            late += crossings (up, k * step + delay + 4000, k * step + delay + 5800);
            lateFlat += crossings (flat, k * step + delay + 4000, k * step + delay + 5800);
        }

        check ((float) early > (float) earlyFlat * 1.5f && std::abs (late - lateFlat) <= lateFlat / 10 && peak (up, 0, up.size()) < 1.0f,
               "Pitch +12: ogni colpo parte più su (" + juce::String ((float) early / (float) std::max (1, earlyFlat), 2)
                   + " volte) e scivola sulla sua nota");

        const auto surprised = chopped (-1.0f, "Straight", 0.0f, 1.0f, 0.5f);
        auto skipped = 0;

        for (size_t k = 2; k < 22; ++k)
            if (rms (surprised, k * step + delay + 400, k * step + delay + 2600) < 0.05f)
                ++skipped;

        check (skipped > 0 && skipped < 15 && peak (surprised, 0, surprised.size()) < 1.0f,
               "Chance: ogni tanto un colpo salta (" + juce::String (skipped) + " su 20), senza saturare");
    }


    std::cout << "SOL MORPH: LAB\n";

    {
        MorphProcessor morph;
        const auto none = morph.request().kind == Sidechain::Kind::none;
        morph.setLabSource (Sidechain::Kind::track, 3);
        juce::MemoryBlock state;
        morph.getStateInformation (state);
        MorphProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        const auto [kind, index] = reopened.getLabSource();
        check (none && morph.request().kind == Sidechain::Kind::track && morph.request().index == 3 && kind == Sidechain::Kind::track && index == 3,
               "LAB parte senza Source B; la traccia scelta si chiede al motore e resta nel brano");
    }

    {
        // Rumore (A) con il colore di un La acuto (B, 1000 Hz): l'energia va verso i 1000 Hz
        const auto a = noise ((int) (3.0 * sampleRate), 0.3f);
        const auto b = sine ((int) (3.0 * sampleRate), 1000.0, 0.3f);
        auto bright = [] (const std::vector<float>& s)
        {
            const auto from = (size_t) (1.0 * sampleRate), to = (size_t) (2.8 * sampleRate);
            double near = 0.0, far = 0.0;

            for (const auto hertz : { 960.0, 1000.0, 1040.0 })
                near += energyAt (s, from, to, hertz);

            for (const auto hertz : { 5960.0, 6000.0, 6040.0 })
                far += energyAt (s, from, to, hertz);

            return near / std::max (1.0e-12, far);
        };

        MorphProcessor plain;
        set (plain, "labFollow", 0.0f);
        const auto without = run (plain, a);
        MorphProcessor coloured;
        set (coloured, "labFollow", 0.0f);
        coloured.setLabSource (Sidechain::Kind::track, 0);
        const auto with = runWithSource (coloured, a, b);
        const auto change = bright (with) / bright (without);
        check (change > 20.0 && std::abs (rms (with, 48000, 130000) - rms (without, 48000, 130000)) < 0.06f,
               "A <-> B al 60 %: il rumore prende il colore di B (verso i 1000 Hz " + juce::String (change, 0) + " volte), senza cambiare volume");

        // Senza B (il motore non lo passa) LAB non fa niente: esce il suono com'era, in ritardo
        MorphProcessor alone;
        alone.setLabSource (Sidechain::Kind::track, 0);
        const auto same = run (alone, a);
        auto difference = 0.0f;

        for (size_t i = (size_t) MorphProcessor::fftSize; i < a.size(); ++i)
            difference = std::max (difference, std::abs (same[i] - a[i - (size_t) MorphProcessor::fftSize]));

        check (difference < 1.0e-4f, "senza Source B il suono passa com'era");

        MorphProcessor swapped;
        set (swapped, "labBlend", 1.0f);
        swapped.setLabSource (Sidechain::Kind::track, 0);
        const auto beat = drums ((int) (3.0 * sampleRate));
        const auto sung = runWithSource (swapped, beat, b);
        check (peak (sung, 0, sung.size()) < 1.5f && rms (sung, 48000, 130000) > 0.01f, "A <-> B al 100 %: la batteria suona le frequenze di B, niente esplode");
    }

    {
        // Follow 100 %: il rumore suona solo quando B suona (B tace il primo secondo e mezzo)
        const auto a = noise ((int) (3.0 * sampleRate), 0.3f);
        auto b = sine ((int) (3.0 * sampleRate), 440.0, 0.3f);
        std::fill (b.begin(), b.begin() + (int) (1.5 * sampleRate), 0.0f);
        MorphProcessor morph;
        set (morph, "labBlend", 0.0f);
        set (morph, "labFollow", 1.0f);
        morph.setLabSource (Sidechain::Kind::track, 0);
        const auto out = runWithSource (morph, a, b);
        const auto quiet = rms (out, 12000, 70000), loud = rms (out, 100000, 140000);
        check (quiet < loud * 0.05f && std::abs (loud - 0.173f) < 0.05f,
               "Follow: il suono tace finché B tace, poi suona (" + juce::String (quiet, 4) + " / " + juce::String (loud, 3) + ")");
    }

    std::cout << "SOL MORPH: EVOLVE\n";

    {
        auto smooth = true;
        auto inside = true;

        for (auto x = 0.0; x < 0.999; x += 0.001)
        {
            const auto now = MorphProcessor::evolveCurve (4, x, 3), next = MorphProcessor::evolveCurve (4, x + 0.001, 3);
            smooth = smooth && std::abs (next - now) < 0.02f;
            inside = inside && now >= 0.0f && now <= 1.0f;
        }

        check (MorphProcessor::evolveCurve (0, 0.0) < 0.001f && MorphProcessor::evolveCurve (0, 1.0) > 0.999f && MorphProcessor::evolveCurve (1, 0.0) > 0.999f
                   && MorphProcessor::evolveCurve (2, 0.5) > 0.999f && MorphProcessor::evolveCurve (3, 0.125) > 0.999f && smooth && inside,
               "le curve di EVOLVE: Rise sale, Fall scende, Rise & fall a metà è in cima, Wave quattro volte, Drift morbido");
    }

    {
        // 16 battute in 4/4: a 32 quarti la curva Rise & fall è in cima
        auto evolvedMorph = [] (bool on, int target, float amount)
        {
            MorphProcessor morph;
            StillHead head;
            head.ppq = 32.0;
            morph.setPlayHead (&head);
            set (morph, "morph", 0.2f);
            set (morph, "evolveOn", on ? 1.0f : 0.0f);
            set (morph, "evolveShape", 2.0f);
            set (morph, "evolveTarget", (float) target);
            set (morph, "evolveAmount", amount);
            run (morph, std::vector<float> ((size_t) blockSize * 2, 0.0f));
            const auto result = std::pair<float, float> { morph.getMorphNow(), morph.getEvolvePhase() };
            morph.setPlayHead (nullptr);
            return result;
        };

        const auto up = evolvedMorph (true, 0, 1.0f), down = evolvedMorph (true, 0, -1.0f), off = evolvedMorph (false, 0, 1.0f),
                   other = evolvedMorph (true, 2, 1.0f);
        check (up.first > 0.999f && std::abs (up.second - 0.5f) < 0.01f && down.first < -0.79f && std::abs (off.first - 0.2f) < 0.001f
                   && off.second < 0.0f && std::abs (other.first - 0.2f) < 0.001f,
               "EVOLVE porta MORPH in su (o verso RHYTHM con Amount sotto zero) a tempo col brano; spento o su Smear, MORPH resta dov'è");
    }

    std::cout << "SOL MORPH: PRESETS, GENERATE\n";

    {
        // Ogni valore va su un parametro che c'è, dentro i suoi limiti; un parametro una volta sola
        auto valid = [] (const EffectPresets::Factory& preset, juce::String& wrong)
        {
            MorphProcessor morph;
            juce::StringArray seen;

            for (const auto& [id, value] : preset.values)
            {
                auto* parameter = morph.parameters.getParameter (id);

                if (parameter == nullptr || seen.contains (id)
                    || std::abs (parameter->convertFrom0to1 (parameter->convertTo0to1 (value)) - value) > 0.001f)
                {
                    wrong = preset.name + ": " + id;
                    return false;
                }

                seen.add (id);
            }

            return true;
        };

        juce::String wrong;
        juce::StringArray names;
        auto allValid = true, sounding = true;
        const auto beat = drums ((int) (4.0 * sampleRate)); // due battute a 120 (i disegni radi suonano poco nella prima)

        for (const auto& preset : MorphProcessor::factoryPresets())
        {
            allValid = allValid && valid (preset, wrong);
            names.addIfNotAlreadyThere (preset.name);
            MorphProcessor morph; // senza brano: RHYTHM ed EVOLVE vanno da soli a 120
            morph.applyPreset (preset);
            const auto out = run (morph, beat);
            const auto loud = rms (out, 0, out.size()), top = peak (out, 0, out.size());

            if (! (loud > 0.001f && top < 4.0f))
            {
                sounding = false;
                wrong = preset.name + " (" + juce::String (loud, 4) + " / " + juce::String (top, 2) + ")";
            }
        }

        check (allValid && sounding && names.size() == (int) MorphProcessor::factoryPresets().size() && names.size() >= 20,
               juce::String (names.size()) + " preset pronti: valori giusti, nomi diversi, ognuno suona sulla batteria senza esplodere" + (wrong.isEmpty() ? "" : " (" + wrong + ")"));

        wrong.clear();
        juce::Random random (11);
        auto styled = true;
        auto counted = 0;

        for (const auto& style : MorphProcessor::generateStyles())
            for (int i = 0; i < 40; ++i)
            {
                const auto made = MorphProcessor::generate (style, random);
                ++counted;
                auto valueOf = [&made] (const char* id, float otherwise)
                {
                    for (const auto& [name, value] : made.values)
                        if (name == id)
                            return value;

                    return otherwise;
                };

                const auto morphValue = valueOf ("morph", 0.0f);
                auto right = valid (made, wrong) && made.name.containsChar (' ') && made.description.startsWith ("generated: ")
                          && made.description != "generated: Any";

                if (style == "Pad" || style == "Choir" || style == "Cloud")  right = right && morphValue >= 0.6f;
                if (style == "Chop" || style == "Glitch")                     right = right && morphValue <= -0.5f;
                if (style == "Lab")                                           right = right && valueOf ("labBlend", -1.0f) >= 0.3f;
                if (style == "Evolving")                                      right = right && valueOf ("evolveOn", 0.0f) > 0.5f;
                if (style == "Glitch")                                        right = right && valueOf ("rhythmChance", 0.0f) >= 0.5f;

                if (! right && wrong.isEmpty())
                    wrong = style + ": " + made.name;

                styled = styled && right;
            }

        check (styled, "GENERATE: " + juce::String (counted) + " suoni inventati, ognuno dentro i confini del suo stile, con un nome" + (wrong.isEmpty() ? "" : " (" + wrong + ")"));

        // I suoni inventati suonano senza esplodere
        auto safe = true;

        for (const auto& style : MorphProcessor::generateStyles())
            for (int i = 0; i < 3; ++i)
            {
                MorphProcessor morph;
                const auto made = MorphProcessor::generate (style, random);
                morph.applyPreset (made);
                const auto out = run (morph, beat);
                const auto loud = rms (out, 0, out.size()), top = peak (out, 0, out.size());

                if (! (top < 4.0f && loud > 0.001f) && safe)
                {
                    safe = false;
                    wrong = style + " (" + juce::String (loud, 4) + " / " + juce::String (top, 2) + ")";

                    for (const auto& [id, value] : made.values)
                        wrong << " " << id << "=" << juce::String (value, 2);
                }
            }

        check (safe, "i suoni di GENERATE suonano sulla batteria, nessuno esplode" + (safe ? juce::String() : " (" + wrong + ")"));
    }

    {
        // Un preset (pronto o mio) e GENERATE non toccano Key, Quality e Source B
        MorphProcessor morph;
        set (morph, "key", 5.0f);
        set (morph, "quality", 2.0f);
        morph.setLabSource (Sidechain::Kind::track, 3);
        const auto mine = morph.parameters.copyState().createXml();
        const auto choir = std::find_if (MorphProcessor::factoryPresets().begin(), MorphProcessor::factoryPresets().end(),
                                         [] (const auto& p) { return p.name == "Ghost choir"; });
        morph.applyPreset (*choir);
        const auto keptAfterFactory = juce::roundToInt (morph.parameters.getRawParameterValue ("key")->load()) == 5
                                   && juce::roundToInt (morph.parameters.getRawParameterValue ("quality")->load()) == 2
                                   && std::abs (morph.parameters.getRawParameterValue ("morph")->load() - 0.9f) < 0.001f
                                   && juce::roundToInt (morph.parameters.getRawParameterValue ("scale")->load()) == 7
                                   && EffectPresets::currentName (morph.parameters) == "Ghost choir";
        set (morph, "key", 9.0f);
        EffectPresets::apply (morph.parameters, *mine, MorphProcessor::presetKeeps());
        juce::Random random (3);
        const auto keptAfterMine = juce::roundToInt (morph.parameters.getRawParameterValue ("key")->load()) == 9
                                && std::abs (morph.parameters.getRawParameterValue ("morph")->load()) < 0.001f;
        morph.applyPreset (MorphProcessor::generate ("Lab", random));
        check (keptAfterFactory && keptAfterMine && juce::roundToInt (morph.parameters.getRawParameterValue ("key")->load()) == 9
                   && morph.getLabSource() == std::pair<Sidechain::Kind, int> { Sidechain::Kind::track, 3 },
               "un preset o GENERATE cambiano il suono, ma Key, Quality e Source B restano come sono");

        morph.setGenerateStyle ("Cloud");
        juce::MemoryBlock saved;
        morph.getStateInformation (saved);
        MorphProcessor again;
        again.setStateInformation (saved.getData(), (int) saved.getSize());
        MorphProcessor fresh;
        fresh.setGenerateStyle ("Nonsense");
        check (again.getGenerateStyle() == "Cloud" && fresh.getGenerateStyle() == "Any" && MorphProcessor::generateStyles()[0] == "Any",
               "lo stile di GENERATE si salva nel brano (uno sconosciuto torna Any)");
    }

    std::cout << "SOL MORPH: RENDER\n";

    {
        juce::ScopedJuceInitialiser_GUI gui;
        MorphProcessor morph;
        // Senza Sol DAW (come su un gruppo o un ritorno): una riga sola, spenta
        juce::PopupMenu alone;
        MorphLook::addRenderItems (alone, morph, nullptr);
        auto aloneItems = 0, aloneOn = 0;

        for (juce::PopupMenu::MenuItemIterator it (alone); it.next();)
            if (! it.getItem().isSectionHeader && ! it.getItem().isSeparator)
            {
                ++aloneItems;
                aloneOn += it.getItem().isEnabled ? 1 : 0;
            }

        juce::String asked;
        auto hidden = false;
        MorphProcessor::describeRender = [] (MorphProcessor&)
        {
            MorphProcessor::RenderChoice choice;
            choice.onTrack = true;
            choice.trackName = "Drums";
            choice.wholeBars = "bars 1-16";
            choice.loopBars = "bars 5-8";
            return choice;
        };
        MorphProcessor::onRender = [&asked, &hidden] (MorphProcessor&, bool loopOnly) { asked = (hidden ? "hidden, " : "") + juce::String (loopOnly ? "loop" : "whole"); };

        juce::PopupMenu menu;
        MorphLook::addRenderItems (menu, morph, [&hidden] { hidden = true; });
        juce::StringArray texts;
        std::function<void()> loopAction;
        auto wholeOn = false;

        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            texts.add (item.text);

            if (item.text.startsWith ("Only the loop"))
                loopAction = item.action;

            if (item.text.startsWith ("The whole track"))
                wholeOn = item.isEnabled;
        }

        if (loopAction != nullptr)
            loopAction();

        MorphProcessor::describeRender = [] (MorphProcessor&)
        {
            MorphProcessor::RenderChoice choice;
            choice.onTrack = true;
            choice.loopBars = "bars 1-4";
            return choice;
        };
        juce::PopupMenu empty;
        MorphLook::addRenderItems (empty, morph, nullptr);
        auto wholeWhenEmpty = true;

        for (juce::PopupMenu::MenuItemIterator it (empty); it.next();)
            if (it.getItem().text.startsWith ("The whole track"))
                wholeWhenEmpty = it.getItem().isEnabled;

        MorphProcessor::describeRender = nullptr;
        MorphProcessor::onRender = nullptr;
        check (aloneItems == 1 && aloneOn == 0 && texts.contains ("The whole track (bars 1-16)") && texts.contains ("Only the loop (bars 5-8)") && wholeOn
                   && asked == "hidden, loop" && ! wholeWhenEmpty,
               "RENDER: sui gruppi e nei test non c'è; su una traccia tutta o solo il loop (prima si nasconde SOL MORPH grande); senza clip solo il loop");
    }

    // Le foto per controllare il disegno (solo se si chiede: SOL_PROBE_DIR=cartella)
    if (const auto folder = juce::SystemStats::getEnvironmentVariable ("SOL_PROBE_DIR", {}); folder.isNotEmpty())
    {
        juce::ScopedJuceInitialiser_GUI gui;
        MorphProcessor morph;
        morph.applyPreset (MorphProcessor::factoryPresets()[0]);
        morph.setGenerateStyle ("Cloud");
        set (morph, "morph", 0.62f);
        std::unique_ptr<juce::AudioProcessorEditor> editor (morph.createEditor());
        MorphView view (morph);
        MorphProcessor rhythm;
        set (rhythm, "morph", -0.8f);
        MorphView rhythmView (rhythm);

        // La batteria che si scioglie, mentre lo schermo scorre
        const auto input = drums ((int) (6.0 * sampleRate));
        morph.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;

        for (size_t done = 0; done + blockSize <= input.size(); done += blockSize)
        {
            set (morph, "morph", juce::jlimit (0.0f, 0.8f, (float) done / (float) input.size() * 1.4f - 0.1f));

            for (int i = 0; i < blockSize; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, input[done + (size_t) i]);

            morph.processBlock (buffer, midi);

            if ((done / blockSize) % 3 == 0)
                for (auto* component : std::initializer_list<juce::Component*> { editor.get(), &view })
                    for (auto* child : component->getChildren())
                        if (auto* spectrum = dynamic_cast<MorphLook::Spectrum*> (child))
                            spectrum->tick();
        }

        auto save = [&folder] (juce::Component& component, const juce::String& name)
        {
            const auto image = component.createComponentSnapshot (component.getLocalBounds(), true, 1.0f);
            juce::File file (juce::File (folder).getChildFile (name));
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
        };

        save (*editor, "sol-morph-panel.png");
        save (view, "sol-morph-big.png");

        // RHYTHM: la batteria finta tagliata a tempo, con lo schermo che scorre
        const auto chopped = drums ((int) (4.0 * sampleRate));
        rhythm.prepareToPlay (sampleRate, blockSize);

        for (size_t done = 0; done + blockSize <= chopped.size(); done += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, chopped[done + (size_t) i]);

            rhythm.processBlock (buffer, midi);

            if ((done / blockSize) % 3 == 0)
                for (auto* child : rhythmView.getChildren())
                    if (auto* spectrum = dynamic_cast<MorphLook::Spectrum*> (child))
                        spectrum->tick();
        }

        save (rhythmView, "sol-morph-rhythm.png");

        // LAB ed EVOLVE: la batteria con il colore di una voce, MORPH che sale e scende da solo
        Sidechain::listChoices = [] (const void*) { return std::vector<Sidechain::Choice> { { Sidechain::Kind::track, 0, "Voice" } }; };
        MorphProcessor lab;
        lab.setLabSource (Sidechain::Kind::track, 0);
        set (lab, "evolveOn", 1.0f);
        set (lab, "evolveShape", 2.0f);
        set (lab, "morph", 0.1f);
        StillHead head;
        lab.setPlayHead (&head);
        MorphView labView (lab);
        const auto beat = drums ((int) (4.0 * sampleRate));
        const auto voice = sine ((int) (4.0 * sampleRate), 330.0, 0.3f);
        lab.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> both (4, blockSize);

        for (size_t done = 0; done + blockSize <= beat.size(); done += blockSize)
        {
            head.ppq = 20.0 + (double) done / sampleRate * 2.0;

            for (int i = 0; i < blockSize; ++i)
                for (int c = 0; c < 4; ++c)
                    both.setSample (c, i, c < 2 ? beat[done + (size_t) i] : voice[done + (size_t) i]);

            lab.processBlock (both, midi);

            if ((done / blockSize) % 3 == 0)
                for (auto* child : labView.getChildren())
                    if (auto* spectrum = dynamic_cast<MorphLook::Spectrum*> (child))
                        spectrum->tick();
        }

        save (labView, "sol-morph-lab.png");
        lab.setPlayHead (nullptr);
        Sidechain::listChoices = nullptr;
    }
}
