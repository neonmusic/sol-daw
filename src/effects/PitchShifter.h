#pragma once

#include <juce_dsp/juce_dsp.h>

// Il cambio d'intonazione di Sol (per Pitch; domani anche per altro). Stereo, in ritardo di getLatency() campioni.
// Due modi:
// - Poly: il phase vocoder "a regioni" (Laroche e Dolson): lo spettro si divide intorno ai picchi, ogni regione si
//   sposta intera alla sua nuova frequenza e ruota la sua fase, così le fasi dentro una regione restano legate
//   (molto meno "metallico" del phase vocoder semplice). Sugli attacchi le fasi ripartono da quelle vere (l'attacco
//   resta secco). Picchi e rotazioni si decidono sul centro (L+R) e valgono per i due lati: l'immagine stereo resta.
//   Quality: la misura della finestra e quante se ne sovrappongono (più grande = più pulito, più ritardo);
// - Mono: per un suono solo (voce, basso, uno strumento): trova la nota (YIN) e taglia il suono in grani di due
//   periodi, centrati sui periodi veri, che rimette più vicini o più lontani (PSOLA). Niente "fasi": la voce resta
//   naturale. Senza nota (consonanti, rumori) i grani sono fissi.
// I formanti (il colore della voce): Keep li tiene dove sono quando la nota si sposta; formantRatio li sposta
// (Poly: l'inviluppo dello spettro, dal cepstrum; Mono: i grani si stringono o si allargano).
class PitchShifter
{
public:
    enum class Mode { poly, mono };
    static constexpr int numQualities = 4;

    void prepare (double sampleRate, int maximumBlockSize);
    void reset();

    // Cambia modo o qualità: se il ritardo cambia, la memoria riparte (un attimo di silenzio)
    void configure (Mode mode, int quality);
    int getLatency() const noexcept { return latency; }
    static int latencyFor (Mode mode, int quality, double sampleRate);

    // ratio: la nota (2 = un'ottava su); formantRatio: dove vanno i formanti rispetto a quelli veri (1 = restano)
    void process (float* left, float* right, int numSamples, float ratio, float formantRatio) noexcept;

private:
    void processFrame (float ratio, float formantRatio) noexcept;
    void computeEnvelope() noexcept;
    float envelopeAt (float bin) const noexcept;

    void processMono (float* left, float* right, int numSamples, float ratio, float formantRatio) noexcept;
    float detectPeriod() noexcept;

    double sampleRate = 44100.0;
    Mode mode = Mode::poly;
    int quality = 1, latency = 0;

    // --- Poly ---
    static constexpr int maxOrder = 12, maxSize = 1 << maxOrder;
    std::array<std::unique_ptr<juce::dsp::FFT>, 3> ffts; // 1024, 2048, 4096
    juce::dsp::FFT* fft = nullptr;
    int size = 2048, hop = 512, rover = 0;
    float scale = 1.0f;
    std::vector<float> window;
    std::array<std::vector<float>, 2> inFifo, outFifo, accumulator, spectrum, shifted;
    std::vector<float> magnitude, phase, previousPhase, previousMagnitude, trueFrequency;
    std::vector<float> synthesisPhase, nextSynthesisPhase, envelope, cepstrum;
    std::vector<int> peaks, regionOut, nextRegionOut;
    bool havePrevious = false, bypassed = true;

    // --- Mono ---
    static constexpr int monoRing = 1 << 15;
    std::array<std::vector<float>, 2> history, output;
    std::vector<float> mid, decimated;
    juce::int64 written = 0, nextMark = 0, nextSynthesis = 0;
    std::vector<juce::int64> marks;
    std::vector<float> markPeriods;
    float period = 0.0f, fixedPeriod = 480.0f;
    bool voiced = false;
    int minPeriod = 48, maxPeriod = 800, detectCountdown = 0, monoLatency = 0;
};
