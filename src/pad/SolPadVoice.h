#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Come suona Sol Pad adesso: il processore lo riempie dai parametri (e dagli LFO) ogni 32 campioni
struct PadSettings
{
    // A · WAVE: una tabella d'onda (Position sceglie la forma; Sweep la fa scorrere da sola durante la nota, in Time
    // secondi; Warp la piega, più chiara)
    struct Wave
    {
        bool on = true;
        float level = 0.8f, pan = 0.0f;
        int octave = 0;
        float semitones = 0.0f, cents = 0.0f;
        int table = 0;
        float position = 0.3f, sweep = 0.3f, sweepTime = 8.0f, warp = 0.0f;
    };

    // B · ANALOG: le onde dei synth di una volta, un po' instabili (Drift: ogni copia ondeggia per conto suo)
    struct Analog
    {
        bool on = true;
        float level = 0.5f, pan = 0.0f;
        int octave = 0;
        float semitones = 0.0f, cents = 0.0f;
        int shape = 0; // 0 saw, 1 square, 2 triangle, 3 sine, 4 saw + square
        float pulse = 0.5f, drift = 0.35f;
    };

    // C · TEXTURE: l'aria intorno (respiro, vento, nastro, pioggia, mare); Tone più scuro o più chiaro, Motion quanto si
    // muove, Key quanto il respiro segue la nota
    struct Texture
    {
        bool on = true;
        float level = 0.25f, pan = 0.0f;
        int type = 0; // 0 Breath, 1 Wind, 2 Tape, 3 Rain, 4 Ocean
        float tone = 0.0f, motion = 0.4f, key = 0.5f;
    };

    // D · DEPTH: il tappeto sotto (una o due ottave giù), con la quinta e il calore
    struct Depth
    {
        bool on = true;
        float level = 0.45f;
        int octave = -1;
        int shape = 0; // 0 sine, 1 triangle, 2 soft square
        float fifth = 0.0f, warmth = 0.2f;
        float sub = 0.0f; // la macro Depth: una sinusoide un'ottava ancora più giù
    };

    Wave wave;
    Analog analog;
    Texture texture;
    Depth depth;
    int solo = 0; // 0 nessuno, 1..4 lo strato che suona da solo

    // Le copie dell'Unison (A e B), quanto stonate e quanto aperte ai lati
    int unison = 5;
    float detune = 0.35f, spread = 0.8f;

    float glide = 0.0f, velocity = 0.5f;

    // Il filtro (0 LP 24 warm, 1 LP 12, 2 HP, 3 BP, 4 Off), aperto dall'inviluppo del volume (Env) e dalle note alte (Key)
    int filterType = 0;
    float cutoff = 2500.0f, resonance = 0.25f, filterEnv = 0.2f, keyTrack = 0.4f;

    juce::ADSR::Parameters amp { 1.2f, 2.0f, 0.8f, 3.0f };

    // Quanto pesa ogni strato nel quadrato BLEND (1 al centro, fino a 2 nell'angolo)
    std::array<float, 4> blend { 1.0f, 1.0f, 1.0f, 1.0f };

    // Quello che muovono gli LFO (da -1 a 1, già moltiplicato per Amount) e la rotella della modulazione
    // In fondo le macro (da EVOLVE e dagli LFO): si aggiungono a quelle girate a mano
    enum class Target { aPosition, aWarp, cutoff, resonance, pitch, blendX, blendY, levelA, levelB, levelC, levelD, pan,
                        detune, pulse, textureTone, volume, shimmer, freeze, space, dark, depth, air };
    static constexpr int numTargets = 22;
    std::array<float, numTargets> mod {};
    float modWheel = 0.0f;

    float moved (Target target) const { return mod[(size_t) target]; }
};

struct SolPadSound final : public juce::SynthesiserSound
{
    bool appliesToNote (int) override    { return true; }
    bool appliesToChannel (int) override { return true; }
};

