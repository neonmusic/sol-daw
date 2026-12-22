#include "PitchShifter.h"

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;

    float wrap (float angle) noexcept
    {
        return angle - twoPi * std::round (angle / twoPi);
    }

    // Quality: la misura della finestra (in potenze di 2) e quante finestre si sovrappongono
    constexpr std::array<int, PitchShifter::numQualities> orders { 10, 11, 11, 12 };
    constexpr std::array<int, PitchShifter::numQualities> overlaps { 4, 4, 8, 8 };

    // Mono: la nota più bassa che segue (60 Hz: un Si basso di voce maschile)
    constexpr double lowestHz = 60.0, highestHz = 1000.0;
}

int PitchShifter::latencyFor (Mode which, int q, double rate)
{
    if (which == Mode::mono)
    {
        const auto longest = (int) std::ceil (rate / lowestHz);
        return (int) std::ceil (3.5 * longest) + 64;
    }

    // Una finestra intera: il campione più vecchio della finestra esce quando la finestra è pronta
    q = juce::jlimit (0, numQualities - 1, q);
    return 1 << orders[(size_t) q];
}

void PitchShifter::prepare (double newSampleRate, int)
{
    sampleRate = newSampleRate;

    for (size_t i = 0; i < ffts.size(); ++i)
        ffts[i] = std::make_unique<juce::dsp::FFT> (10 + (int) i);

    window.assign (maxSize, 0.0f);

    for (auto* buffers : { &inFifo, &outFifo, &accumulator })
        for (auto& b : *buffers)
            b.assign (maxSize, 0.0f);

    for (auto* buffers : { &spectrum, &shifted })
        for (auto& b : *buffers)
            b.assign (2 * maxSize, 0.0f);

    for (auto* values : { &magnitude, &phase, &previousPhase, &previousMagnitude, &trueFrequency, &synthesisPhase, &nextSynthesisPhase, &envelope })
        values->assign (maxSize / 2 + 1, 0.0f);

    cepstrum.assign (2 * maxSize, 0.0f);
    peaks.reserve (maxSize / 2);
    regionOut.assign (maxSize / 2 + 1, -1);
    nextRegionOut.assign (maxSize / 2 + 1, -1);

    for (auto* buffers : { &history, &output })
        for (auto& b : *buffers)
            b.assign (monoRing, 0.0f);

    mid.assign (monoRing, 0.0f);
    decimated.assign (4096, 0.0f);
    marks.reserve (1024);
    markPeriods.reserve (1024);
    minPeriod = (int) (sampleRate / highestHz);
    maxPeriod = (int) std::ceil (sampleRate / lowestHz);
    fixedPeriod = (float) (sampleRate * 0.005);

    const auto keepMode = mode;
    const auto keepQuality = quality;
    latency = -1; // configure ricalcola tutto
    mode = keepMode;
    quality = keepQuality;
    configure (keepMode, keepQuality);
}

void PitchShifter::configure (Mode newMode, int newQuality)
{
    newQuality = juce::jlimit (0, numQualities - 1, newQuality);

    if (newMode == mode && newQuality == quality && latency >= 0)
        return;

    mode = newMode;
    quality = newQuality;
    size = 1 << orders[(size_t) quality];
    hop = size / overlaps[(size_t) quality];
    fft = ffts[(size_t) (orders[(size_t) quality] - 10)].get();

    for (int n = 0; n < size; ++n)
        window[(size_t) n] = 0.5f - 0.5f * std::cos (twoPi * (float) n / (float) size);

    // Finestra prima e dopo: le finestre sovrapposte sommano 3/8 della misura diviso il passo
    scale = (float) hop / (0.375f * (float) size);
    monoLatency = latencyFor (Mode::mono, 0, sampleRate);
    latency = latencyFor (mode, quality, sampleRate);
    reset();
}

void PitchShifter::reset()
{
    for (auto* buffers : { &inFifo, &outFifo, &accumulator, &spectrum, &shifted, &history, &output })
        for (auto& b : *buffers)
            std::fill (b.begin(), b.end(), 0.0f);

    for (auto* values : { &previousPhase, &previousMagnitude, &synthesisPhase })
        std::fill (values->begin(), values->end(), 0.0f);

    std::fill (regionOut.begin(), regionOut.end(), -1);
    std::fill (mid.begin(), mid.end(), 0.0f);
    rover = size - hop;
    havePrevious = false;

    written = nextMark = nextSynthesis = 0;
    marks.clear();
    markPeriods.clear();
    period = fixedPeriod;
    voiced = false;
    detectCountdown = 0;
}

