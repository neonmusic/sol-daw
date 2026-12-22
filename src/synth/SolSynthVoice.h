#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

enum class Waveform { sine, triangle, saw, square, table }; // table: una tabella d'onda (le stesse di Sol Drum ENGINE)

// Come suona Sol Synth adesso: il processore lo riempie dai parametri a ogni blocco audio
struct SynthSettings
{
    // OSC 1: l'onda (anche WT, con la tabella e la posizione), l'ottava, il volume; Unison: tante copie appena
    // stonate fra loro (Detune) e aperte ai lati (Width): il "supersaw"
    Waveform wave1 = Waveform::saw;
    int table1 = 0;
    float position1 = 0.0f;
    int octave1 = 0;
    float level1 = 1.0f;
    int unison = 1;
    float detune = 0.25f;

    // OSC 2: semitoni e cent sopra OSC 1; SYNC (riparte con OSC 1), RING (moltiplicato per OSC 1), FM (muove OSC 1)
    float level2 = 0.0f;
    Waveform wave2 = Waveform::saw;
    int table2 = 0;
    float position2 = 0.0f;
    float semitones2 = 0.0f, cents2 = 0.0f;
    bool sync = false, ring = false;
    float fm = 0.0f;

    float pulseWidth = 0.5f;          // la quadra di tutti e due
    float sub = 0.0f;                 // un'onda quadra un'ottava (o due) sotto
    int subOctaves = 1;
    float noise = 0.0f, noiseColor = 0.0f;

    // Il filtro (0: niente; 1 LP 24 dB, 2 LP 12 dB, 3 HP, 4 BP), aperto e chiuso dal suo inviluppo (filterEnv, da -1 a 1:
    // sette ottave), più alto sulle note alte (keyTrack). Drive: saturazione dopo il filtro
    int filterType = 0;
    float cutoff = 4000.0f, resonance = 0.2f, filterEnv = 0.0f, keyTrack = 0.5f;
    float drive = 0.0f;

    juce::ADSR::Parameters ampEnvelope { 0.01f, 0.3f, 0.7f, 0.4f };
    juce::ADSR::Parameters filterEnvelope { 0.01f, 0.5f, 0.3f, 0.5f };

    // Le modulazioni: LFO 1 e LFO 2 (un'onda che va su e giù: Rate in Hz o, con SYNC, in note al tempo del brano;
    // RETRIG riparte a ogni nota, se no con SYNC segue la battuta; Delay la fa arrivare piano dopo l'inizio della nota)
    // e MOD ENV (sale in Attack, scende in Decay). Amount da -1 a 1; il bersaglio dice che cosa muovono
    enum class Target { pitch, osc2Pitch, cutoff, resonance, position1, position2, pulseWidth, fm, osc2Level, noise, detune,
                        volume, pan, drive, fold, crush, wow };
    static constexpr int numTargets = 17;

    struct Lfo
    {
        bool on = false;
        int shape = 0;                // 0 seno, 1 triangolo, 2 dente di sega, 3 quadra, 4 S&H (a caso a ogni giro)
        bool sync = false, retrig = true;
        float rate = 2.0f;            // Hz
        double beats = 1.0;           // con SYNC: quanti quarti dura un giro
        float delay = 0.0f;           // secondi per arrivare
        float amount = 0.0f;
        Target target = Target::cutoff;
    };

    struct ModEnvelope
    {
        bool on = false;
        float attack = 0.005f, decay = 1.0f, amount = 0.0f;
        Target target = Target::cutoff;
    };

    std::array<Lfo, 2> lfos;
    ModEnvelope modEnv;
    double bpm = 120.0, ppq = 0.0;    // il tempo del brano all'inizio del blocco (per SYNC)
    bool playing = false;
    std::array<double, 2> freePhases {}; // gli LFO senza RETRIG e senza battuta: dove sono adesso

    // LAB, le cose strane. TUNING: la scala (0 Equal, la solita; 1 Just, gli intervalli puri; 2 Quarter, un tasto un
    // quarto di tono; 3 19-Tone, l'ottava in 19; 4 Slendro e 5 Pelog, ogni tasto va alla nota più vicina di quelle scale;
    // 6 Broken, ogni tasto stonato a modo suo, sempre uguale, quanto dice Spread), contata da Root (0 = C);
    // Drift: ogni nota un po' calante o crescente, diversa ogni volta
    bool tuning = false;
    int scale = 0, root = 0;
    float spread = 0.5f, drift = 0.0f;

