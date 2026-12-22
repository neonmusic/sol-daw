#include "Analysis.h"
#include <juce_dsp/juce_dsp.h>

namespace Analysis
{
    namespace
    {
        constexpr int fftOrder = 11;
        constexpr int fftSize = 1 << fftOrder; // 2048
        constexpr double keyLowHz = 100.0, keyHighHz = 4000.0;
        constexpr double detailSeconds = 180.0; // tempo e tonalità: bastano i primi 3 minuti

        // Quanto pesa ogni nota in una tonalità maggiore e minore (Krumhansl e Kessler), dalla tonica in su
        constexpr std::array<double, 12> majorProfile { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        constexpr std::array<double, 12> minorProfile { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

        double correlation (const std::array<double, 12>& a, const std::array<double, 12>& profile, int rotation)
        {
            auto meanA = 0.0, meanB = 0.0;

            for (int i = 0; i < 12; ++i)
            {
                meanA += a[(size_t) i];
                meanB += profile[(size_t) i];
            }

            meanA /= 12.0;
            meanB /= 12.0;
            auto top = 0.0, sumA = 0.0, sumB = 0.0;

            for (int i = 0; i < 12; ++i)
            {
                const auto x = a[(size_t) ((i + rotation) % 12)] - meanA;
                const auto y = profile[(size_t) i] - meanB;
                top += x * y;
                sumA += x * x;
                sumB += y * y;
            }

            return sumA > 0.0 && sumB > 0.0 ? top / std::sqrt (sumA * sumB) : 0.0;
        }
    }

    struct FrameAnalyser::Fft
    {
        juce::dsp::FFT transform { fftOrder };
    };

    FrameAnalyser::FrameAnalyser (double rate, int hop)
        : fft (std::make_unique<Fft>()), sampleRate (rate), hopSize (std::max (1, hop)),
          leftHistory ((size_t) fftSize), rightHistory ((size_t) fftSize),
          window ((size_t) fftSize), work ((size_t) fftSize * 2), previousMagnitudes ((size_t) fftSize / 2 + 1),
          bandOfBin ((size_t) fftSize / 2 + 1, -1), pitchClassOfBin ((size_t) fftSize / 2 + 1, -1)
    {
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);

        for (int bin = 1; bin <= fftSize / 2; ++bin)
        {
            const auto frequency = bin * sampleRate / fftSize;

            for (int band = 0; band < numBands; ++band)
                if (frequency >= bandEdges[(size_t) band] && frequency < bandEdges[(size_t) band + 1])
                    bandOfBin[(size_t) bin] = band;

            if (frequency >= keyLowHz && frequency <= keyHighHz)
            {
                const auto midi = (int) std::round (69.0 + 12.0 * std::log2 (frequency / 440.0));
                pitchClassOfBin[(size_t) bin] = ((midi % 12) + 12) % 12;
            }
        }
    }

    FrameAnalyser::~FrameAnalyser() = default;

    void FrameAnalyser::push (const float* left, const float* right, int numSamples, std::vector<FrameStats>& out)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto position = filled % fftSize;
            leftHistory[(size_t) position] = left[i];
            rightHistory[(size_t) position] = right != nullptr ? right[i] : left[i];
            ++filled;
            ++sinceLastFrame;