void PitchShifter::process (float* left, float* right, int numSamples, float ratio, float formantRatio) noexcept
{
    if (mode == Mode::mono)
    {
        processMono (left, right, numSamples, ratio, formantRatio);
        return;
    }

    const std::array<float*, 2> data { left, right };
    const auto delay = size - hop;

    for (int i = 0; i < numSamples; ++i)
    {
        for (size_t c = 0; c < 2; ++c)
        {
            inFifo[c][(size_t) rover] = data[c][i];
            data[c][i] = outFifo[c][(size_t) (rover - delay)];
        }

        if (++rover >= size)
        {
            rover = delay;
            processFrame (ratio, formantRatio);
        }
    }
}

//==============================================================================
// Poly: una finestra

void PitchShifter::processFrame (float ratio, float formantRatio) noexcept
{
    const auto bins = size / 2 + 1;
    bypassed = std::abs (ratio - 1.0f) < 1.0e-4f && std::abs (formantRatio - 1.0f) < 1.0e-4f;

    if (bypassed)
    {
        // Nota e formanti fermi: il suono passa identico (solo in ritardo), senza toccare le fasi
        for (size_t c = 0; c < 2; ++c)
            for (int n = 0; n < size; ++n)
                accumulator[c][(size_t) n] += inFifo[c][(size_t) n] * window[(size_t) n] * window[(size_t) n] * scale;

        havePrevious = false;
    }
    else
    {
        for (size_t c = 0; c < 2; ++c)
        {
            auto& s = spectrum[c];

            for (int n = 0; n < size; ++n)
                s[(size_t) n] = inFifo[c][(size_t) n] * window[(size_t) n];

            std::fill (s.begin() + size, s.begin() + 2 * size, 0.0f);
            fft->performRealOnlyForwardTransform (s.data(), true);
            std::fill (shifted[c].begin(), shifted[c].begin() + 2 * size, 0.0f);
        }

        // Il centro (L+R): ampiezze, fasi, la frequenza vera di ogni bin, se è un attacco
        auto loudest = 0.0f, rise = 0.0f, total = 0.0f, before = 0.0f;

        for (int k = 0; k < bins; ++k)
        {
            const auto re = 0.5f * (spectrum[0][(size_t) (2 * k)] + spectrum[1][(size_t) (2 * k)]);
            const auto im = 0.5f * (spectrum[0][(size_t) (2 * k + 1)] + spectrum[1][(size_t) (2 * k + 1)]);
            magnitude[(size_t) k] = std::sqrt (re * re + im * im);
            phase[(size_t) k] = std::atan2 (im, re);
            const auto expected = twoPi * (float) k / (float) size;
            trueFrequency[(size_t) k] = havePrevious ? expected + wrap (phase[(size_t) k] - previousPhase[(size_t) k] - expected * (float) hop) / (float) hop
                                                     : expected;
            loudest = std::max (loudest, magnitude[(size_t) k]);
            rise += std::max (0.0f, magnitude[(size_t) k] - previousMagnitude[(size_t) k]);
            total += magnitude[(size_t) k];
            before += previousMagnitude[(size_t) k];
        }

        // Un attacco: tanto di nuovo nello spettro E il volume che sale (i battimenti di due note vicine cambiano lo
        // spettro ma non il volume: lì le fasi devono continuare)
        const auto attack = ! havePrevious || (total > 1.0e-6f && rise > 0.3f * total && total > 1.4f * before);

        // I picchi
        peaks.clear();
        const auto floor = std::max (loudest * 1.0e-4f, 1.0e-9f);

        for (int k = 1; k < bins - 1; ++k)
        {
            const auto m = magnitude[(size_t) k];

            // Basta essere più alto dei due vicini: due note di un accordo basso possono stare a soli 2 bin
            if (m > floor && m > magnitude[(size_t) (k - 1)] && m >= magnitude[(size_t) (k + 1)])
                peaks.push_back (k);
        }

        const auto withFormants = std::abs (formantRatio - ratio) > 1.0e-3f;

        if (withFormants && ! peaks.empty())
            computeEnvelope();

        std::fill (nextRegionOut.begin(), nextRegionOut.begin() + bins, -1);

        for (size_t p = 0; p < peaks.size(); ++p)
        {
            const auto peak = peaks[p];
            const auto start = p == 0 ? 0 : (peaks[p - 1] + peak + 1) / 2;
            const auto end = p + 1 == peaks.size() ? bins : (peak + peaks[p + 1] + 1) / 2;

            // La regione va dove deve andare il suo picco, e la sua fase continua da dove era (sugli attacchi riparte)
            const auto target = trueFrequency[(size_t) peak] * ratio;
            const auto targetBin = juce::roundToInt (target * (float) size / twoPi);
            const auto shift = targetBin - peak;
            const auto previous = regionOut[(size_t) peak];
            const auto newPhase = attack || previous < 0 ? phase[(size_t) peak]
                                                         : synthesisPhase[(size_t) previous] + (float) hop * target;

            if (targetBin >= 0 && targetBin < bins)
                nextSynthesisPhase[(size_t) targetBin] = newPhase;

            const auto turn = newPhase - phase[(size_t) peak];
            const auto cosTurn = std::cos (turn), sinTurn = std::sin (turn);

            for (int k = start; k < end; ++k)
            {
                const auto j = k + shift;

                if (j < 0 || j >= bins)
                    continue;

                nextRegionOut[(size_t) k] = targetBin;
                auto factor = 1.0f;

                if (withFormants)
                    factor = juce::jlimit (0.01f, 16.0f, envelopeAt ((float) j / formantRatio) / std::max (envelope[(size_t) k], 1.0e-9f));

                for (size_t c = 0; c < 2; ++c)
                {
                    const auto re = spectrum[c][(size_t) (2 * k)], im = spectrum[c][(size_t) (2 * k + 1)];
                    shifted[c][(size_t) (2 * j)] += factor * (re * cosTurn - im * sinTurn);
                    shifted[c][(size_t) (2 * j + 1)] += factor * (re * sinTurn + im * cosTurn);
                }
            }
        }

        std::swap (synthesisPhase, nextSynthesisPhase);
        std::swap (regionOut, nextRegionOut);
        std::copy (phase.begin(), phase.begin() + bins, previousPhase.begin());
        std::copy (magnitude.begin(), magnitude.begin() + bins, previousMagnitude.begin());
        havePrevious = true;

        for (size_t c = 0; c < 2; ++c)
        {
            fft->performRealOnlyInverseTransform (shifted[c].data());

            for (int n = 0; n < size; ++n)
                accumulator[c][(size_t) n] += shifted[c][(size_t) n] * window[(size_t) n] * scale;
        }
    }

    for (size_t c = 0; c < 2; ++c)
    {
        auto& a = accumulator[c];
        std::copy (a.begin(), a.begin() + hop, outFifo[c].begin());
        std::copy (a.begin() + hop, a.begin() + size, a.begin());
        std::fill (a.begin() + (size - hop), a.begin() + size, 0.0f);
        std::copy (inFifo[c].begin() + hop, inFifo[c].begin() + size, inFifo[c].begin());
    }
}

