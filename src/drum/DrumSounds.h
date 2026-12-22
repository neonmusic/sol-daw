#pragma once

#include "DrumKit.h"
#include <optional>

// Tutti i suoni che Sol Drum crea da sé, macchina per macchina (808, 606, 707, 909, Electro, Synthwave, Drum and
// bass), e i kit già pronti fatti con loro. Nessun campione: ogni suono nasce dal codice.
// I suoni della 808 di sempre li fa DrumVoice come prima (classic); tutti gli altri seguono una "ricetta": un tono che
// parte più alto e scende, un secondo tono, rumore filtrato, il metallo delle sei onde quadre, uno schiocco, le mani
// del clap e il gate degli anni '80 (il suono si chiude di colpo). La quarta manopola del pad muove un ingrediente.
namespace DrumSounds
{
    struct Recipe
    {
        enum class Wave { sine, triangle, square, saw, table }; // table: una tabella d'onda (DrumWavetables)

        // L'onda WT di un tono: quale tabella, da dove parte (0-1) e di quanto si sposta durante il colpo (da -1 a 1),
        // in quanto tempo
        struct Table
        {
            int index = 0;
            float position = 0.0f, sweep = 0.0f, sweepSeconds = 0.1f;
        };

        // Tone 1: un oscillatore che parte drop volte più alto e scende in dropSeconds
        float body = 0.0f;           // Hz (0: niente tono)
        float bodyLevel = 1.0f;
        Wave bodyWave = Wave::sine;
        Table bodyTable;
        float drop = 0.0f;
        float dropSeconds = 0.03f;
        float bodySeconds = 0.0f;    // il tono dura questo (0: quanto il Decay)
        float drive = 0.0f;          // saturazione del tono

        // Tone 2: un secondo oscillatore, che scende insieme al primo. Può muovere il tono del primo (FM) o
        // moltiplicarsi con lui (ring: suoni metallici, campane)
        float second = 0.0f, secondLevel = 0.0f; // Hz
        Wave secondWave = Wave::sine;
        Table secondTable;
        float secondSeconds = 0.0f;  // dura questo (0: come Tone 1)
        float fm = 0.0f;             // quanto Tone 2 muove Tone 1 (0: niente)
        bool ring = false;

        // Il rumore filtrato: 'h' passa-alto, 'b' passa-banda, 'l' passa-basso. color: da -1 (scuro, marrone) a 1
        // (brillante, viola), 0 bianco; digital: granuloso
        float noise = 0.0f;
        char filter = 'h';
        float noiseHz = 5000.0f, noiseQ = 0.7f;
        float noiseSeconds = 0.0f;   // il rumore dura questo (0: quanto il Decay)
        float color = 0.0f;
        bool digital = false;

        // Il metallo: sei onde quadre alle frequenze della 808, scale volte più alte, poi un passa-alto
        float metal = 0.0f, metalScale = 1.0f, metalHz = 7000.0f;

        float click = 0.0f, clickSeconds = 0.003f; // lo schiocco all'inizio
        float clickHz = 0.0f;                      // 0: un soffio di rumore; più: un colpo intonato (pulse)
        int hands = 0;                             // il clap: quante mani, a che distanza
        float handSpacing = 0.008f;

        // Dopo: il filtro di tutto il suono (0: niente; 'l', 'h', 'b', 'n' notch, 'c' pettine) che si apre e si chiude
        // con il suo inviluppo (postEnv ottave, in postEnvSeconds), poi Drive e Crush
        char post = 0;
        float postHz = 2000.0f, postQ = 0.7f, postEnv = 0.0f, postEnvSeconds = 0.1f;
        float combHz = 220.0f, combFeedback = 0.7f; // il pettine: un'eco cortissima che risuona a combHz (da 0 a 0,95)
        float outDrive = 0.0f;                     // da 0 a 1
        float crush = 0.0f;                        // da 0 a 1: meno bit
        float gate = 0.0f;                         // il gate: dopo tanti secondi il suono si chiude (0: mai)

        // Width, da 0 (tutto al centro) a 1: i toni e lo schiocco restano al centro, rumore, mani e metallo vanno ai
        // lati. Sommato in mono il suono resta quello (niente ritardi fra i due lati)
        float width = 0.0f;

        // Space: un piccolo riverbero (stanza, piastra) o un'eco solo per il pad. Size da 0 a 1 (la coda, o il tempo
        // dell'eco), Mix: quanto se ne sente
        enum class Space { off, room, plate, echo } space = Space::off;
        float spaceSize = 0.5f, spaceMix = 0.3f;

        // Le due modulazioni: ognuna muove una manopola durante il colpo. LFO: un'onda che va su e giù (Rate in Hz o,
        // con SYNC, una nota al tempo del brano), che riparte a ogni colpo; ENV: sale in Attack e scende in Decay.
        // Amount da -1 a 1
        struct Mod
        {
            enum class Source { lfo, envelope };
            enum class Shape { sine, triangle, square, random };
            enum class Target { tone1Pitch, tone2Pitch, fm, position1, position2, noiseColor, noiseCutoff, filterCutoff, level, width, crush };
            static constexpr int numTargets = 11;