    // TAPE: Wow (lento) e Flutter (veloce) fanno ondeggiare l'altezza di tutte le voci insieme, come un nastro che gira
    // storto (tapeTime: i secondi del nastro all'inizio del blocco). Age (il nastro vecchio) lo fa il processore
    bool tape = false;
    float wow = 0.3f, flutter = 0.2f;
    double tapeTime = 0.0;

    // FOLD: l'onda si piega su se stessa (Shape: piegata più da una parte); CRUSH: meno bit e meno campioni
    bool fold = false, crush = false;
    float foldAmount = 0.4f, foldShape = 0.5f, bits = 8.0f, crushRate = 0.3f, crushMix = 1.0f;

    // CHAOS: ogni nota pesca a caso, quanto dice Amount, l'altezza, il filtro, l'onda, il pan; Glitch: ogni tanto la
    // nota salta di un'ottava o di una quinta
    bool chaos = false, chaosPitch = true, chaosCutoff = true, chaosWave = false, chaosPan = false;
    float chaosAmount = 0.3f, glitch = 0.0f;

    // L'altezza di un tasto con la scala di TUNING (in semitoni, come le note MIDI)
    double tunedPitch (int key) const;

    float glide = 0.0f;               // secondi per scivolare da una nota all'altra (Mono e Legato)
    float velocity = 1.0f;            // quanto conta la forza del tasto
    float width = 0.8f;               // quanto si aprono ai lati le copie dell'Unison

    // Un brano di Sol Synth 1 (salvato prima del motore nuovo): con il suono di allora (un'onda e l'inviluppo) si
    // calcola esattamente come allora. Il processore lo mette per gli stati che non dicono "engine"
    bool legacy = false;
    bool isClassic() const;
};

// Suono unico di Sol Synth: risponde a tutte le note e a tutti i canali MIDI.
struct SolSynthSound final : public juce::SynthesiserSound
{
    bool appliesToNote (int) override    { return true; }
    bool appliesToChannel (int) override { return true; }
};

// Una voce: OSC 1 (con le copie dell'Unison), OSC 2, sub e rumore, il filtro con il suo inviluppo, il Drive e
// l'inviluppo del volume. Onde con l'anti-aliasing PolyBLEP (dente di sega e quadra) o lette dalle tabelle.
// I valori che cambiano piano (altezza, glide, filtro) si ricalcolano ogni 16 campioni.
// Niente "tac": le onde partono dove passano per lo zero, con un attimo di dissolvenza (2 ms); una nota che arriva
// mentre la voce suona ancora (Mono, una voce rubata) riprende da dove è (onde, filtro, inviluppi); una voce fermata
// di colpo sfuma in 3 ms.
class SolSynthVoice final : public juce::SynthesiserVoice
{
public:
    static constexpr double pitchBendRangeSemitones = 2.0;
    static constexpr int maxUnison = 7;

    // Chiamata dal processore all'inizio di ogni blocco audio
    void setSettings (const SynthSettings& newSettings);

    // Mono e Legato: la prossima nota parte da dove era questa (glide); Legato cambia nota senza ripartire
    void glideTo (int midiNoteNumber);
    void setGlideFrom (double note) { glideFrom = note; }

    // Il numero della nota che parte (va avanti a ogni nota del synth): da qui pesca Drift e CHAOS
    void setNoteSeed (juce::uint32 seed) { noteSeed = seed; }
    double getCurrentNote() const   { return currentNote; }

    bool canPlaySound (juce::SynthesiserSound* sound) override;
    void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition) override;
    void stopNote (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int newPitchWheelValue) override;
    void controllerMoved (int, int) override {}
    void aftertouchChanged (int newAftertouchValue) override; // V nel Tracker: il volume di questa nota scivola
    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;
    using juce::SynthesiserVoice::renderNextBlock; // la versione a doppia precisione resta quella di JUCE

