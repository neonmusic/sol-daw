#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "DrumKit.h"
#include "DrumSounds.h"
#include "../AudioSample.h"
#include "../NoteChannel.h"

// Come deve suonare un colpo: lo prepara Sol Drum dai parametri del pad
struct DrumSettings
{
    DrumKit::Sound sound = DrumKit::Sound::none;
    float tuneSemitones = 0.0f; // Tono (per i campioni: semitoni e cent insieme)
    float attackSeconds = 0.0f; // Attacco: il colpo sale da zero in questo tempo
    float decaySeconds = 0.5f;  // dopo questo tempo il colpo è a -40 dB (campioni: al massimo non sfuma)
    float releaseSeconds = -1.0f; // lasciato il tasto sfuma in questo tempo; negativo: "One shot", suona fino alla fine
    float character = 0.5f;     // Punch, Cordiera, Mani, Brillantezza, Salto, Colore: da 0 a 1
    float cutoff = 20000.0f;    // Taglio: filtro passa-basso
    float gain = 1.0f;          // livello del pad (con la forza del tasto)
    float pan = 0.0f;           // da -1 (sinistra) a 1 (destra)
    const DrumSounds::Recipe* recipe = nullptr; // per Sound::synth (vive quanto il programma)

    // Solo per Sound::sample. La voce tiene il campione finché suona: il thread audio non lo libera mai,
    // perché Sol Drum ne tiene sempre una copia sul thread della finestra.
    std::shared_ptr<const AudioSample> sample;
    bool reverse = false;           // Al contrario (solo i campioni)

    // Inizio e Fine, da 0 a 1 del campione o del colpo intero di un suono fatto dal codice (naturalSeconds)
    float start = 0.0f, end = 1.0f;
    float fadeOutSeconds = 0.0f;    // sfuma fino a zero prima della Fine (al minimo 2 ms, niente "clic")

    double bpm = 120.0;             // il tempo del brano: le modulazioni con SYNC lo seguono
};

// Un colpo di batteria. I suoni 808 sono creati dal codice:
// Cassa: sinusoide che scende di tono, con lo schiocco iniziale. Rullante e clap: toni e rumore filtrato.
// Charleston e piatto: sei onde quadre "metalliche" filtrate, come nella 808 vera. Tom: sinusoide che scende.
// Campanaccio: due quadre filtrate. Claves e rimshot: toni brevissimi. Gli altri suoni seguono la loro ricetta
// (DrumSounds::Recipe): tono che scende, secondo tono, rumore filtrato, metallo, schiocco, mani, gate.
// Un campione invece si legge dal file, in stereo, da Inizio a Fine (o al contrario), più alto o più basso.
// I suoni di ENGINE possono anche allargarsi (Width: rumore, mani e metallo ai lati, sciolti da tre filtri passa-tutto,
// e in mono il suono non cambia), passare dal pettine (un'eco cortissima che risuona), muovere le manopole con le due
// modulazioni (LFO ed ENV) e mandare una parte del colpo allo Space del pad.
class DrumVoice
{
public:
    void start (const DrumSettings& newSettings, int padIndex, double newSampleRate, juce::uint32 seed);
    void choke();   // un altro pad del gruppo: si spegne in 5 ms
    void release(); // il tasto è stato lasciato: sfuma in Release (niente, se è "One shot")
    void stop();

    bool isActive() const { return active; }
    int getPad() const    { return pad; }

    // V nel Tracker: il volume del colpo scivola verso amount (1 = com'è partito)
    void setPressure (float amount) { pressureTarget = juce::jlimit (0.0f, 4.0f, amount); }

    // U e D nel Tracker: l'altezza si sposta di tanti semitoni da com'è partito (scivola, a blocchi)
    void setBend (float semitones) { bendTarget = std::pow (2.0f, juce::jlimit (-48.0f, 48.0f, semitones) / 12.0f); }

    // X nel Tracker: il colpo sporco, a pochi bit e con i campioni tenuti (0 pulito, 1 sporchissimo)
    void setCrush (float amount) { crusher.reset (amount); }

    // B nel Tracker per un suono fatto dal codice: il colpo già calcolato in buffer (mono, length campioni), suonato
    // dalla fine all'inizio. Il buffer resta di Sol Drum: deve durare finché la voce suona
    void startReversed (const DrumSettings& newSettings, int padIndex, double newSampleRate, const float* buffer, int length);

    // Aggiunge il colpo ai due canali; con lo Space del pad (spaceLeft e spaceRight), anche la parte che va lì
    void render (float* left, float* right, int numSamples, float* spaceLeft = nullptr, float* spaceRight = nullptr);

    // Lo Space del colpo (off se non ne ha): Sol Drum prepara quello del pad
    DrumSounds::Recipe::Space getSpace() const { return settings.sound == DrumKit::Sound::synth ? shaped.space : DrumSounds::Recipe::Space::off; }
    float getSpaceSize() const { return shaped.spaceSize; }

    // Il colpo intero in un buffer mono (per disegnarne la forma); al massimo maxSeconds
    static void renderShape (const DrumSettings& settings, double sampleRate, double maxSeconds, juce::AudioBuffer<float>& out);