            bool on = false;
            Source source = Source::lfo;
            Shape shape = Shape::sine;
            float rate = 6.0f;              // Hz
            bool sync = false;
            int division = 8;               // con SYNC: una delle syncDivisions() (1/16)
            float attack = 0.0f, decay = 0.2f;
            float amount = 0.5f;
            Target target = Target::filterCutoff;
        };

        std::array<Mod, 2> mods { Mod {}, Mod { false, Mod::Source::envelope, Mod::Shape::sine, 6.0f, false, 8, 0.0f, 0.2f, -0.6f, Mod::Target::position1 } };

        // Che cosa fa la quarta manopola (al centro, 50 %, il suono com'è)
        enum class Knob { drop, noise, bright, hands, drive, tone } knob = Knob::drop;
        float balance = 0.6f;                      // il volume del suono rispetto agli altri

        // Il Decay del suono così com'è: girando il Decay del pad, anche i tempi dei suoi strati si allungano tanto
        // quanto (0: restano fermi)
        float decay = 0.0f;
    };

    struct Sound
    {
        const char* id;          // "909 Kick": così si scrive nel kit salvato
        const char* machine;     // "909"
        const char* name;        // "Kick", nel pannello
        const char* shortName;   // "KCK", nel Tracker
        const char* character;   // il nome della quarta manopola
        float decaySeconds;
        int chokeGroup;          // 1: i charleston, che si chiudono a vicenda
        DrumKit::Sound classic;  // un suono della 808 di sempre; synth: la ricetta
        Recipe recipe;
    };

    // Le note di SYNC delle modulazioni, dalla più lunga ("2 bars") alla più corta ("1/32"), e quanti quarti durano
    struct Division
    {
        const char* name;
        double beats;
    };

    const std::vector<Division>& syncDivisions();
    const juce::StringArray& modTargetNames(); // "Tone 1 pitch", ... nell'ordine di Recipe::Mod::Target
    const juce::StringArray& spaceNames();     // "Off", "Room", "Plate", "Echo"

    const std::vector<Sound>& all();
    const Sound* find (const juce::String& id);     // nullptr se non c'è
    const Sound& defaultFor (int pad);              // quello del kit 808 Classic
    juce::StringArray machines();                   // le macchine, in ordine
    std::vector<const Sound*> soundsOf (const juce::String& machine);

    // Un kit già pronto: un suono per pad (dal C-2 in su)
    struct Kit
    {
        const char* name;
        const char* description;
        std::array<const char*, DrumKit::numPads> sounds;
    };

    const std::vector<Kit>& kits();
    const Kit* findKit (const juce::String& name);

    // Un suono fatto con ENGINE: la ricetta con il suo nome. Sta sul pad (e nel kit salvato) o nella tua libreria
    struct Custom
    {
        juce::String name = "My sound";
        juce::String shortName = "MY ";
        juce::String family = "Perc";    // Kick, Snare, Clap, Hat, Tom, Perc, FX
        float decaySeconds = 0.3f;
        int chokeGroup = 0;
        juce::String character = "Tone"; // il nome della quarta manopola del pad
        Recipe recipe;
    };

    // Per cominciare con ENGINE da un suono di Sol Drum (i 12 della 808 di sempre: una ricetta che gli somiglia)
    Custom customFrom (const Sound& sound);

    std::unique_ptr<juce::XmlElement> toXml (const Custom& sound);     // <SolDrumSound .../>
    std::optional<Custom> fromXml (const juce::XmlElement& xml);

    // La tua libreria: ~/Musica/Sol DAW/Preset/Sol Drum/Sounds, un file .soldrumsound per suono
    juce::File soundsFolder();
    juce::Array<juce::File> mySounds();
    bool saveMySound (const Custom& sound, juce::File& written);
    std::optional<Custom> readMySound (const juce::File& file);

    // Per il cassetto LIBRARY di ENGINE: la stellina dei preferiti (scritta nel file), cambiare nome (anche al file),
    // una copia ("Neon kick copy"), via nel cestino (mai cancellato per sempre)
    bool isFavourite (const juce::File& file);
    bool setFavourite (const juce::File& file, bool favourite);
    bool renameMySound (juce::File& file, const juce::String& newName); // file diventa quello nuovo
    juce::File duplicateMySound (const juce::File& file);                // il file nuovo (vuoto se non si è potuto)
    bool deleteMySound (const juce::File& file);

    juce::String shortNameFor (const juce::String& name); // le prime tre lettere, per il Tracker: "NEO"

    // Un suono trascinato (dal cassetto LIBRARY su un pad di Sol Drum): uno dei tuoi (il file) o di Sol Drum (il nome)
    juce::var dragDescription (const juce::File& mine);
    juce::var dragDescription (const Sound& factory);
    std::optional<Custom> fromDragDescription (const juce::var& description);
}
