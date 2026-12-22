#include "AudioToMidi.h"
#include "Analysis.h"
#include "Onsets.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <numeric>

namespace AudioToMidi
{
    namespace
    {
        constexpr double analysedSeconds = 60.0;   // per consigliare e stimare il tempo basta il primo minuto
        constexpr double noisyAbove = 0.25;        // sopra: rumore, quindi batteria...
        constexpr double periodicAbove = 0.65;     // ...se non ha quasi sempre un'altezza (un basso brillante sembra rumore)
        constexpr double hitSeconds = 0.08;        // quanto si ascolta un colpo per riconoscerlo
        constexpr double tailSeconds = 0.25;       // per il charleston aperto: la coda
        constexpr double kickLowRatio = 0.45;      // sopra: cassa (energia sotto i 150 Hz)
        constexpr double defaultBodyThreshold = 0.1; // sotto: charleston (energia fino a 1000 Hz), se il file non dice altro

        // Il file in mono (la media dei lati), al massimo maxSamples
        std::vector<float> monoOf (const AudioSample& sample, int maxSamples)
        {
            const auto length = std::min (sample.audio.getNumSamples(), maxSamples);
            std::vector<float> mono ((size_t) length);
            const auto* left = sample.audio.getReadPointer (0);
            const auto* right = sample.audio.getReadPointer (std::min (1, sample.audio.getNumChannels() - 1));

            for (int i = 0; i < length; ++i)
                mono[(size_t) i] = 0.5f * (left[i] + right[i]);

            return mono;
        }

        // Quanto il suono somiglia al rumore (planarità dello spettro), pesata con il volume di ogni finestra
        double noisinessOf (const std::vector<float>& mono, double sampleRate)
        {
            constexpr int order = 13, size = 1 << order; // fine: le armoniche di un basso grave restano separate, non sembrano rumore
            juce::dsp::FFT fft (order);
            std::vector<float> work ((size_t) size * 2);
            const auto lowBin = (int) (200.0 * size / sampleRate), highBin = std::min (size / 2, (int) (8000.0 * size / sampleRate));
            auto weighted = 0.0, weights = 0.0;

            for (size_t start = 0; start + (size_t) size <= mono.size(); start += (size_t) size)
            {
                std::fill (work.begin(), work.end(), 0.0f);

                for (int i = 0; i < size; ++i)
                    work[(size_t) i] = mono[start + (size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

                fft.performFrequencyOnlyForwardTransform (work.data(), true);

                auto logSum = 0.0, sum = 0.0;
                const auto bins = highBin - lowBin;

                for (int bin = lowBin; bin < highBin; ++bin)
                {
                    const auto magnitude = (double) work[(size_t) bin] + 1.0e-9;
                    logSum += std::log (magnitude);
                    sum += magnitude;
                }

                if (bins <= 0 || sum < 1.0e-3)
                    continue; // silenzio

                const auto flatness = std::exp (logSum / bins) / (sum / bins);
                weighted += flatness * sum;
                weights += sum;
            }

            return weights > 0.0 ? weighted / weights : 0.0;
        }

        // L'energia di un pezzo di suono dopo un filtro (null = nessun filtro)
        double energyOf (const std::vector<float>& mono, int from, int to, juce::IIRFilter* filter)
        {
            auto energy = 0.0;

            if (filter != nullptr)
                filter->reset();

            for (int i = std::max (0, from); i < std::min (to, (int) mono.size()); ++i)
            {
                const auto value = filter != nullptr ? filter->processSingleSampleRaw (mono[(size_t) i]) : mono[(size_t) i];
                energy += (double) value * value;
            }

            return energy;
        }
    }

    Result drums (const AudioSample& sample, double bpm, bool alignToBeats)
    {
        Result result;
        result.bpmUsed = juce::jlimit (40.0, 300.0, bpm);
        const auto rate = sample.sampleRate;
        const auto mono = monoOf (sample, sample.audio.getNumSamples());

        juce::AudioBuffer<float> monoBuffer (1, (int) mono.size());
        monoBuffer.copyFrom (0, 0, mono.data(), (int) mono.size());
        const auto hits = Onsets::find (monoBuffer, rate, 0.6f);

        juce::IIRFilter low, lowMid, high;
        low.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, 150.0));
        lowMid.setCoefficients (juce::IIRCoefficients::makeBandPass (rate, 400.0, 0.6)); // il corpo, sopra i bassi
        high.setCoefficients (juce::IIRCoefficients::makeHighPass (rate, 5000.0));

        auto strongest = 0.0f;

