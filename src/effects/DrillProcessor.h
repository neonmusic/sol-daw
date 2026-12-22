#pragma once

#include "SolEffect.h"

// DRILL: la batteria che si rompe a tempo, alla maniera della drill'n'bass. Ascolta sempre le ultime battute e a ogni
// passo della griglia (GRID) decide se "trapanare" quel punto per LENGTH (CHANCE: quanta parte della battuta), e come:
// - Repeat: il pezzo che parte lì si ripete (REPEAT: quanto è lungo), sempre più fitto o più largo (RAMP), ogni volta
//   più su o più giù (PITCH, in semitoni a ripetizione) e più piano (DECAY): il rullo;
// - Reverse: suona al contrario quello che è appena passato;
// - Tape stop: il nastro frena fino a fermarsi (scende anche l'intonazione);
// - Scatter: a ogni passo un pezzo preso più indietro nella battuta, mescolato.
// REVERSE, TAPE e SCATTER dicono quanto spesso esce ognuno dei tre trucchi; il resto è Repeat. VARIETY cambia da un
// trapano all'altro lunghezza, pezzo, rampa e intonazione. Lo schema di una battuta si ricava da un numero (seed:
// GENERATE ne pesca un altro): con "Same every bar" ogni battuta è uguale, con "Evolves" ognuna è diversa. DRILL NOW
// (tenuto premuto, o automatizzato) trapana ogni passo. Il pannello ricava lo stesso schema con plan(). Nessuna
// latenza; ogni taglio ha piccole dissolvenze, così non fa click.
class DrillProcessor final : public SolEffect
{
public:
    DrillProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Action { repeat, reverse, tape, scatter };
    static constexpr int numGrids = 4, numLengths = 5, numRepeats = 5, maxSteps = 64;
    static juce::String actionName (Action action);
    static juce::String gridName (int grid);     // "1/16"
    static juce::String lengthName (int length); // "1/4", "1 bar"
    static juce::String repeatName (int repeat); // "1/32"
    static double gridBeats (int grid);
    static double lengthBeats (int length);
    static double repeatBeats (int repeat);

    // Quello che decide lo schema (i parametri del momento)
    struct Settings
    {
        float chance = 0.35f, variety = 0.5f, ramp = 0.5f, pitch = 0.0f, reverse = 0.15f, tape = 0.1f, scatter = 0.15f;
        int grid = 2, length = 2, repeat = 2;
        bool evolve = false, drillNow = false;
        juce::uint32 seed = 1;
        double barBeats = 4.0;
    };

    // Un trapano dello schema di una battuta: da quale passo, per quanti passi, cosa fa e come
    struct Event
    {
        int startStep = 0, steps = 1;
        Action action = Action::repeat;
        int repeat = 2;            // il pezzo del Repeat (indice di repeatName)
        float ramp = 0.0f;         // -1 più largo, +1 più fitto
        float pitch = 0.0f;        // semitoni a ripetizione
        juce::uint32 salt = 0;     // per i pezzi dello Scatter
    };

    struct Plan
    {
        std::array<Event, maxSteps> events {};
        int numEvents = 0, steps = 16;
        double stepBeats = 0.25;
    };

    // Lo schema della battuta bar (con "Same every bar" è lo stesso per tutte). Senza allocare: va anche nell'audio.
    static Plan plan (const Settings& settings, juce::int64 bar);
    Settings currentSettings (double barBeats) const;

    // Quando un Repeat comincia un pezzo nuovo (in battiti dall'inizio del trapano): per il disegno e per il suono
    static double nextSliceBeats (double sliceBeats, double eventBeats, double elapsedBeats, float ramp);

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);
    void generate(); // un altro schema (un altro seed), il resto resta

    // Il Print (lo fa MainComponent): la traccia con il Drill suonata in un file audio, su una traccia nuova sotto
    struct PrintChoice
    {
        bool onTrack = false;           // false: il Drill sta su un gruppo o un ritorno (o nei test)
        juce::String trackName, wholeBars, loopBars; // "bars 1–16"; wholeBars vuoto se la traccia non ha clip
    };

    static inline std::function<PrintChoice (DrillProcessor&)> describePrint;
    static inline std::function<void (DrillProcessor&, bool loopOnly)> onPrint;

    // --- Per il pannello ---
    double getShownBeat() const      { return shownBeat.load(); }  // il punto del brano (in battiti)
    double getShownBarBeats() const  { return shownBarBeats.load(); }
    int getActiveAction() const      { return activeAction.load(); } // -1 nessuno
    float getOutputLevel() const     { return outputLevel.load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void startEvent (const Event& event, double eventStartBeat, double samplesPerBeat, juce::int64 now);
    float readHistory (int channel, double position) const noexcept; // position: campione assoluto

    std::atomic<float>* chance = nullptr;
    std::atomic<float>* grid = nullptr;
    std::atomic<float>* length = nullptr;
    std::atomic<float>* variety = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* repeat = nullptr;
    std::atomic<float>* ramp = nullptr;
    std::atomic<float>* pitch = nullptr;
    std::atomic<float>* decay = nullptr;
    std::atomic<float>* reverse = nullptr;
    std::atomic<float>* tape = nullptr;
    std::atomic<float>* scatter = nullptr;
    std::atomic<float>* evolve = nullptr;
    std::atomic<float>* seed = nullptr;
    std::atomic<float>* drillNow = nullptr;

    double currentSampleRate = 44100.0;

    // Quello che è passato: due canali in un anello, contati con un orologio assoluto (written)
    std::array<std::vector<float>, 2> history;
    juce::int64 historyMask = 0, written = 0;

    // Il trapano che suona
    struct Running
    {
        bool active = false;
        Event event;
        juce::int64 startSample = 0;  // il campione assoluto dell'inizio
        double length = 0.0;          // in campioni
        double samplesPerBeat = 0.0, stepSamples = 0.0;
        // Repeat
        int slice = 0;
        double sliceStart = 0.0, sliceLength = 0.0;
        // Tape stop
        double tapePosition = 0.0;
    };

    Running running;
    juce::int64 lastStep = std::numeric_limits<juce::int64>::min();
    double freeBeats = 0.0;
    bool wasPlaying = false;

    std::atomic<double> shownBeat { 0.0 }, shownBarBeats { 4.0 };
    std::atomic<int> activeAction { -1 };
    std::atomic<float> outputLevel { 0.0f };
    juce::SmoothedValue<float> smoothMix;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrillProcessor)
};
