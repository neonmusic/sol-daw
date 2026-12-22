#pragma once

#include <optional>

#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

struct AudioSample;

// Una nota. Posizioni e durate sono in battiti, non in secondi: cambiando il BPM
// la musica resta la stessa. Dentro un clip le posizioni sono nel tempo del clip.
// Gli effetti di un colpo solo (i comandi FX del Tracker per la batteria e i campioni), solo mentre suona: il
// sequencer li manda allo strumento su un canale MIDI tutto per la nota (vedi NoteChannel)
struct NoteHit
{
    float bendFrom = 0.0f, bendTo = 0.0f; // semitoni, dall'inizio della nota fino a bendTime: U, D, G e il rullo Y
    float bendTime = 1.0f;                // in quanta parte della nota ci arriva (G50: a metà)
    float vibratoDepth = 0.0f;            // W: semitoni di vibrato (0 = niente)
    float vibratoRate = 0.0f;             // W: oscillazioni per battito (va a tempo con il brano)
    float offset = 0.0f;                  // O: da dove parte il suono, da 0 a 1
    float pan = 0.0f;                     // P: da -1 (sinistra) a 1 (destra), se panned
    bool panned = false;
    float tone = 1.0f;                    // F: 1 com'è, 0 scurissimo
    float crush = 0.0f;                   // X: 0 pulito, 1 sporchissimo
    bool reverse = false;                 // B: al contrario
    int gate = 0;                         // Q: quante volte si accende e si spegne in una riga lunga gateRow
    double gateRow = 0.25;

    // Serve un canale tutto suo (il Gate no: va con la forza della nota, come V)
    bool needsChannel() const
    {
        return ! juce::exactlyEqual (bendFrom, 0.0f) || ! juce::exactlyEqual (bendTo, 0.0f) || offset > 0.0f || panned
               || tone < 1.0f || crush > 0.0f || reverse || vibratoDepth > 0.0f;
    }
};

struct MidiNote
{
    int pitch = 60;
    double start = 0.0;
    double length = 0.25;
    int velocity = 100;
    bool selected = false; // solo per l'editor: non viene salvato nel progetto
    int trackerColumn = -1; // la colonna nel tracker (-1 = la sceglie il tracker)

    // Il comando della colonna FX del Tracker (vedi TrackerFx): 0 = nessuno, 'R' ripeti, 'V' volume, 'C' taglia,
    // '%' probabilità, 'A' arpeggio; fxValue sono le due cifre. fxRow è quanto era lunga la riga del Tracker quando
    // l'hai scritto: R, C e A lavorano dentro quella riga
    char fx = 0;
    int fxValue = 0;
    double fxRow = 0.25;

    int endVelocity = -1; // solo mentre suona (V): la forza a fine nota, a cui si arriva piano; -1 = resta com'è
    NoteHit hit {};       // solo mentre suona: gli effetti del colpo (B O U D Y P F X Q)

    double end() const { return start + length; }
};

using NoteList = std::vector<MidiNote>;

// Riporta t dentro un giro lungo loopLength (da 0 a loopLength)
double wrapIntoLoop (double t, double loopLength);

// Un clip: un blocco di note sulla timeline di una traccia.
// Il contenuto è un "giro" lungo loopLength (le note sono nel tempo del giro, da 0 a
// loopLength) che si ripete per tutta la lunghezza del clip: allungando un clip di
// 4 battute fino a 16, il giro suona 4 volte. offset dice da che punto del giro parte
// il clip (accorciandolo da sinistra). Le note fuori dal giro restano, nascoste.
// Un clip audio (sulle tracce audio) è lo stesso clip con un file al posto delle note: il giro è il file
// intero (loopLength = la sua durata in battiti, al tempo del brano quando è stato messo), offset dice da che
// punto del file parte. Il file non si tocca mai.
struct Clip
{
    int id = 0; // non viene salvato: serve a ritrovare il clip mentre si lavora
    juce::String name;
    juce::uint32 colour = 0; // 0 = come la traccia
    double start = 0.0;
    double length = 4.0;
    double loopLength = 4.0;
    double offset = 0.0;
    bool showInTracker = false; // il pannello Dettaglio lo apre nel Tracker invece che nel piano roll
    NoteList notes;

    juce::File audioFile;                     // clip audio: il suo file (vuoto = clip di note)
    std::shared_ptr<const AudioSample> audio; // il suono del file, già letto (nullptr se il file manca)
    bool isAudio() const { return audioFile != juce::File(); }

    // Un clip audio registrato con il loop: i giri (take). Per ognuno il punto del file che suona all'inizio del
    // clip e quanto dura da lì; take è quello che suona. Vuoto: un giro solo
    struct Take
    {
        double offset = 0.0, length = 0.0;
    };

    std::vector<Take> takes;
    int take = 0;

    // Clip audio: il volume del clip (0 dB = com'è) e le dissolvenze all'inizio e alla fine, in battiti
    float gainDb = 0.0f;
    double fadeIn = 0.0, fadeOut = 0.0;