        for (const auto& hit : hits)
            strongest = std::max (strongest, hit.strength);

        const auto beatsPerSecond = result.bpmUsed / 60.0;

        // Prima si misura ogni colpo: quanta energia nei bassi, nel corpo (fino a 1000 Hz) e negli acuti
        struct Hit
        {
            int start = 0, next = 0, end = 0;
            double total = 0.0, low = 0.0, body = 0.0, high = 0.0;
        };

        std::vector<Hit> measured;

        for (size_t h = 0; h < hits.size(); ++h)
        {
            Hit hit;
            hit.start = hits[h].sample;
            hit.next = h + 1 < hits.size() ? hits[h + 1].sample : (int) mono.size();
            hit.end = std::min (hit.next, hit.start + (int) (hitSeconds * rate));
            hit.total = energyOf (mono, hit.start, hit.end, nullptr);

            if (hit.total > 1.0e-9)
            {
                hit.low = energyOf (mono, hit.start, hit.end, &low) / hit.total;
                hit.body = hit.low + energyOf (mono, hit.start, hit.end, &lowMid) / hit.total;
                hit.high = energyOf (mono, hit.start, hit.end, &high) / hit.total;
            }

            measured.push_back (hit);
        }

        // Charleston o rullante? Il charleston quasi non ha corpo. Dove passa il confine lo dicono i colpi del file:
        // se si dividono in due gruppi (corpo poco e corpo tanto) il confine è nel salto più grande tra i due
        const auto bodyThreshold = [&measured]
        {
            std::vector<double> bodies;

            for (const auto& hit : measured)
                if (hit.total > 1.0e-9 && hit.low <= kickLowRatio)
                    bodies.push_back (std::log10 (hit.body + 1.0e-4));

            std::sort (bodies.begin(), bodies.end());
            auto widest = 0.0, threshold = std::log10 (defaultBodyThreshold);

            for (size_t i = 1; i < bodies.size(); ++i)
            {
                if (bodies[i] - bodies[i - 1] > widest)
                {
                    widest = bodies[i] - bodies[i - 1];
                    threshold = 0.5 * (bodies[i] + bodies[i - 1]);
                }
            }

            return widest > 0.5 ? std::pow (10.0, threshold) : defaultBodyThreshold; // un salto di almeno 3 volte
        }();

        // Una cassa con il rullante sopra ha più acuti delle altre casse (circa il doppio della cassa tipica)
        const auto typicalKickHigh = [&measured]
        {
            std::vector<double> highs;

            for (const auto& hit : measured)
                if (hit.total > 1.0e-9 && hit.low > kickLowRatio)
                    highs.push_back (hit.high);

            if (highs.empty())
                return 0.0;

            std::nth_element (highs.begin(), highs.begin() + (std::ptrdiff_t) (highs.size() / 2), highs.end());
            return highs[highs.size() / 2];
        }();

        for (size_t h = 0; h < measured.size(); ++h)
        {
            const auto& hit = measured[h];

            if (hit.total <= 1.0e-9)
                continue;

            std::vector<int> pads;

            if (hit.low > kickLowRatio)
            {
                pads.push_back (kickNote);

                if (hit.high > 0.2)
                    pads.push_back (closedHatNote); // cassa e charleston insieme
                else if (hit.high > 0.04 && hit.high > 1.6 * typicalKickHigh)
                    pads.push_back (snareNote);     // cassa e rullante insieme
            }
            else if (hit.body < bodyThreshold)
            {
                // Aperto se la coda dura: energia dopo il colpo rispetto al colpo
                const auto tailEnd = std::min (hit.next, hit.start + (int) (tailSeconds * rate));
                const auto tail = energyOf (mono, hit.end, tailEnd, nullptr) / hit.total;
                pads.push_back (tail > 0.5 ? openHatNote : closedHatNote);
            }
            else if (hit.body - hit.low > 0.5 && hit.high < 0.1)
            {
                pads.push_back (tomNote); // corpo intonato senza rumore: un tom (o un altro colpo)
            }
            else
            {
                pads.push_back (snareNote);
            }

            const auto velocity = strongest > 0.0f ? juce::jlimit (1, 127, (int) std::round (50.0 + 77.0 * std::sqrt (hits[h].strength / strongest))) : 100;

            for (auto pad : pads)
                result.notes.push_back ({ pad, hit.start / rate * beatsPerSecond, 0.25, velocity });
        }