// L'inviluppo dello spettro (i formanti): una linea che unisce i picchi (in dB), poi ammorbidita su 150 Hz. Unire i
// picchi, e non fare la media di tutto, conta: un seno o un accordo non hanno "formanti", e la linea resta piatta
void PitchShifter::computeEnvelope() noexcept
{
    const auto bins = size / 2 + 1;
    auto& logs = cepstrum; // memoria di lavoro

    for (int k = 0; k < bins; ++k)
    {
        if (k <= peaks.front())
        {
            logs[(size_t) k] = std::log (magnitude[(size_t) peaks.front()] + 1.0e-9f);
            continue;
        }

        if (k >= peaks.back())
        {
            logs[(size_t) k] = std::log (magnitude[(size_t) peaks.back()] + 1.0e-9f);
            continue;
        }

        const auto next = std::upper_bound (peaks.begin(), peaks.end(), k);
        const auto right = *next, left = *(next - 1);
        const auto t = (float) (k - left) / (float) std::max (1, right - left);
        const auto a = std::log (magnitude[(size_t) left] + 1.0e-9f), b = std::log (magnitude[(size_t) right] + 1.0e-9f);
        logs[(size_t) k] = a + (b - a) * t;
    }

    const auto reach = std::max (1, juce::roundToInt (75.0 * size / sampleRate));
    auto sum = 0.0f;
    auto count = 0;

    for (int k = -reach; k < bins + reach; ++k)
    {
        const auto in = k + reach, out = k - reach - 1;

        if (in < bins)
        {
            sum += logs[(size_t) in];
            ++count;
        }

        if (out >= 0)
        {
            sum -= logs[(size_t) out];
            --count;
        }

        if (k >= 0 && k < bins && count > 0)
            envelope[(size_t) k] = std::exp (sum / (float) count);
    }
}

