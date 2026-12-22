#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>
#include "MidiSequencer.h"

// Sol Sequencer: il sequencer a quadratini di una traccia MIDI. Una griglia di righe (le note della scala, o i pad
// di Sol Drum) e di step (da 1 a 64); ogni quadratino acceso è una nota con la sua velocity, la sua durata (Gate, una
// parte dello step) e la sua probabilità di suonare (Chance). Otto pattern (A-H), uno suona. Quando è acceso suona lo
// strumento della traccia insieme ai clip, sempre a tempo: il pattern gira dall'inizio del brano, step dopo step.
namespace Steps
{
    constexpr int numPatterns = 8;
    constexpr int maxSteps = 64;
    constexpr int pageSteps = 16; // i quadratini che si vedono insieme: una pagina

    // Un quadratino acceso
    struct Hit
    {
        int step = 0;
        int pitch = 60;
        int velocity = 100;  // 1-127
        float gate = 0.75f;  // quanto dura la nota, in parti dello step (0.05-1)
        float chance = 1.0f; // la probabilità che suoni (0.01-1)
        int repeats = 1;     // Repeat: lo step diviso in tanti colpi uguali (1-8), i "ratchet"
        float nudge = 0.0f;  // Nudge: un po' prima o un po' dopo, in parti dello step (da -0.5 a 0.5)
        bool pinned = false; // il chiodo: Evolution e Variation non lo toccano mai
    };

    struct Pattern
    {
        int steps = 16;        // gli step che suonano (quelli oltre restano, spenti)
        std::vector<Hit> hits; // in ordine di step e poi di nota, al massimo uno per quadratino

        const Hit* find (int step, int pitch) const;
        Hit* find (int step, int pitch);
        void set (const Hit& hit); // accende (o sostituisce) quel quadratino
        void remove (int step, int pitch);
    };

    enum class Rate { quarter, eighth, eighthTriplet, sixteenth, sixteenthTriplet, thirtySecond };
    constexpr int numRates = 6;
    double beatsOf (Rate rate);
    juce::String nameOf (Rate rate); // "1/16", "1/16 triplet"
    bool isTriplet (Rate rate);

    // Le scale: le righe della vista Notes sono le loro note, quindi non si stona
    constexpr int numScales = 11;
    juce::String scaleName (int scale);       // "Minor"
    const std::vector<int>& scaleSteps (int scale); // i semitoni dalla tonica
    juce::String rootName (int root);         // 0 = "C" ... 9 = "A"
    juce::String noteName (int pitch);        // 57 = "A3"
    constexpr int minorScale = 2;

    // Le note della scala tra low e high, dalla più alta alla più bassa (le righe della griglia)
    std::vector<int> scaleRows (int root, int scale, int low = 24, int high = 96);

    // Come suonano i quadratini della vista Notes: Poly tutti, Mono uno per step (il più alto), Chord ognuno diventa
    // un accordo della scala costruito su di lui
    enum class Voice { poly, mono, chord };
    enum class Chord { triad, seventh, fifth, octave };
    constexpr int numChords = 4;
    juce::String voiceName (Voice voice); // "Poly"
    juce::String chordName (Chord chord); // "Triad"

    constexpr int maxChain = 16;  // i pattern della catena, al massimo
    constexpr int maxTargets = 8; // le tracce di Also plays, al massimo

    // Evolution: ogni tante battute il pattern cambia un po' (una "generazione"), restando riconoscibile; dopo
    // "generations" generazioni torna all'originale. Sempre uguale per lo stesso brano (dipende dal seme)
    struct Evolution
    {
        bool on = false;
        int everyBars = 4;     // 1, 2, 4, 8, 16
        bool notes = true;     // una nota sale o scende di un gradino della scala (non nella batteria)
        bool velocity = true;  // colpi più forti o più piano
        bool rhythm = false;   // un colpo si sposta, si aggiunge o sparisce
        bool repeats = true;   // compare (o sparisce) un rullino
        float amount = 0.25f;  // quanto cambia a ogni generazione
        float identity = 0.7f; // quanto resta vicina all'originale
        int generations = 8;   // dopo tante torna a casa: 4, 8, 16, 32

        bool operator== (const Evolution& other) const
        {
            return on == other.on && everyBars == other.everyBars && notes == other.notes && velocity == other.velocity
                   && rhythm == other.rhythm && repeats == other.repeats && juce::exactlyEqual (amount, other.amount)
                   && juce::exactlyEqual (identity, other.identity) && generations == other.generations;
        }
    };