    // Clip audio e tempo: il tempo del file (offset, loopLength e takes sono in battiti a questo tempo) e se il
    // clip segue il tempo del brano (time-stretching: 0 automatico, 1 ritmo, 2 melodico). fileBpm 0: non si sa
    double fileBpm = 0.0;
    bool followTempo = true;
    int stretchMode = 0;

    bool hasTakes() const { return takes.size() > 1 && juce::isPositiveAndBelow (take, (int) takes.size()); }

    // Fa suonare un altro giro: lo stesso tratto (se il clip è stato accorciato da sinistra resta accorciato),
    // lungo quanto quel giro
    void chooseTake (int index);

    // Colonne del Tracker zittite (M) e in solo (S), in ordine. Con un solo, suonano solo le colonne in solo.
    std::vector<int> mutedColumns, soloColumns;

    bool hasColumnMuteOrSolo() const { return ! mutedColumns.empty() || ! soloColumns.empty(); }
    bool isColumnSilent (int column) const;

    double end() const                           { return start + length; }
    bool contains (double beat) const            { return beat >= start && beat < end(); }
    double toClipTime (double timelineBeat) const { return wrapIntoLoop (offset + timelineBeat - start, loopLength); }
};

using ClipList = std::vector<Clip>;

// Il tratto di timeline in cui suona un clip audio, come lo legge il thread audio
struct AudioRegion
{
    double start = 0.0, end = 0.0;   // battiti della timeline
    double offset = 0.0, loopLength = 0.0; // come nel clip
    std::shared_ptr<const AudioSample> audio;
    float gain = 1.0f;                     // il volume del clip
    double fadeIn = 0.0, fadeOut = 0.0;    // battiti (mai più lunghe del clip insieme)

    // Il volume a quel battito: il volume del clip per le dissolvenze (che salgono e scendono a curva, morbide)
    float gainAt (double beat) const;
};

using AudioRegionList = std::vector<AudioRegion>;

// Come suona un clip audio (le dissolvenze troppo lunghe si dividono il clip)
AudioRegion audioRegionOf (const Clip& clip);

// L'automazione: come cambia nel tempo un parametro della traccia (volume, pan, una mandata, una manopola dello
// strumento). I punti sono in battiti della timeline, il valore da 0 a 1 (come la manopola: tutto a sinistra, tutto a
// destra). Fra un punto e il seguente la curva è dritta, o morbida (smooth sul primo dei due).
struct AutomationPoint
{
    double beat = 0.0;
    float value = 0.0f;
    bool smooth = false;
};

struct AutomationLane
{
    juce::String parameter;              // "volume", "pan", "sendA".."sendD", "synth:id", "drum:id", "sampler:id"
    std::vector<AutomationPoint> points; // in ordine di battito
    bool visible = true;                 // la corsia si vede sotto la traccia
    bool writing = false;                // "Scrivi muovendo la manopola": mentre suona comanda la manopola, non la curva

    // Il valore a quel battito: prima del primo punto il primo, dopo l'ultimo l'ultimo; vuoto senza punti
    std::optional<float> valueAt (double beat) const;
};

using AutomationList = std::vector<AutomationLane>;

// Un numero nuovo per ogni clip creato
int newClipId();

// Una traccia (di note o audio): nome, colore e clip. La finestra modifica i clip; il thread audio legge
// una copia immutabile delle note già messe sulla timeline, sostituita a ogni modifica.
class MidiTrack
{
public:
    explicit MidiTrack (int trackId);

    int getId() const { return id; }

    juce::String name;
    juce::uint32 colour = 0xff4fa3e0;

    // --- Thread della finestra ---
    const ClipList& getClips() const { return clips; }
    const Clip* findClip (int clipId) const;
    void setClips (ClipList newClips);
    void setClipNotes (int clipId, NoteList notes);
    void addClip (Clip clip);
    bool hasNotes() const; // note o clip audio: qualcosa da perdere
    void republish() { publish(); } // il suono di un clip audio è cambiato (una versione stirata è pronta)

    const AutomationList& getAutomation() const { return automation; }
    void setAutomation (AutomationList newAutomation);

    // --- Thread audio ---
    std::shared_ptr<const NoteList> getSnapshot() const;
    std::shared_ptr<const AudioRegionList> getAudioSnapshot() const; // i clip audio che si sentono
    std::shared_ptr<const AutomationList> getAutomationSnapshot() const;

    // Le note di tutti i clip in battiti della timeline, solo il tratto che si sente. withFx: con i comandi FX del
    // Tracker già fatti (le ripetizioni diventano note, le note a caso ci sono o no...), come si sentono
    static NoteList notesOnTimeline (const ClipList& clips, bool withFx = false);

private:
    void publish();

    int id;
    ClipList clips;
    std::shared_ptr<const NoteList> published;
    std::shared_ptr<const AudioRegionList> publishedAudio;
    AutomationList automation;
    std::shared_ptr<const AutomationList> publishedAutomation = std::make_shared<const AutomationList>();

    // Le copie vecchie vengono liberate qui, mai dal thread audio
    std::vector<std::shared_ptr<const NoteList>> retired;
    std::vector<std::shared_ptr<const AudioRegionList>> retiredAudio;
    std::vector<std::shared_ptr<const AutomationList>> retiredAutomation;
};