    // Quanto dura il colpo intero di un suono fatto dal codice (senza Inizio e Fine): ci si riferiscono le maniglie
    static double naturalSeconds (const DrumSettings& settings);

private:
    // Filtro a variabili di stato: passa-basso, passa-banda, passa-alto dallo stesso calcolo
    struct Filter
    {
        float g = 0.0f, k = 1.4f, ic1 = 0.0f, ic2 = 0.0f;
        float low = 0.0f, band = 0.0f, high = 0.0f;

        void set (double cutoff, double q, double rate);
        void process (float input);
    };

    float next();
    float nextFromRecipe (double t);
    void advanceMods();
    void setColor (float color);
    float comb (std::vector<float>& line, float& damp, float input) const;
    void applyTrim();
    void renderSample (float* left, float* right, int numSamples, float leftGain, float rightGain);
    void renderReversed (float* left, float* right, int numSamples, float leftGain, float rightGain);
    void crush (float& left, float& right) { crusher.process (left, right); }
    float noise();
    static float coefficientFor (double seconds, double rate); // da 1 a 0,01 in quei secondi

    DrumSettings settings;
    double rate = 44100.0;
    bool active = false;
    float pressureNow = 1.0f, pressureTarget = 1.0f; // il volume che scivola (V), a blocchi
    int pad = -1;
    juce::int64 age = 0; // campioni dall'inizio del colpo

    float ratio = 1.0f;                    // Tono come moltiplicatore della frequenza (con la rotella: baseRatio × bend)
    float baseRatio = 1.0f;                // il Tono di quando è partito: il tempo del suono scorre con lui
    float bend = 1.0f, bendTarget = 1.0f;  // U e D: la rotella come moltiplicatore, che scivola
    NoteChannel::Crusher crusher;          // X
    const float* reversedData = nullptr;   // B su un suono fatto dal codice: il colpo in buffer, da leggere al contrario
    int reversedLength = 0;
    double reversedPosition = 0.0;
    float envelope = 1.0f, envelopeCoefficient = 0.0f;
    float shortEnvelope = 1.0f, shortCoefficient = 0.0f; // schiocchi, toni brevi, salti di tono
    float chokeGain = 1.0f, chokeStep = 0.0f;
    float attackGain = 1.0f, attackStep = 0.0f;
    bool decays = true; // un campione con il Decadimento al massimo non sfuma
    juce::int64 endAge = -1;  // un suono fatto dal codice e accorciato: dove finisce (-1: quando si spegne da solo)
    double fadeOutSamples = 0.0;
    juce::int64 naturalLength() const; // i campioni del colpo intero, dagli inviluppi appena preparati

    // La ricetta, con la quarta manopola già messa dentro; i suoi inviluppi: il salto di tono e il rumore
    DrumSounds::Recipe shaped;
    float pitchEnvelope = 0.0f, pitchCoefficient = 0.0f;
    float noiseEnvelope = 0.0f, noiseCoefficient = 0.0f;
    float secondEnvelope = 0.0f, secondCoefficient = 0.0f; // Tone 2 con il suo tempo
    float bodySweep = 0.0f, bodySweepCoefficient = 0.0f;    // l'onda WT che si sposta durante il colpo (da 1 a 0)
    float secondSweep = 0.0f, secondSweepCoefficient = 0.0f;
    float postEnvelope = 0.0f, postCoefficient = 0.0f;     // l'inviluppo del filtro di tutto il suono
    float gateGain = 1.0f, gateStep = 0.0f;
    float colorCoefficient = 0.0f, colorState = 0.0f, colorGain = 1.0f; // il colore del rumore (passa-basso o passa-alto a un polo)
    float heldNoise = 0.0f;
    int heldCount = 0;      // il rumore digitale: lo stesso valore per qualche campione
    int postCountdown = 0;  // il filtro di tutto il suono si ricalcola ogni tanto

    // Il campione: dove sta leggendo, di quanto avanza a ogni campione in uscita, dove finisce
    double position = 0.0, step = 1.0, stopAt = 0.0;
    std::array<double, 8> phases {};
    juce::uint32 random = 1;

    // Le modulazioni: dove sono (LFO: la fase; ENV: il livello) e quanto muovono ogni manopola in questo momento
    struct ModState
    {
        double phase = 0.0, increment = 0.0;
        float held = 0.0f, level = 0.0f, attackStep = 1.0f, decayCoefficient = 0.0f;
        bool rising = false;
    };

    bool modulated = false;
    std::array<ModState, 2> modStates;
    std::array<float, DrumSounds::Recipe::Mod::numTargets> modSum {};
    juce::uint32 modRandom = 1;
    int modCountdown = 0;
    float colorNow = 0.0f;

    // Width: la parte ai lati di questo campione, i tre passa-tutto che la sciolgono, il suo filtro
    bool wide = false;
    float sideValue = 0.0f;
    std::vector<float> sideLines = std::vector<float> (3 * 1024, 0.0f); // (fuori dalla voce: Sol Drum ne ha 32)
    std::array<int, 3> sideLengths {}, sideIndex {};
    Filter sidePost;

    // Il pettine (anche per la parte ai lati): la linea, il ritardo in campioni, quanto risuona ancora
    std::vector<float> combLine = std::vector<float> (8192, 0.0f), combSide = std::vector<float> (8192, 0.0f);
    int combIndex = 0;
    double combDelay = 100.0;
    float combDamp = 0.0f, combSideDamp = 0.0f, ringing = 0.0f;

    Filter tone, metalFilter, postFilter, outputFilter, outputFilterRight; // il destro solo per i campioni (stereo)
};