    struct State
    {
        bool on = false;
        int pattern = 0; // quello che suona e si vede
        std::array<Pattern, numPatterns> patterns;
        Rate rate = Rate::sixteenth;
        float swing = 0.5f; // 0.5 = dritto, fino a 0.75 (gli step pari arrivano in ritardo)
        int root = 9;       // A
        int scale = minorScale;
        std::vector<int> muted, soloed; // le righe (le note) spente o sole
        juce::uint32 seed = 1;          // per Chance: lo stesso brano suona sempre allo stesso modo
        Voice voice = Voice::poly;
        Chord chord = Chord::triad;
        std::vector<int> chain; // i pattern uno dopo l'altro (A A B A); vuota = suona quello scelto
        Evolution evolution;
        std::vector<int> alsoPlays; // Also plays: le altre tracce che suonano le stesse note (i loro numeri; nel file la posizione)

        Pattern& current() { return patterns[(size_t) juce::jlimit (0, numPatterns - 1, pattern)]; }
        const Pattern& current() const { return patterns[(size_t) juce::jlimit (0, numPatterns - 1, pattern)]; }
        bool isMuted (int pitch) const;
        bool isSoloed (int pitch) const;
        bool isAudible (int pitch) const;
        bool isEmpty() const;   // nessun quadratino acceso in nessun pattern
        bool isDefault() const; // niente da salvare nel brano
    };

    // Come si salva nel brano (<Sequencer ...>) e come si rilegge
    std::unique_ptr<juce::XmlElement> toXml (const State& state);
    State fromXml (const juce::XmlElement& xml);

    // Modifiche a una riga del pattern (la riga è una nota)
    void fillRow (Pattern& pattern, int pitch, int every, const Hit& like); // uno step ogni "every", dal primo
    void clearRow (Pattern& pattern, int pitch);
    void shiftRow (Pattern& pattern, int pitch, int by); // gira la riga: quello che esce da un lato rientra dall'altro
    void shiftPattern (Pattern& pattern, int by);

    // Un'altra tonica o un'altra scala: le note la seguono (la stessa melodia, nella scala nuova)
    void changeScale (State& state, int root, int scale);

    // Le generazioni di Evolution, calcolate una volta sola (thread della finestra): generations[g][pattern], la 0 è
    // l'originale. Vuota se Evolution è spenta. In una batteria (drumKit) le note non cambiano: sono i pad
    struct Evolved
    {
        std::vector<std::array<Pattern, numPatterns>> generations;
    };

    Evolved evolve (const State& state, bool drumKit);
    int generationAt (const State& state, double beat); // la generazione che suona a quel battito (0 se spenta)
    int distance (const Pattern& a, const Pattern& b);  // quanti quadratini sono diversi

    // Generate: un pattern nuovo con criterio. Per la batteria uno stile (i pad si riconoscono dal nome); per le note
    // una linea nella scala. seed: ogni volta uno diverso, se lo si vuole diverso
    // Gli stili e le linee non si salvano: si possono aggiungere in fondo e mettere in ordine nel menu (displayOrder)
    enum class DrumStyle { techno, minimal, house, trance, synthwave, breakbeat, trap,
                           outrun, darksynth, italo, dreamwave, acidTechno, industrial, dubTechno, underground, hardgroove,
                           deepHouse, techHouse, progressiveHouse, psytrance, edm, electro, liquidDnb, jungle, ukGarage,
                           idm, downtempo, lofi };
    constexpr int numDrumStyles = 28;
    enum class Line { acid, synthwaveBass, tranceArp, minimalStab, melody,
                      outrunArp, italoBass, synthwaveChords, darksynthRiff, rollingBass, dubChord, industrialOstinato,
                      hypnoticLoop, deepHouseChords, housePiano, houseBass, tranceGate, edmLead, supersawChords, reeseBass,
                      electroBass, idmMelody, berlinSchool };
    constexpr int numLines = 23;
    juce::String styleName (DrumStyle style);
    juce::String lineName (Line line);

    // Le famiglie del menu di Generate (Synthwave, Techno, House, Trance and EDM, Breaks and bass, Experimental) e, per
    // ognuna, i suoi stili e le sue linee nell'ordine del menu
    constexpr int numFamilies = 6;
    juce::String familyName (int family);
    std::vector<DrumStyle> drumStylesIn (int family);
    std::vector<Line> linesIn (int family);
    Pattern generateDrums (DrumStyle style, const std::array<juce::String, 16>& padNames, int firstPadNote, int steps, juce::uint32 seed);
    Pattern generateLine (Line line, const State& state, int steps, juce::uint32 seed);