        // Le casse cadono sui battiti: se nel file partono un po' prima o dopo (un attacco, un silenzio all'inizio),
        // tutto si sposta di quel tanto, così il clip è a tempo con le battute del brano. Senza casse: gli ottavi.
        const auto kicks = std::count_if (result.notes.begin(), result.notes.end(), [] (const MidiNote& n) { return n.pitch == kickNote; });
        const auto period = kicks >= 4 ? 1.0 : 0.5;
        auto sine = 0.0, cosine = 0.0;

        for (const auto& note : result.notes)
        {
            if (kicks >= 4 && note.pitch != kickNote)
                continue;

            const auto angle = juce::MathConstants<double>::twoPi * note.start / period;
            sine += std::sin (angle);
            cosine += std::cos (angle);
        }

        if (alignToBeats && ! result.notes.empty() && std::abs (sine) + std::abs (cosine) > 1.0e-9)
        {
            result.shiftBeats = std::atan2 (sine, cosine) / juce::MathConstants<double>::twoPi * period; // mezzo periodo avanti o indietro

            for (auto& note : result.notes)
                note.start = std::max (0.0, note.start - result.shiftBeats);
        }

        const auto beats = mono.size() / rate * beatsPerSecond - result.shiftBeats;
        result.lengthBeats = std::max (4.0, std::ceil ((beats - 0.1) / 4.0) * 4.0); // un pelo oltre la battuta non ne fa una in più
        return result;
    }

    namespace
    {
        constexpr double lowestHz = 40.0, highestHz = 1500.0;
        constexpr int yinWindow = 1024, yinHop = 256;    // al tempo ridotto (circa 22050 al secondo)
        constexpr double yinThreshold = 0.15;            // sotto: il suono si ripete, l'altezza è questa
        constexpr double voicedBelow = 0.3;              // sopra: rumore o silenzio, nessuna nota
        constexpr double silenceDecibels = -40.0;        // rispetto al punto più forte del file
        constexpr double shortestNoteSeconds = 0.05;

        struct PitchFrame
        {
            double seconds = 0.0;  // il centro della finestra
            double midi = 0.0;     // l'altezza in semitoni (69 = A4), con i decimali
            double rms = 0.0;
            bool voiced = false;
        };

        // Il suono in mono a circa 22050 campioni al secondo (basta per le altezze fino a F#6, ed è più veloce)
        std::vector<float> reducedOf (const std::vector<float>& mono, double rate, int& factor)
        {
            factor = std::max (1, (int) std::floor (rate / 20000.0));

            if (factor == 1)
                return mono;

            juce::IIRFilter first, second;
            const auto coefficients = juce::IIRCoefficients::makeLowPass (rate, 0.45 * rate / factor);
            first.setCoefficients (coefficients);
            second.setCoefficients (coefficients);
            std::vector<float> reduced;
            reduced.reserve (mono.size() / (size_t) factor + 1);

            for (size_t i = 0; i < mono.size(); ++i)
            {
                const auto value = second.processSingleSampleRaw (first.processSingleSampleRaw (mono[i]));

                if (i % (size_t) factor == 0)
                    reduced.push_back (value);
            }

            return reduced;
        }

