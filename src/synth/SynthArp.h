#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// L'arpeggiatore di Sol Synth: tieni giù un accordo e lui lo suona una nota alla volta, a tempo del brano (con il brano
// fermo parte dalla prima nota che premi). UP, DOWN, UP/DOWN, RANDOM, PLAYED (nell'ordine in cui le hai premute),
// CHORD (tutte insieme); Octaves le ripete più in alto; Gate quanto dura ogni nota; Swing sposta gli step dispari;
// HOLD le tiene anche quando lasci i tasti (un accordo nuovo sostituisce il vecchio). DRILL, il lato strano: Chance
// (quante note suonano), Ratchet (uno step spezzato in 2-4 colpi), Leap (ogni tanto un'ottava sopra o sotto), Accent
// (alcune note più forti). Riceve le note suonate e restituisce quelle che il synth deve suonare.
struct ArpSettings
{
    bool on = false, hold = false;
    int mode = 0;                     // 0 Up, 1 Down, 2 Up/Down, 3 Random, 4 Played, 5 Chord
    double stepBeats = 0.25;          // quanti quarti dura uno step
    int octaves = 1;
    float gate = 0.6f, swing = 0.0f;
    float chance = 1.0f, ratchet = 0.0f, leap = 0.0f, accent = 0.0f;
};

class SynthArp
{
public:
    struct Rate
    {
        const char* name;
        double beats;
    };

    static const std::vector<Rate>& rates(); // "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"
    static const juce::StringArray& modeNames();

    // songBeat: dove è il brano all'inizio del blocco (in quarti), solo se playing
    void process (const juce::MidiBuffer& input, juce::MidiBuffer& output, int numSamples, double sampleRate, double bpm,
                  bool playing, double songBeat, const ArpSettings& settings);

    // Le note dell'ultimo accordo suonato (o l'ultima nota), per il Render; vuoto se non hai ancora suonato
    juce::Array<int> lastChord() const;

    // Gli ultimi 16 step, dal più vecchio al più nuovo (per la pagina ARP). Uno step: suonato o saltato (Chance),
    // accentato, in quanti colpi (Ratchet), la nota
    struct Step
    {
        bool exists = false, played = false, accent = false;
        int hits = 0, note = 0;
    };

    std::array<Step, 16> recentSteps() const;
    int stepsSoFar() const { return written.load(); }

    // Gli step di un accordo di prova (Do Mi Sol), per disegnare come suona un modo
    static std::vector<std::vector<int>> pattern (const ArpSettings& settings, const juce::Array<int>& chord, int steps);

private:
    struct Held
    {
        int note;
        float velocity;
    };

    struct Pending
    {
        double beat;
        int note;
        float velocity;
        bool on;
    };

    void apply (const juce::MidiMessage& message, const ArpSettings& settings);
    void fireStep (long long step, double beat, const ArpSettings& settings);
    void flush (juce::MidiBuffer& output, int sample);
    std::vector<int> sequence (const ArpSettings& settings) const;
    const juce::Array<Held>& playingNotes (const ArpSettings& settings) const { return settings.hold ? latched : held; }

    juce::Array<Held> held, latched;    // i tasti giù (nell'ordine in cui li hai premuti) e quelli tenuti da HOLD
    std::vector<Pending> pending;
    std::array<int, 128> sounding {};   // le note che l'arpeggiatore ha acceso e non ancora spento
    double freeBeat = 0.0, lastEnd = 0.0;
    bool running = false, wasOn = false, wasPlaying = false;
    int position = 0;                   // dove è nella sequenza
    juce::Random random { 20261211 };

    juce::Array<int> chord;             // l'ultimo accordo, per il Render
    mutable juce::SpinLock chordLock;
    bool chordOpen = false;

    std::array<std::atomic<int>, 16> log {};
    std::atomic<int> written { 0 };
};