float PitchShifter::envelopeAt (float bin) const noexcept
{
    const auto last = size / 2;
    bin = juce::jlimit (0.0f, (float) last, bin);
    const auto below = std::min ((int) bin, last - 1);
    const auto t = bin - (float) below;
    return envelope[(size_t) below] + (envelope[(size_t) below + 1] - envelope[(size_t) below]) * t;
}

//==============================================================================
// Mono: i grani sui periodi (PSOLA)

float PitchShifter::detectPeriod() noexcept
{
    constexpr auto mask = monoRing - 1;
    const auto step = std::max (1, juce::roundToInt (sampleRate / 11025.0));
    const auto lowest = std::max (2, minPeriod / step), highest = maxPeriod / step + 1;
    const auto span = highest;                       // quanti campioni si confrontano
    const auto needed = span + highest + 2;

    if ((int) written < needed * step)
        return 0.0f;

    // Il centro, una media ogni "step" campioni (basta per trovare la nota; dopo si rifinisce a campioni pieni)
    auto energy = 0.0f;

    for (int j = 0; j < needed; ++j)
    {
        auto sum = 0.0f;

        for (int s = 0; s < step; ++s)
            sum += mid[(size_t) ((written - (juce::int64) ((needed - j) * step) + s) & mask)];

        decimated[(size_t) j] = sum / (float) step;
        energy += decimated[(size_t) j] * decimated[(size_t) j];
    }

    if (energy / (float) needed < 1.0e-7f)
        return 0.0f;

    // YIN: la differenza fra il suono e se stesso spostato, normalizzata; il primo minimo sotto la soglia
    auto running = 0.0f, best = 1.0e9f;
    auto bestTau = -1;
    std::array<float, 1024> normalised {};

    for (int tau = 1; tau <= highest && tau < (int) normalised.size(); ++tau)
    {
        auto difference = 0.0f;

        for (int j = 0; j < span; ++j)
        {
            const auto d = decimated[(size_t) j] - decimated[(size_t) (j + tau)];
            difference += d * d;
        }

        running += difference;
        normalised[(size_t) tau] = running > 0.0f ? difference * (float) tau / running : 1.0f;

        if (tau >= lowest && tau >= 3 && normalised[(size_t) (tau - 1)] < 0.15f && normalised[(size_t) (tau - 1)] <= normalised[(size_t) tau]
            && normalised[(size_t) (tau - 1)] <= normalised[(size_t) (tau - 2)])
        {
            bestTau = tau - 1;
            best = normalised[(size_t) bestTau];
            break;
        }

        if (tau >= lowest && normalised[(size_t) tau] < best)
        {
            best = normalised[(size_t) tau];
            bestTau = tau;
        }
    }

    if (bestTau < 0 || best > 0.3f)
        return 0.0f;

    // Rifinitura a campioni pieni, intorno a quello trovato, con la parabola
    const auto coarse = bestTau * step;
    const auto window = maxPeriod;
    std::array<float, 64> fine {};
    const auto from = std::max (minPeriod, coarse - step - 1), to = std::min (maxPeriod, coarse + step + 1);

    if (to - from + 1 > (int) fine.size())
        return (float) coarse;

    auto bestFine = 1.0e30f;
    auto bestAt = coarse;

    for (int tau = from; tau <= to; ++tau)
    {
        auto difference = 0.0f;

        for (int j = 0; j < window; ++j)
        {
            const auto d = mid[(size_t) ((written - window - tau + j) & mask)] - mid[(size_t) ((written - window + j) & mask)];
            difference += d * d;
        }

        fine[(size_t) (tau - from)] = difference;

        if (difference < bestFine)
        {
            bestFine = difference;
            bestAt = tau;
        }
    }

    auto refined = (float) bestAt;

    if (bestAt > from && bestAt < to)
    {
        const auto a = fine[(size_t) (bestAt - from - 1)], b = fine[(size_t) (bestAt - from)], c = fine[(size_t) (bestAt - from + 1)];
        const auto curve = a - 2.0f * b + c;

        if (curve > 0.0f)
            refined += 0.5f * (a - c) / curve;
    }

    return refined;
}