        // L'altezza in ogni finestra (YIN): la differenza tra il suono e lo stesso suono spostato di tau campioni
        // è quasi zero quando tau è un periodo. Le somme si fanno con la FFT, così anche un brano intero è veloce.
        std::vector<PitchFrame> pitchesOf (const std::vector<float>& x, double rate)
        {
            const auto tauMin = std::max (2, (int) std::floor (rate / highestHz));
            const auto tauMax = (int) std::ceil (rate / lowestHz);
            const auto span = yinWindow + tauMax + 1;
            auto order = 1;

            while ((1 << order) < span)
                ++order;

            const auto size = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> a ((size_t) size * 2), b ((size_t) size * 2);
            std::vector<double> squares (x.size() + 1, 0.0), d ((size_t) tauMax + 2), normalised ((size_t) tauMax + 2);

            for (size_t i = 0; i < x.size(); ++i)
                squares[i + 1] = squares[i] + (double) x[i] * x[i];

            std::vector<PitchFrame> frames;

            for (size_t start = 0; start + (size_t) span <= x.size(); start += yinHop)
            {
                PitchFrame frame;
                frame.seconds = ((double) start + yinWindow / 2.0) / rate;
                const auto energy = squares[start + yinWindow] - squares[start];
                frame.rms = std::sqrt (energy / yinWindow);

                if (energy < 1.0e-8)
                {
                    frames.push_back (frame);
                    continue;
                }

                // r(tau) = somma di x[j] * x[j + tau] per j nella finestra
                std::fill (a.begin(), a.end(), 0.0f);
                std::fill (b.begin(), b.end(), 0.0f);
                std::copy (x.begin() + (std::ptrdiff_t) start, x.begin() + (std::ptrdiff_t) start + span, a.begin());
                std::copy (x.begin() + (std::ptrdiff_t) start, x.begin() + (std::ptrdiff_t) start + yinWindow, b.begin());
                fft.performRealOnlyForwardTransform (a.data());
                fft.performRealOnlyForwardTransform (b.data());

                for (int k = 0; k < size; ++k)
                {
                    const auto ar = a[(size_t) (2 * k)], ai = a[(size_t) (2 * k + 1)];
                    const auto br = b[(size_t) (2 * k)], bi = b[(size_t) (2 * k + 1)];
                    a[(size_t) (2 * k)] = ar * br + ai * bi;
                    a[(size_t) (2 * k + 1)] = ai * br - ar * bi;
                }

                fft.performRealOnlyInverseTransform (a.data());

                auto running = 0.0;
                normalised[0] = 1.0;

                for (int tau = 1; tau <= tauMax; ++tau)
                {
                    const auto shifted = squares[start + (size_t) tau + yinWindow] - squares[start + (size_t) tau];
                    d[(size_t) tau] = std::max (0.0, energy + shifted - 2.0 * (double) a[(size_t) tau]);
                    running += d[(size_t) tau];
                    normalised[(size_t) tau] = running > 0.0 ? d[(size_t) tau] * tau / running : 1.0;
                }

                // Il primo avvallamento sotto la soglia (così non si scende di un'ottava), se no il più basso
                auto best = -1;

                for (int tau = tauMin; tau < tauMax; ++tau)
                {
                    if (normalised[(size_t) tau] < yinThreshold)
                    {
                        while (tau + 1 < tauMax && normalised[(size_t) tau + 1] < normalised[(size_t) tau])
                            ++tau;

                        best = tau;
                        break;
                    }
                }

                if (best < 0)
                {
                    best = tauMin;

                    for (int tau = tauMin; tau < tauMax; ++tau)
                        if (normalised[(size_t) tau] < normalised[(size_t) best])
                            best = tau;
                }

                // Tra due campioni: la parabola per i tre punti
                auto period = (double) best;

                if (best > tauMin && best + 1 < tauMax)
                {
                    const auto left = normalised[(size_t) best - 1], centre = normalised[(size_t) best], right = normalised[(size_t) best + 1];
                    const auto curve = left - 2.0 * centre + right;

                    if (curve > 1.0e-12)
                        period += 0.5 * (left - right) / curve;
                }

                frame.voiced = normalised[(size_t) best] < voicedBelow;
                frame.midi = 69.0 + 12.0 * std::log2 (rate / period / 440.0);
                frames.push_back (frame);
            }

            // Il silenzio e il fruscio piano non sono note
            auto loudest = 0.0;

            for (const auto& frame : frames)
                loudest = std::max (loudest, frame.rms);

            const auto quietest = std::max (1.0e-4, loudest * juce::Decibels::decibelsToGain (silenceDecibels));

            for (auto& frame : frames)
                frame.voiced = frame.voiced && frame.rms > quietest;

            // Un salto d'ottava di una finestra sola è un errore: la mediana di cinque finestre lo toglie
            std::vector<double> smoothed (frames.size());

            for (size_t i = 0; i < frames.size(); ++i)
            {
                std::vector<double> near;

                for (size_t j = i >= 2 ? i - 2 : 0; j <= std::min (frames.size() - 1, i + 2); ++j)
                    if (frames[j].voiced)
                        near.push_back (frames[j].midi);

                std::sort (near.begin(), near.end());
                smoothed[i] = frames[i].voiced && ! near.empty() ? near[near.size() / 2] : frames[i].midi;
            }

            for (size_t i = 0; i < frames.size(); ++i)
                frames[i].midi = smoothed[i];

            return frames;
        }

        double medianOf (std::vector<double> values)
        {
            std::sort (values.begin(), values.end());
            return values.empty() ? 0.0 : values[values.size() / 2];
        }
    }