            if (filled >= fftSize && sinceLastFrame >= hopSize)
            {
                analyseFrame (out);
                sinceLastFrame = 0;
            }
        }
    }

    void FrameAnalyser::analyseFrame (std::vector<FrameStats>& out)
    {
        FrameStats stats;
        const auto oldest = filled % fftSize; // la storia gira: il più vecchio è dove si scriverà il prossimo
        std::fill (work.begin(), work.end(), 0.0f);

        for (int i = 0; i < fftSize; ++i)
        {
            const auto index = (size_t) ((oldest + i) % fftSize);
            const auto l = leftHistory[index], r = rightHistory[index];
            const auto mid = 0.5f * (l + r), side = 0.5f * (l - r);
            work[(size_t) i] = mid * window[(size_t) i];
            stats.mid += (double) mid * mid;
            stats.side += (double) side * side;

            if (i >= fftSize - hopSize)
                stats.peak = std::max ({ stats.peak, std::abs (l), std::abs (r) });
        }

        fft->transform.performFrequencyOnlyForwardTransform (work.data(), true);

        std::array<double, 12> frameChroma {};
        auto flux = 0.0f;

        for (int bin = 1; bin <= fftSize / 2; ++bin)
        {
            const auto magnitude = work[(size_t) bin] / (float) fftSize;

            if (const auto band = bandOfBin[(size_t) bin]; band >= 0)
                stats.bands[(size_t) band] += (double) magnitude * magnitude;

            if (keepDetails)
            {
                const auto compressed = std::log1p (1000.0f * magnitude);
                flux += std::max (0.0f, compressed - previousMagnitudes[(size_t) bin]);
                previousMagnitudes[(size_t) bin] = compressed;

                if (const auto pitchClass = pitchClassOfBin[(size_t) bin]; pitchClass >= 0)
                    frameChroma[(size_t) pitchClass] += magnitude;
            }
        }

        if (keepDetails)
        {
            onsetStrength.push_back (flux);

            // Ogni finestra con del suono pesa uguale: i pezzi forti non coprono quelli piani
            auto total = 0.0;

            for (auto value : frameChroma)
                total += value;

            if (total > 1.0e-6)
                for (int i = 0; i < 12; ++i)
                    chroma[(size_t) i] += frameChroma[(size_t) i] / total;
        }

        out.push_back (stats);
    }

    Balance summarise (const std::vector<FrameStats>& frames, size_t from, size_t to)
    {
        Balance balance;
        std::array<double, numBands> bands {};
        auto mid = 0.0, side = 0.0;
        auto peak = 0.0f;
        to = std::min (to, frames.size());

        for (auto i = from; i < to; ++i)
        {
            for (int band = 0; band < numBands; ++band)
                bands[(size_t) band] += frames[i].bands[(size_t) band];

            mid += frames[i].mid;
            side += frames[i].side;
            peak = std::max (peak, frames[i].peak);
        }

        auto total = 0.0;

        for (auto value : bands)
            total += value;

        if (total <= 1.0e-12 || mid + side <= 1.0e-12)
            return balance;

        for (int band = 0; band < numBands; ++band)
            balance.bandsDb[(size_t) band] = std::max (-60.0, 10.0 * std::log10 (std::max (bands[(size_t) band], 1.0e-30) / total));

        balance.width = side / (mid + side);
        balance.peakDb = peak > 0.0f ? 20.0 * std::log10 ((double) peak) : -100.0;
        balance.valid = true;
        return balance;
    }

    juce::String keyName (const Key& key)
    {
        static const std::array<const char*, 12> names { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String (names[(size_t) juce::jlimit (0, 11, key.tonic)]) + (key.minor ? " minor" : " major");
    }

    std::optional<Key> keyOfChroma (const std::array<double, 12>& chroma)
    {
        auto total = 0.0;

        for (auto value : chroma)
            total += value;

        if (total <= 1.0e-9)
            return std::nullopt;

        Key best;
        auto bestScore = -2.0, secondScore = -2.0;

        for (int tonic = 0; tonic < 12; ++tonic)
        {
            for (auto minor : { false, true })
            {
                const auto score = correlation (chroma, minor ? minorProfile : majorProfile, tonic);

                if (score > bestScore)
                {
                    secondScore = bestScore;
                    bestScore = score;
                    best = { tonic, minor, 0.0 };
                }
                else if (score > secondScore)
                {
                    secondScore = score;
                }
            }
        }

        best.confidence = bestScore - secondScore;
        return best;
    }

    std::optional<Key> keyOfNotes (const std::vector<const NoteList*>& noteLists)
    {
        std::array<double, 12> histogram {};

        for (const auto* notes : noteLists)
            for (const auto& note : *notes)
                histogram[(size_t) (((note.pitch % 12) + 12) % 12)] += note.length;

        return keyOfChroma (histogram);
    }

    std::optional<double> tempoOf (const std::vector<float>& onsetStrength, double framesPerSecond)
    {
        const auto count = (int) onsetStrength.size();

        if (count < (int) (framesPerSecond * 5.0))
            return std::nullopt;

        // Si toglie la media dei dintorni (mezzo secondo): restano le salite improvvise
        const auto half = std::max (1, (int) (framesPerSecond * 0.25));
        std::vector<double> peaks ((size_t) count);
        auto running = 0.0;
        auto runningCount = 0;
        auto low = 0, high = 0;

        for (int i = 0; i < count; ++i)
        {
            while (high < count && high <= i + half) { running += onsetStrength[(size_t) high++]; ++runningCount; }
            while (low < i - half)                   { running -= onsetStrength[(size_t) low++];  --runningCount; }

            peaks[(size_t) i] = std::max (0.0, (double) onsetStrength[(size_t) i] - running / std::max (1, runningCount));
        }

        // Quanto il ritmo somiglia a se stesso spostato di "lag" finestre
        const auto minimumLag = std::max (2, (int) std::floor (framesPerSecond * 60.0 / 200.0));
        const auto maximumLag = std::min (count / 2, (int) std::ceil (framesPerSecond * 60.0 / 60.0));

        if (maximumLag <= minimumLag + 2)
            return std::nullopt;

        auto energy = 0.0;

        for (auto value : peaks)
            energy += value * value;

        if (energy <= 1.0e-12)
            return std::nullopt;

        // Fino al doppio del ritardo più lungo: serve per sentire anche il "battito sopra" (vedi sotto)
        const auto lastLag = std::min (count - 1, maximumLag * 2 + 1);
        std::vector<double> similarity ((size_t) lastLag + 1, 0.0);

        for (int lag = minimumLag - 1; lag <= lastLag; ++lag)
        {
            auto sum = 0.0;

            for (int i = 0; i + lag < count; ++i)
                sum += peaks[(size_t) i] * peaks[(size_t) (i + lag)];

            similarity[(size_t) lag] = sum / (count - lag) / (energy / count);
        }

        // I tempi vicini a 120 sono un po' preferiti: tra 64 e 128 di solito è 128. E un battito vero si
        // ripete anche al doppio: così i charleston in levare non fanno sembrare il brano veloce il doppio
        auto bestLag = -1;
        auto bestScore = 0.0;

        for (int lag = minimumLag; lag <= maximumLag; ++lag)
        {
            const auto bpm = 60.0 * framesPerSecond / lag;
            const auto preference = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0), 2.0));
            const auto twice = lag * 2 <= lastLag ? similarity[(size_t) lag * 2] : similarity[(size_t) lag];
            const auto score = (similarity[(size_t) lag] + 0.5 * twice) * preference;

            if (score > bestScore)
            {
                bestScore = score;
                bestLag = lag;
            }
        }

        if (bestLag < 0 || similarity[(size_t) bestLag] < 0.1)
            return std::nullopt; // nessun ritmo chiaro

        // Tra una finestra e l'altra: la parabola che passa per i tre punti
        const auto before = similarity[(size_t) bestLag - 1], at = similarity[(size_t) bestLag], after = similarity[(size_t) bestLag + 1];
        const auto bend = before - 2.0 * at + after;
        const auto shift = std::abs (bend) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (before - after) / bend) : 0.0;
        return 60.0 * framesPerSecond / (bestLag + shift);
    }

    juce::String widthName (double width)
    {
        return width < 0.03 ? "mono" : width < 0.10 ? "narrow" : width < 0.22 ? "medium" : "wide";
    }

    juce::String dynamicsName (double peakToLoudness)
    {
        return peakToLoudness < 8.0 ? "very compressed" : peakToLoudness < 11.0 ? "compressed"
             : peakToLoudness < 14.0 ? "medium" : "open";
    }

    Measures measureReference (const juce::AudioBuffer<float>& audio, double sampleRate, const std::function<bool()>& shouldStop)
    {
        Measures measures;

        if (audio.getNumChannels() == 0 || sampleRate <= 0.0)
            return measures;

        FrameAnalyser analyser (sampleRate, 512);
        analyser.setKeepDetails (true);
        std::vector<FrameStats> frames;
        const auto* left = audio.getReadPointer (0);
        const auto* right = audio.getReadPointer (std::min (1, audio.getNumChannels() - 1));
        const auto detailSamples = (int) (detailSeconds * sampleRate);
        constexpr int chunk = 16384;

        for (int start = 0; start < audio.getNumSamples(); start += chunk)
        {
            if (shouldStop != nullptr && shouldStop())
                return measures;

            if (start >= detailSamples)
                analyser.setKeepDetails (false);

            analyser.push (left + start, right + start, std::min (chunk, audio.getNumSamples() - start), frames);
        }

        measures.balance = summarise (frames);
        measures.bpm = tempoOf (analyser.onsetStrength, analyser.framesPerSecond());
        measures.key = keyOfChroma (analyser.chroma);
        return measures;
    }

    Capture::Capture() : ring (2, capacity)
    {
        ring.clear();
    }

    void Capture::write (const juce::AudioBuffer<float>& buffer, int numSamples)
    {
        const auto count = std::min (numSamples, fifo.getFreeSpace()); // piena: il resto si perde
        const auto scope = fifo.write (count);
        const auto sides = std::min (buffer.getNumChannels(), 2);

        if (sides == 0)
            return;

        for (int channel = 0; channel < 2; ++channel)
        {
            const auto source = std::min (channel, sides - 1);

            if (scope.blockSize1 > 0)
                ring.copyFrom (channel, scope.startIndex1, buffer, source, 0, scope.blockSize1);

            if (scope.blockSize2 > 0)
                ring.copyFrom (channel, scope.startIndex2, buffer, source, scope.blockSize1, scope.blockSize2);
        }
    }

    int Capture::read (std::vector<float>& left, std::vector<float>& right)
    {
        const auto scope = fifo.read (fifo.getNumReady());
        left.clear();
        right.clear();

        for (auto [start, size] : { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        {
            left.insert (left.end(), ring.getReadPointer (0) + start, ring.getReadPointer (0) + start + size);
            right.insert (right.end(), ring.getReadPointer (1) + start, ring.getReadPointer (1) + start + size);
        }

        return (int) left.size();
    }
}