private:
    // Filtro a variabili di stato (lo stesso di Sol Drum): passa-basso, passa-banda, passa-alto
    struct Filter
    {
        float g = 0.0f, k = 1.4f, ic1 = 0.0f, ic2 = 0.0f, low = 0.0f, band = 0.0f, high = 0.0f;
        void set (double cutoff, double q, double rate);
        float process (float input, int type);
    };

    void updatePhaseIncrement();
    float nextOscillatorSample();
    void updateControls (int sampleInBlock);
    void renderFull (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples);
    float noiseSample();

    // Un inviluppo come quelli analogici: sale in curva verso un po' più di 1 (arriva a 1 in Attack, deciso: il basso
    // resta pieno anche con un po' di Attack), scende e si chiude in curva, come un condensatore (in Decay e in Release
    // fa il 95 % della strada, poi sfuma fino a -60 dB); ripreso a metà riparte da dove è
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

    SynthSettings settings;
    juce::ADSR adsr;                        // Sol Synth 1, come allora
    Envelope ampCurve, filterCurve;         // il motore nuovo
    float levelNow = 0.0f;                  // la forza della nota, che scivola (una nota nuova sulla voce che suona)
    float pressureNow = 1.0f, pressureTarget = 1.0f, startVelocity = 1.0f; // l'aftertouch rispetto alla forza d'inizio
    double bendFromWheel (int wheelValue) const; // i semitoni della rotella: ±2, o ±48 sui canali degli effetti
    int fadeIn = 0, fadeInLength = 96, fadeOut = -1, fadeOutLength = 1;

    int noteNumber = 60;
    double pitchBendSemitones = 0.0;
    double phase = 0.0;          // da 0 a 1
    double phaseIncrement = 0.0; // frequenza / frequenza di campionamento
    float level = 0.0f;

    // Il suono intero: dove sono gli oscillatori, la nota che scivola, il filtro
    std::array<double, maxUnison> unisonPhases {}, unisonIncrements {};
    std::array<float, maxUnison> unisonLeft {}, unisonRight {};
    double phase2 = 0.0, increment2 = 0.0, subPhase = 0.0, subIncrement = 0.0;
    double currentNote = 60.0, targetNote = 60.0, glideFrom = -1.0;
    float glideCoefficient = 0.0f;
    int controlCountdown = 0;
    std::array<Filter, 4> filters;   // due stadi, per sinistra e destra
    juce::uint32 random = 1;
    float colorState = 0.0f, filterLevel = 0.0f;

    // Le modulazioni di questa nota: dove sono gli LFO, l'inviluppo in più, da quanti campioni suona la nota; i valori
    // mossi (ricalcolati ogni 16 campioni) e volume e pan che scivolano da un ricalcolo all'altro
    struct Moved
    {
        float position1 = 0.0f, position2 = 0.0f, pulseWidth = 0.5f, fm = 0.0f, level2 = 0.0f, noise = 0.0f, drive = 0.0f;
        float fold = 0.0f, bits = 16.0f, wow = 0.0f;
    };

    void advanceModulation (int sampleInBlock);
    std::array<double, 2> lfoPhases {};
    std::array<float, 2> lfoHeld {};
    float modEnvLevel = 0.0f;
    bool modEnvRising = false;
    juce::int64 noteAge = 0;
    std::array<float, SynthSettings::numTargets> modulation {};
    Moved moved;
    float volumeNow = 1.0f, volumeTarget = 1.0f, panNow = 0.0f, panTarget = 0.0f;

    // LAB: quanto è stonata questa nota (Drift, CHAOS, Glitch) e gli altri valori pescati da CHAOS; il dado delle note
    // (ogni nota del synth pesca diverso); FOLD (il filtro che toglie la corrente continua) e CRUSH (il
    // campione tenuto)
    void rollNote (int midiNoteNumber);
    float nextRandom();
    double noteOffset = 0.0;
    float chaosOctaves = 0.0f, chaosPosition = 0.0f, chaosPulse = 0.0f, chaosPanning = 0.0f;
    juce::uint32 dice = 0x2545f491u, noteSeed = 1;
    std::array<float, 2> foldIn {}, foldOut {}, held {};
    double crushPhase = 1.0, crushIncrement = 1.0;
};