    Result melody (const AudioSample& sample, double bpm)
    {
        Result result;
        result.bpmUsed = juce::jlimit (40.0, 300.0, bpm);
        const auto rate = sample.sampleRate;
        const auto mono = monoOf (sample, sample.audio.getNumSamples());
        auto factor = 1;
        const auto reduced = reducedOf (mono, rate, factor);
        const auto frames = pitchesOf (reduced, rate / factor);

        // I colpi: dove una nota riparte anche se l'altezza è la stessa. Solo dove il suono sale davvero (almeno
        // il doppio dell'energia di prima): dentro una nota di basso l'energia trema e sembrerebbero colpi
        juce::AudioBuffer<float> monoBuffer (1, (int) mono.size());
        monoBuffer.copyFrom (0, 0, mono.data(), (int) mono.size());
        std::vector<double> attacks;
        const auto before = (int) (0.025 * rate), after = (int) (0.02 * rate);

        for (const auto& onset : Onsets::find (monoBuffer, rate, 0.5f))
        {
            const auto earlier = energyOf (mono, onset.sample - before, onset.sample - (int) (0.002 * rate), nullptr) / before;
            const auto later = energyOf (mono, onset.sample, onset.sample + after, nullptr) / after;

            if (later > 2.0 * earlier)
                attacks.push_back (onset.sample / rate);
        }

        const auto hopSeconds = yinHop * factor / rate;
        const auto windowSeconds = yinWindow * factor / rate;

        // L'attacco vicino all'inizio di una nota, se c'è (la finestra sente la nota un po' dopo che è partita)
        const auto attackNear = [&attacks, windowSeconds] (double seconds, double notBefore)
        {
            for (auto attack : attacks)
                if (attack > notBefore && attack > seconds - windowSeconds && attack < seconds + 0.01)
                    return attack;

            return std::max (notBefore, seconds - 0.25 * windowSeconds);
        };

        struct Found
        {
            double start = 0.0, end = 0.0, loudest = 0.0;
            std::vector<double> pitches;
        };

        std::vector<Found> found;
        std::optional<Found> current;
        auto silentFrames = 0, changedFrames = 0;
        size_t nextAttack = 0;

        const auto close = [&] (double end)
        {
            if (current.has_value())
            {
                current->end = end;

                if (current->end - current->start >= shortestNoteSeconds)
                    found.push_back (*current);
            }

            current.reset();
        };

        for (size_t i = 0; i < frames.size(); ++i)
        {
            const auto& frame = frames[i];
            const auto previousEnd = found.empty() ? 0.0 : found.back().end;

            if (! frame.voiced)
            {
                changedFrames = 0;

                if (current.has_value() && ++silentFrames >= 3)
                    close (frames[i - (size_t) silentFrames + 1].seconds);

                continue;
            }

            silentFrames = 0;

            if (! current.has_value())
            {
                current = Found { attackNear (frame.seconds, previousEnd), 0.0, 0.0, {} };
                changedFrames = 0;
            }
            else
            {
                const auto noteHeight = medianOf (current->pitches);

                if (std::abs (frame.midi - noteHeight) > 0.8)
                {
                    // Cambia l'altezza: una nota nuova se dura (tre finestre), da dove ha cominciato a cambiare
                    if (++changedFrames >= 3)
                    {
                        const auto earliest = current->start + shortestNoteSeconds;
                        const auto changedAt = std::max (earliest, attackNear (frames[i - 2].seconds, earliest));
                        current->pitches.resize (current->pitches.size() > 2 ? current->pitches.size() - 2 : 1);
                        close (changedAt);
                        current = Found { changedAt, 0.0, 0.0, { frames[i - 2].midi, frames[i - 1].midi } };
                        changedFrames = 0;
                    }
                }
                else
                {
                    changedFrames = 0;
                }

                // Stessa altezza, ma il suono riparte con un colpo: una nota ripetuta
                while (nextAttack < attacks.size() && attacks[nextAttack] <= frame.seconds - 0.5 * windowSeconds)
                    ++nextAttack;

                if (current.has_value() && changedFrames == 0 && nextAttack < attacks.size()
                    && attacks[nextAttack] < frame.seconds - 0.5 * windowSeconds + hopSeconds
                    && attacks[nextAttack] > current->start + 0.08)
                {
                    const auto attack = attacks[nextAttack++];
                    close (attack);
                    current = Found { attack, 0.0, 0.0, {} };
                }
            }

            current->pitches.push_back (frame.midi);
            current->loudest = std::max (current->loudest, frame.rms);
        }

        if (current.has_value())
            close (frames.empty() ? 0.0 : frames.back().seconds + 0.5 * hopSeconds);

        auto loudest = 0.0;

        for (const auto& note : found)
            loudest = std::max (loudest, note.loudest);

        const auto beatsPerSecond = result.bpmUsed / 60.0;

        for (size_t n = 0; n < found.size(); ++n)
        {
            const auto& note = found[n];
            const auto pitch = juce::jlimit (0, 127, (int) std::round (medianOf (note.pitches)));
            const auto end = n + 1 < found.size() ? std::min (note.end, found[n + 1].start) : note.end; // una voce sola
            const auto velocity = loudest > 0.0 ? juce::jlimit (1, 127, (int) std::round (50.0 + 77.0 * std::sqrt (note.loudest / loudest))) : 100;
            result.notes.push_back ({ pitch, note.start * beatsPerSecond, std::max (0.05, (end - note.start) * beatsPerSecond), velocity });
        }

        const auto beats = mono.size() / rate * beatsPerSecond;
        result.lengthBeats = std::max (4.0, std::ceil ((beats - 0.1) / 4.0) * 4.0);
        return result;
    }