void PitchShifter::processMono (float* left, float* right, int numSamples, float ratio, float formantRatio) noexcept
{
    constexpr auto mask = monoRing - 1;
    const std::array<float*, 2> data { left, right };
    const auto squeeze = juce::jlimit (0.5f, 4.0f, formantRatio);  // i grani si stringono (formanti su) o si allargano
    const auto longestGrain = (juce::int64) std::ceil (maxPeriod / 0.5f);
    const auto bypass = std::abs (ratio - 1.0f) < 1.0e-4f && std::abs (formantRatio - 1.0f) < 1.0e-4f;

    for (int i = 0; i < numSamples; ++i)
    {
        for (size_t c = 0; c < 2; ++c)
            history[c][(size_t) (written & mask)] = data[c][i];

        mid[(size_t) (written & mask)] = 0.5f * (data[0][i] + data[1][i]);
        ++written;

        // La nota, ogni 256 campioni
        if (--detectCountdown <= 0)
        {
            detectCountdown = 256;
            const auto found = detectPeriod();
            voiced = found > 0.0f;

            if (voiced)
                period = found;
        }

        // I periodi veri (i segni): un periodo dopo l'altro, ognuno spostato sul picco più vicino del suono
        while (nextMark <= written - maxPeriod)
        {
            const auto length = voiced ? period : fixedPeriod;
            auto at = nextMark;

            // Sulla nota: il picco del periodo (poco spostamento). Senza nota: il punto più forte, così un colpo
            // sta al centro del suo grano e non si ripete prima
            const auto reach = (juce::int64) (length / (voiced ? 8.0f : 2.0f));
            auto best = -1.0f;

            for (auto n = nextMark - reach; n <= nextMark + reach; ++n)
            {
                const auto value = voiced ? mid[(size_t) (n & mask)] : std::abs (mid[(size_t) (n & mask)]);

                if (value > best)
                {
                    best = value;
                    at = n;
                }
            }

            if (! marks.empty())
                at = std::max (at, marks.back() + (juce::int64) (length * 0.5f));

            if (marks.size() >= 1000)
            {
                marks.erase (marks.begin(), marks.begin() + 500);
                markPeriods.erase (markPeriods.begin(), markPeriods.begin() + 500);
            }

            marks.push_back (at);
            markPeriods.push_back (length);
            nextMark = at + (juce::int64) std::max (1.0f, std::round (length));
        }

        // I grani: si mettono un po' prima di quando escono (un grano è lungo due periodi)
        const auto now = written - 1 - monoLatency; // il campione appena entrato è written - 1

        while (! bypass && ! marks.empty() && nextSynthesis <= now + longestGrain)
        {
            // Il segno più vicino
            auto chosen = marks.size() - 1;

            for (size_t m = 0; m < marks.size(); ++m)
                if (marks[m] >= nextSynthesis)
                {
                    chosen = (m > 0 && nextSynthesis - marks[m - 1] < marks[m] - nextSynthesis) ? m - 1 : m;
                    break;
                }

            const auto centre = marks[chosen];
            const auto length = markPeriods[chosen];
            const auto half = length / squeeze;                        // mezzo grano, in uscita
            const auto gain = std::min (1.0f, squeeze / ratio);       // i grani sovrapposti sommano
            const auto reach = (int) std::floor (half);

            for (int n = -reach; n <= reach; ++n)
            {
                const auto source = (double) centre + (double) n * squeeze;
                const auto whole = (juce::int64) std::floor (source);
                const auto t = (float) (source - (double) whole);
                const auto shape = gain * (0.5f + 0.5f * std::cos (pi * (float) n / half));
                const auto at = (size_t) ((nextSynthesis + n) & mask);

                for (size_t c = 0; c < 2; ++c)
                {
                    const auto a = history[c][(size_t) (whole & mask)], b = history[c][(size_t) ((whole + 1) & mask)];
                    output[c][at] += shape * (a + (b - a) * t);
                }
            }

            nextSynthesis += (juce::int64) std::max (1.0f, std::round (length / ratio));
        }

        // Quello che esce adesso
        for (size_t c = 0; c < 2; ++c)
        {
            if (bypass)
            {
                data[c][i] = history[c][(size_t) (now & mask)];
            }
            else
            {
                auto& slot = output[c][(size_t) (now & mask)];
                data[c][i] = slot;
                slot = 0.0f;
            }
        }

        if (bypass)
            nextSynthesis = std::max (nextSynthesis, now + longestGrain);
    }

    while (marks.size() > 2 && marks[1] < written - 8 * maxPeriod)
    {
        marks.erase (marks.begin());
        markPeriods.erase (markPeriods.begin());
    }
}
