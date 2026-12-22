#pragma once

#include "Analysis.h"
#include "AudioEngine.h"

// Il "ponte" tra Sol DAW e Sol, il maestro (Claude). In una direzione il brano diventa un testo in italiano
// che Sol legge: tempo, tracce con il loro strumento e il mixer, i clip con tutte le note, la tonalità delle
// note, la struttura (Intro, Verse, Drop...), il riferimento con le sue misure, l'artista. È esattamente quello che "Cosa vede Sol" mostra a Franco:
// ad Anthropic non va nient'altro (mai l'audio). Nell'altra direzione una proposta di Sol (note per una traccia
// nuova, in JSON) diventa un clip, dopo aver controllato che abbia senso.
namespace SolBridge
{
    // Quello che la pagina Riferimento sa del riferimento e del tuo pezzo
    struct Listening
    {
        juce::String referenceName;                    // vuoto = nessun riferimento
        std::optional<Analysis::Measures> reference;   // vuoto = non ancora misurato
        std::optional<double> referenceLufs;
        Analysis::Balance mix;                         // valid = il tuo pezzo ha suonato
        std::optional<double> mixLufs;
    };

    struct Context
    {
        juce::String artist;     // l'artista di riferimento scritto da Franco
        Listening listening;
        int openClipId = -1;     // il clip aperto nel pannello in basso
    };

    // Il brano per Sol, in italiano
    juce::String describe (AudioEngine& engine, const Context& context);

    // 60 → "C4" (il Do centrale), 61 → "C#4". E al contrario, anche "Db4", "c#4" o un numero ("60")
    juce::String noteName (int pitch);
    std::optional<int> pitchOf (const juce::String& name);

    // Una proposta di Sol: note per una traccia nuova (Sol non tocca mai le tracce di Franco)
    struct Proposal
    {
        juce::String title;                                       // "Basso scuro"
        AudioEngine::InstrumentKind instrument = AudioEngine::InstrumentKind::synth;
        int startBar = 1;                                         // dove va nel brano
        int bars = 4;                                             // quanto è lunga
        NoteList notes;                                           // tempi in battiti dall'inizio della proposta

        double startBeat() const { return (startBar - 1) * (double) Transport::beatsPerBar; }
        double lengthBeats() const { return bars * (double) Transport::beatsPerBar; }
    };

    constexpr int maxBars = 64;
    constexpr int maxNotes = 4000;

    // Dal JSON di Sol: { "titolo", "strumento": "synth"|"sampler"|"drum", "battuta_inizio", "battute",
    // "note": [ { "nota": "C4", "inizio": 0.5, "durata": 0.25, "velocity": 100 } ] }.
    // Le note fuori posto si aggiustano (durata tagliata alla fine, velocity tra 1 e 127); se qualcosa
    // non si può aggiustare la proposta non vale: error dice perché, in parole semplici.
    std::optional<Proposal> parseProposal (const juce::var& json, juce::String& error);

    // La descrizione JSON (schema) dello strumento con cui Sol propone le note
    juce::var proposalSchema();

    // Lo strumento "proponi_note" per l'API (nome, quando usarlo, schema; l'input arriva man mano)
    constexpr auto proposalToolName = "proponi_note";
    juce::var proposalTool();

    // Il suono per una proposta: quello della traccia scelta se ha lo stesso strumento, se no della prima
    // traccia con quello strumento (così la batteria di Sol suona con il kit di Francesco); vuoto = di base
    std::unique_ptr<juce::XmlElement> soundFor (AudioEngine& engine, AudioEngine::InstrumentKind kind);

    // "Sol Synth", "Sol Sampler", "Sol Drum"
    juce::String instrumentName (AudioEngine::InstrumentKind kind);

    // Il clip da mettere sulla traccia nuova (il contenuto si ripete una volta sola: giro lungo quanto il clip)
    Clip clipOf (const Proposal& proposal);

    // Per l'inizio di ogni conversazione: il carattere di Sol (sol/character.txt, dentro l'app) e tutto il manuale
    juce::String character();
    juce::String manualText();

    // Per un'AI piccola sul computer (Ollama): solo l'elenco dei capitoli, al posto del manuale intero (circa 200.000
    // lettere, troppe per lei: ci metterebbe minuti a leggerle e ne taglierebbe gran parte)
    juce::String shortManualText();
}