    namespace
    {
        constexpr int chromaOrder = 13;                  // 8192 campioni: i semitoni si separano già dai 100 Hz
        constexpr double chromaLowHz = 80.0, chromaHighHz = 2500.0;
        constexpr double chordAbove = 0.6;               // sotto: nessun accordo somiglia abbastanza
        constexpr double polyphonicAbove = 0.5;          // la parte dei punti forti con più suoni insieme

        // Quanto pesano le prime due armoniche (la nota e l'ottava sopra) tra le prime otto. Una nota sola le ha
        // forti; tre note che suonano insieme sembrano a YIN una nota grave che non c'è (Do-Mi-Sol hanno in
        // comune il Do due ottave sotto): lì le prime due armoniche sono vuote.
        double lowHarmonicShareOf (const std::vector<float>& mono, double rate, double seconds, double hz, juce::dsp::FFT& fft, std::vector<float>& work)
        {
            const auto size = fft.getSize();
            const auto first = (int) (seconds * rate) - size / 2;
            std::fill (work.begin(), work.end(), 0.0f);

            for (int i = 0; i < size; ++i)
                if (first + i >= 0 && first + i < (int) mono.size())
                    work[(size_t) i] = mono[(size_t) (first + i)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

            fft.performFrequencyOnlyForwardTransform (work.data(), true);
            auto low = 0.0, all = 0.0;

            for (int harmonic = 1; harmonic <= 8 && harmonic * hz < 0.45 * rate; ++harmonic)
            {
                auto peak = 0.0;
                const auto centre = harmonic * hz * size / rate;

                for (auto bin = (int) std::floor (centre * 0.97); bin <= (int) std::ceil (centre * 1.03) && bin < size / 2; ++bin)
                    peak = std::max (peak, (double) work[(size_t) bin]);

                all += peak;

                if (harmonic <= 2)
                    low += peak;
            }

            return all > 0.0 ? low / all : 0.0;
        }

        struct Listened
        {
            double periodic = 0.0;  // la parte del suono forte che si ripete uguale (una nota o un accordo)
            double polyphony = 0.0; // la parte con più note insieme
        };

        // Nei punti forti, ogni decimo di secondo: YIN trova un periodo? Se no è rumore (un colpo) o un accordo;
        // se lo trova ma senza la nota e la sua ottava, sono più note insieme
        Listened listenTo (const std::vector<float>& mono, double rate)
        {
            auto factor = 1;
            const auto reduced = reducedOf (mono, rate, factor);
            const auto frames = pitchesOf (reduced, rate / factor);
            auto loudest = 0.0;

            for (const auto& frame : frames)
                loudest = std::max (loudest, frame.rms);

            juce::dsp::FFT fft (12);
            std::vector<float> work ((size_t) fft.getSize() * 2);
            auto loud = 0, periodic = 0, many = 0;

            for (size_t i = 0; i < frames.size(); i += 8)
            {
                const auto& frame = frames[i];

                if (frame.rms < 0.3 * loudest)
                    continue;

                ++loud;

                if (! frame.voiced)
                {
                    ++many;
                    continue;
                }

                ++periodic;
                const auto hz = 440.0 * std::pow (2.0, (frame.midi - 69.0) / 12.0);

                if (lowHarmonicShareOf (mono, rate, frame.seconds, hz, fft, work) < 0.25)
                    ++many;
            }

            return loud > 0 ? Listened { (double) periodic / loud, (double) many / loud } : Listened {};
        }

        struct Chord
        {
            int root = 0;      // 0 = Do
            bool minor = false;
            bool operator== (const Chord& other) const { return root == other.root && minor == other.minor; }
            bool operator!= (const Chord& other) const { return ! (*this == other); }
        };

        // Le note di ogni battito, per nome (Do, Do#... Si): la somma dello spettro di tutte le ottave
        std::vector<std::array<double, 12>> chromaPerBeat (const std::vector<float>& mono, double rate, double beatsPerSecond)
        {
            juce::dsp::FFT fft (chromaOrder);
            const auto size = fft.getSize();
            std::vector<float> work ((size_t) size * 2);
            const auto beats = (size_t) std::ceil (mono.size() / rate * beatsPerSecond);
            std::vector<std::array<double, 12>> chroma (beats, std::array<double, 12> {});

            for (size_t start = 0; start < mono.size(); start += (size_t) size / 2)
            {
                std::fill (work.begin(), work.end(), 0.0f);

                for (size_t i = 0; i < (size_t) size && start + i < mono.size(); ++i)
                    work[i] = mono[start + i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

                fft.performFrequencyOnlyForwardTransform (work.data(), true);
                const auto beat = (size_t) ((start + (size_t) size / 2) / rate * beatsPerSecond);

                if (beat >= beats)
                    break;

                for (auto bin = (int) (chromaLowHz * size / rate); bin < (int) (chromaHighHz * size / rate); ++bin)
                {
                    const auto midi = 69.0 + 12.0 * std::log2 (bin * rate / size / 440.0);
                    chroma[beat][(size_t) (((int) std::round (midi) % 12 + 12) % 12)] += work[(size_t) bin];
                }
            }

            return chroma;
        }

        // L'accordo maggiore o minore che somiglia di più, se somiglia abbastanza
        std::optional<Chord> chordOf (const std::array<double, 12>& chroma)
        {
            auto length = 0.0;

            for (auto value : chroma)
                length += value * value;

            if (length <= 0.0)
                return std::nullopt;

            Chord best;
            auto bestScore = -1.0;

            for (int root = 0; root < 12; ++root)
            {
                for (auto minor : { false, true })
                {
                    const auto score = (chroma[(size_t) root] + chroma[(size_t) ((root + (minor ? 3 : 4)) % 12)] + chroma[(size_t) ((root + 7) % 12)])
                                       / std::sqrt (3.0 * length);

                    if (score > bestScore)
                    {
                        bestScore = score;
                        best = { root, minor };
                    }
                }
            }

            return bestScore > chordAbove ? std::optional<Chord> (best) : std::nullopt;
        }

        // Le tre note dell'accordo vicine tra loro: il rivolto più vicino a quello prima (le dita si muovono poco),
        // il primo intorno al Do centrale
        std::array<int, 3> voicingOf (const Chord& chord, const std::array<int, 3>* previous)
        {
            const std::array<int, 3> intervals { 0, chord.minor ? 3 : 4, 7 };
            std::array<int, 3> best {};
            auto bestDistance = 1.0e9;

            for (int bass = 48; bass <= 72; ++bass)
            {
                for (int inversion = 0; inversion < 3; ++inversion)
                {
                    if ((bass - chord.root - intervals[(size_t) inversion] + 120) % 12 != 0)
                        continue;

                    std::array<int, 3> notes {};

                    for (int n = 0; n < 3; ++n)
                    {
                        const auto interval = intervals[(size_t) ((inversion + n) % 3)] - intervals[(size_t) inversion];
                        notes[(size_t) n] = bass + (interval + 12) % 12;
                    }

                    auto distance = 0.0;

                    for (int n = 0; n < 3; ++n)
                        distance += previous != nullptr ? std::abs (notes[(size_t) n] - (*previous)[(size_t) n]) : 0.0;

                    distance += previous != nullptr ? 0.0 : std::abs (notes[1] - 60.0);

                    if (distance < bestDistance)
                    {
                        bestDistance = distance;
                        best = notes;
                    }
                }
            }

            return best;
        }
    }

    Guess guess (const AudioSample& sample)
    {
        Guess result;
        const auto mono = monoOf (sample, (int) (analysedSeconds * sample.sampleRate));
        result.noisiness = noisinessOf (mono, sample.sampleRate);

        const auto listened = listenTo (mono, sample.sampleRate);
        result.periodic = listened.periodic;
        result.polyphony = listened.polyphony;

        if (result.noisiness > noisyAbove && result.periodic < periodicAbove)
            result.suggested = Kind::drums;
        else
            result.suggested = listened.polyphony > polyphonicAbove ? Kind::harmony : Kind::melody;

        Analysis::FrameAnalyser analyser (sample.sampleRate, 512);
        analyser.setKeepDetails (true);
        std::vector<Analysis::FrameStats> frames;
        analyser.push (mono.data(), nullptr, (int) mono.size(), frames);
        result.bpm = Analysis::tempoOf (analyser.onsetStrength, analyser.framesPerSecond());
        return result;
    }

    Result harmony (const AudioSample& sample, double bpm)
    {
        Result result;
        result.bpmUsed = juce::jlimit (40.0, 300.0, bpm);
        const auto rate = sample.sampleRate;
        const auto beatsPerSecond = result.bpmUsed / 60.0;
        const auto mono = monoOf (sample, sample.audio.getNumSamples());
        const auto chroma = chromaPerBeat (mono, rate, beatsPerSecond);

        // Un accordo per battito; i battiti quasi muti non hanno accordo
        auto loudest = 0.0;

        for (const auto& beat : chroma)
            loudest = std::max (loudest, std::accumulate (beat.begin(), beat.end(), 0.0));

        std::vector<std::optional<Chord>> chords;

        for (const auto& beat : chroma)
            chords.push_back (std::accumulate (beat.begin(), beat.end(), 0.0) > 0.05 * loudest ? chordOf (beat) : std::nullopt);

        // Un battito solo diverso tra due uguali è un errore (una nota di passaggio): prende l'accordo intorno
        for (size_t i = 1; i + 1 < chords.size(); ++i)
            if (chords[i - 1].has_value() && chords[i - 1] == chords[i + 1] && chords[i] != chords[i - 1])
                chords[i] = chords[i - 1];

        std::optional<std::array<int, 3>> previous;

        for (size_t i = 0; i < chords.size();)
        {
            auto end = i + 1;

            while (end < chords.size() && chords[end] == chords[i])
                ++end;

            if (chords[i].has_value())
            {
                const auto notes = voicingOf (*chords[i], previous.has_value() ? &*previous : nullptr);

                for (auto pitch : notes)
                    result.notes.push_back ({ pitch, (double) i, (double) (end - i), 90 });

                previous = notes;
            }

            i = end;
        }

        const auto beats = mono.size() / rate * beatsPerSecond;
        result.lengthBeats = std::max (4.0, std::ceil ((beats - 0.1) / 4.0) * 4.0);
        return result;
    }

    Clip clipOf (const Result& result, const juce::String& name, double startBeat, bool showInTracker)
    {
        Clip clip;
        clip.id = newClipId();
        clip.name = name.substring (0, 60);
        clip.start = std::floor (std::max (0.0, startBeat) / 4.0) * 4.0; // dall'inizio della battuta
        clip.length = clip.loopLength = result.lengthBeats;
        clip.notes = result.notes;
        clip.showInTracker = showInTracker;
        return clip;
    }

    std::optional<double> pitchNow (const std::vector<float>& mono, double rate)
    {
        auto factor = 1;
        const auto reduced = reducedOf (mono, rate, factor);
        const auto frames = pitchesOf (reduced, rate / factor);
        std::vector<double> heard;

        // Le prime finestre risentono del filtro che riduce il suono: si guarda la seconda metà
        for (size_t i = frames.size() / 2; i < frames.size(); ++i)
            if (frames[i].voiced && frames[i].rms > 0.002) // sotto circa -54 dB: silenzio o fruscio
                heard.push_back (frames[i].midi);

        if (heard.empty() || heard.size() * 2 < frames.size() - frames.size() / 2)
            return std::nullopt;

        return medianOf (heard);
    }

    double bpmOf (const Clip& audioClip)
    {
        const auto seconds = audioClip.audio != nullptr ? audioClip.audio->lengthInSeconds() : 0.0;
        return seconds > 0.0 ? audioClip.loopLength * 60.0 / seconds : 120.0;
    }

    Clip clipOver (const Result& result, const Clip& audioClip, bool showInTracker)
    {
        Clip clip;
        clip.id = newClipId();
        clip.name = audioClip.name;
        clip.start = audioClip.start;
        clip.length = clip.loopLength = audioClip.length;
        clip.showInTracker = showInTracker;

        if (audioClip.loopLength <= 0.0)
            return clip;

        // Una nota del file a f battiti suona nel clip a f - offset, e poi a ogni giro del file
        for (const auto& note : result.notes)
        {
            for (auto t = note.start - audioClip.offset; t < audioClip.length - 1.0e-9; t += audioClip.loopLength)
            {
                if (t < -1.0e-9)
                    continue;

                auto placed = note;
                placed.start = std::max (0.0, t);
                placed.length = std::min (note.length, audioClip.length - placed.start);
                clip.notes.push_back (placed);
            }
        }

        std::sort (clip.notes.begin(), clip.notes.end(), [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
        return clip;
    }
}