    // Le 10 versioni di ogni stile e di ogni linea (0 = Classic, com'era): trasformazioni del pattern di base, così
    // un Outrun Half-time resta un Outrun. Dal menu ogni versione ha il suo seme fisso: lo stesso pattern ogni volta
    constexpr int numFlavours = 10;
    juce::String drumFlavourName (int flavour); // "Half-time"
    juce::String lineFlavourName (int flavour); // "Staccato"
    juce::uint32 presetSeed (int what, int flavour);
    Pattern generateDrums (DrumStyle style, int flavour, const std::array<juce::String, 16>& padNames, int firstPadNote, int steps, juce::uint32 seed);
    Pattern generateLine (Line line, int flavour, const State& state, int steps, juce::uint32 seed);

    // Variation: una copia cambiata del pattern. Light poche differenze, Strong di più, Fill un riempimento negli
    // ultimi 4 step (rullate nella batteria, una scala che sale nelle note)
    enum class Variation { light, strong, fill };
    Pattern vary (const Pattern& pattern, Variation how, const State& state, bool drumKit, juce::uint32 seed);

    // Print: quanti battiti dura un giro completo (la catena, e tutte le generazioni di Evolution finché tornano a casa),
    // a battute intere, al massimo 256 battute
    double cycleBeats (const State& state);

    // Print: quello che il sequencer suona fra start e start + length, come clip (anche se è spento; le righe spente
    // restano fuori, Chance ed Evolution come si sentono)
    Clip printClip (const State& state, const Evolved& evolved, double start, double length);

    // Le note che partono tra startBeat e endBeat (in battiti del brano), al massimo limit. Con evolved, i pattern
    // della generazione che suona
    void collect (const State& state, double startBeat, double endBeat, NoteList& out, size_t limit, const Evolved* evolved = nullptr);

    // Le note dell'accordo (modo Chord) costruito su pitch nella scala; quante sono
    int chordTones (const State& state, int pitch, std::array<int, 4>& tones);

    // Il pattern e il suo step che suonano al battito beat (-1 e -1 prima dell'inizio); con la catena il pattern
    // cambia, ognuno suona tutti i suoi step
    struct Position
    {
        int pattern = -1, step = -1;
    };

    Position positionAt (const State& state, double beat);
    int stepAt (const State& state, double beat); // solo lo step
}

// Il sequencer di una traccia: lo stato (thread della finestra, con Annulla/Ripeti) e chi lo suona nel thread audio
class StepSequencer
{
public:
    StepSequencer();

    // --- Thread della finestra ---
    const Steps::State& getState() const { return state; }
    void setState (Steps::State newState); // senza passo di Annulla (caricare un brano, il trascinamento di un valore)
    const Steps::Evolved& getEvolved() const { return evolved; }

    // Lo strumento della traccia è Sol Drum: Evolution non cambia le note (sarebbero altri pad)
    void setDrumKit (bool isDrumKit);
    bool isDrumKit() const { return drumKit; }

    // Una modifica che si può annullare
    void edit (const std::function<void (Steps::State&)>& change);
    void beginEdit(); // ricorda com'era: le modifiche che seguono (setState) si annullano insieme
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo();
    void redo();
    void clearHistory();

    // --- Thread audio ---
    // findBuffer: dal numero di una traccia il suo MIDI (nullptr se non c'è o è audio), per Also plays
    using FindBuffer = std::function<juce::MidiBuffer* (int trackId)>;
    void render (int offset, int length, double startBeat, double endBeat, double beatsPerSample, juce::MidiBuffer& output,
                 const FindBuffer& findBuffer = nullptr);
    void allNotesOff (juce::MidiBuffer& output, int sampleOffset, const FindBuffer& findBuffer = nullptr);

private:
    void publish();

    // Quello che legge il thread audio: lo stato e le sue generazioni
    struct Snapshot
    {
        Steps::State state;
        Steps::Evolved evolved;
    };

    Steps::State state;
    Steps::Evolved evolved;
    bool drumKit = false;
    std::shared_ptr<const Snapshot> published;
    std::vector<std::shared_ptr<const Snapshot>> retired; // liberate qui, mai dal thread audio
    std::vector<Steps::State> undoStack, redoStack;

    // Solo thread audio
    MidiSequencer player;
    NoteList scratch;
    std::array<MidiSequencer, Steps::maxTargets> targetPlayers; // uno per traccia di Also plays
    std::array<int, Steps::maxTargets> targetIds;               // a chi ha suonato ognuno (-1 nessuno)
    juce::MidiBuffer discarded;                                  // gli spegnimenti per una traccia che non c'è più

    JUCE_DECLARE_NON_COPYABLE (StepSequencer)
};