// Una voce di Sol Pad: i quattro strati (A con le copie dell'Unison lette dalle tabelle, B con le onde PolyBLEP che
// ondeggiano, C il rumore che diventa respiro, vento, nastro, pioggia o mare, D il sub), il filtro (con un po' di
// saturazione morbida prima, il "warm") e l'inviluppo del volume in curva, come quelli analogici. Altezza, glide,
// filtro e livelli si ricalcolano ogni 16 campioni. Niente "tac": la nota entra in 2 ms e una voce fermata di colpo
// sfuma in 3 ms.
class SolPadVoice final : public juce::SynthesiserVoice
{
public:
    static constexpr int maxUnison = 9;
    static constexpr double pitchBendRangeSemitones = 2.0;

    void setSettings (const PadSettings& newSettings);

    // Mono: la prossima nota parte da dove era questa (Glide), e cambia senza ripartire
    void glideTo (int midiNoteNumber);
    double getCurrentNote() const { return currentNote; }
    void setGlideFrom (double note) { glideFrom = note; }
    void setNoteSeed (juce::uint32 seed) { random = seed * 2654435761u + 12345u; }

    bool canPlaySound (juce::SynthesiserSound* sound) override;
    void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition) override;
    void stopNote (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int newPitchWheelValue) override;
    void controllerMoved (int, int) override {}
    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;
    using juce::SynthesiserVoice::renderNextBlock;

private:
    // Filtro a variabili di stato (lo stesso di Sol Synth)
    struct Svf
    {
        float g = 0.0f, k = 1.4f, ic1 = 0.0f, ic2 = 0.0f, low = 0.0f, band = 0.0f, high = 0.0f;
        void set (double cutoff, double q, double rate);
        float process (float input);
        void reset() { ic1 = ic2 = 0.0f; }
    };

    // L'inviluppo in curva di Sol Synth (sale verso un po' più di 1, scende come un condensatore)
    struct Envelope
    {
        enum class Stage { idle, attack, decay, sustain, release };
        Stage stage = Stage::idle;
        float value = 0.0f, attack = 1.0f, decay = 0.0f, release = 0.0f, sustain = 1.0f;

        void set (const juce::ADSR::Parameters& parameters, double rate);
        void noteOn()  { stage = Stage::attack; }
        void noteOff() { if (stage != Stage::idle) stage = Stage::release; }
        void reset()   { stage = Stage::idle; value = 0.0f; }
        bool isActive() const { return stage != Stage::idle; }
        float next();
    };

    void updateControls();
    float nextRandom(); // da -1 a 1
    void textureSample (float& left, float& right);
    float analogSample (double& phase, double increment) const;

    PadSettings settings;
    Envelope ampEnvelope;
    double rate = 44100.0;
    int controlCountdown = 0;

    int noteNumber = 60;
    float velocityGain = 1.0f;
    double bendSemitones = 0.0, currentNote = 60.0, targetNote = 60.0, glideFrom = -1.0, noteSeconds = 0.0;
    int fadeIn = 0, fadeInLength = 96, fadeOut = -1, fadeOutLength = 1;

    // A e B: le copie dell'Unison
    int copies = 1;
    std::array<double, maxUnison> wavePhases {}, waveIncrements {}, analogPhases {}, analogIncrements {};
    std::array<float, maxUnison> copyLeft {}, copyRight {}, drift {}, driftTarget {};
    int waveLevel = 0;
    float wavePosition = 0.0f, warp = 0.0f, pulse = 0.5f;

    // D
    double depthPhase = 0.0, depthIncrement = 0.0, fifthPhase = 0.0, fifthIncrement = 0.0, subPhase = 0.0;

    // C: due rumori (sinistra e destra), i filtri del respiro e del vento, le gocce, il mare
    std::array<Svf, 2> textureBand, textureBand2, dropBand;
    std::array<float, 2> textureLow {}, crackle {};
    std::array<float, 2> dropEnergy {};
    double textureTime = 0.0;
    float windNow = 0.0f, windTarget = 0.0f;
    float textureGainL = 0.0f, textureGainR = 0.0f;

    // I livelli degli strati (già con BLEND, il pan e l'assolo) e il filtro
    float gainA = 0.0f, gainB = 0.0f, gainD = 0.0f;
    std::array<float, 2> panA { 1.0f, 1.0f }, panB { 1.0f, 1.0f };
    std::array<Svf, 4> filters; // due stadi, sinistra e destra
    float volumeNow = 1.0f;
    juce::uint32 random = 0x2545f491u;
};
