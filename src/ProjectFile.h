#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include "MidiTrack.h"
#include "SongStructure.h"
#include "StepSequencer.h"
#include "TempoMap.h"
#include "Video.h"

// Una mandata verso un ritorno: chiusa all'inizio (-60 = -inf), dopo il fader
struct SendData
{
    float levelDb = -60.0f;
    bool preFader = false;
};

// Volume, pan, muto, solo e mandate di un canale del mixer
struct ChannelData
{
    float volumeDb = 0.0f;
    float pan = 0.0f;
    bool muted = false;
    bool soloed = false;
    std::array<SendData, 4> sends; // verso i ritorni A, B, C, D
};

// Una traccia di ritorno (A, B, …): nome (vuoto = "Ritorno") e canale
// Un effetto della catena: il tipo, il suo numero (per l'automazione), acceso o spento, e le sue manopole
struct EffectData
{
    juce::String type;
    int id = -1;
    bool on = true;
    juce::String state; // lo stato dell'effetto, in base64
};

struct ReturnData
{
    juce::String name;
    ChannelData channel;
    std::vector<EffectData> effects;
    AutomationList automation; // le sue corsie (le manopole del canale e dei suoi effetti)
};

// Una traccia gruppo: le tracce che hanno il suo numero suonano nel suo canale
struct GroupData
{
    juce::String name;
    juce::uint32 colour = 0;
    bool open = true;
    ChannelData channel;
    std::vector<EffectData> effects;
    AutomationList automation;
};

// Una traccia del brano: nome, colore, clip, suono del suo strumento (Sol Synth o Sol Sampler) e canale del mixer
struct TrackData
{
    bool audio = false; // traccia audio: clip audio al posto delle note, nessuno strumento
    int bouncedFrom = -1; // nata da "Convert to audio": il numero (da 0) della traccia MIDI di partenza
    int inputLeft = 0, inputRight = 1; // traccia audio: gli ingressi della scheda da cui registra (da 0; destro -1 = mono)
    int height = 36;                   // l'altezza nella vista tracce
    int group = -1;                    // il numero del suo gruppo (da 0, in ProjectData::groups); -1 nessuno
    juce::String name;
    juce::uint32 colour = 0; // 0 = lo sceglie Sol DAW
    ClipList clips;
    AutomationList automation;
    std::vector<EffectData> effects;
    std::vector<EffectData> plugins; // i plugin degli altri (pagina Plugins), prima degli effetti
    std::unique_ptr<juce::XmlElement> instrumentState; // vuoto = Sol Synth ai valori predefiniti
    bool instrumentChosen = true;                      // false: traccia MIDI nuova, lo strumento non è ancora scelto
    Steps::State steps;                                // Sol Sequencer (traccia MIDI)
    ChannelData channel;
};

// Tutto ciò che appartiene a un brano. Le impostazioni audio/MIDI no: riguardano il computer.
struct ProjectData
{
    double bpm = 120.0;                         // il tempo dell'inizio
    std::vector<TempoMap::Point> tempoChanges;  // la corsia TEMPO: i cambi dopo l'inizio (vuoto: bpm per tutto il brano)
    bool tempoLaneVisible = false;
    int tempoLaneHeight = 56;
    bool loopEnabled = true;
    double loopStartBeats = 0.0;
    double loopLengthBeats = 16.0;
    bool metronomeEnabled = false; // aprendo un brano il metronomo è sempre spento: si accende a mano
    std::vector<TrackData> tracks; // vuoto = una traccia nuova
    int selectedTrack = 0;
    int armedTrack = 0; // -1 = nessuna traccia armata

    // Gli effetti che ascoltano un'altra traccia (sidechain, Envelope, Key, le note del Vocoder e del Resonator):
    // nel file c'è la sua posizione (da 0). I brani di prima del 14/12 avevano il numero della traccia (che cambia a
    // ogni apertura): false, e all'apertura si indovina (vedi AudioEngine::applyProject)
    bool effectTracksByPosition = true;
    float masterVolumeDb = 0.0f;
    std::vector<EffectData> masterEffects; // gli effetti del Master
    std::vector<EffectData> masterPlugins; // i plugin degli altri sul Master, dopo gli effetti (Aether per ultimo)
    AutomationList masterAutomation;       // le corsie del Master
    std::vector<ReturnData> returns { ReturnData {}, ReturnData {} }; // da 0 a 4; all'inizio A e B
    std::vector<GroupData> groups;
    juce::File referenceFile;           // la traccia di riferimento (vuoto = nessuna): solo il percorso
    double referenceStartSeconds = 0.0; // il punto del riferimento che va con la battuta 1
    juce::String solArtist;             // per Sol: l'artista di riferimento
    juce::String solConversation;       // la conversazione con Sol (JSON dei messaggi dell'API)
    double solSpentDollars = 0.0;       // quanto è costato Sol per questo brano
    SongStructure::Structure structure; // le parti del brano (Intro, Verse, Drop...), se Franco le ha segnate
    Video::Picture picture;             // il video su cui si compone (vuoto: nessuno)
};

// File di progetto .soldaw: XML leggibile, con numero di versione.
namespace ProjectFile
{
    constexpr int currentVersion = 5; // 1: una traccia sola, senza clip. 2: senza mixer. 3: solo Sol Synth. 4: senza tracce audio
    constexpr auto extension = ".soldaw";

    juce::File defaultFolder(); // ~/Musica/Sol DAW (preset e salvataggio automatico)

    // Dove stanno i brani: la cartella scelta in Impostazioni → Generale, altrimenti defaultFolder
    juce::File songsFolder();
    void setSongsFolder (const juce::File& folder); // vuota = defaultFolder
    juce::File autosaveFile();  // ~/Musica/Sol DAW/.autosave.soldaw

    // I file dei clip audio dentro folder (la cartella del brano) si scrivono relativi a folder: così il brano si
    // può spostare insieme alla sua cartella Audio. Gli altri con il percorso intero.
    std::unique_ptr<juce::XmlElement> toXml (const ProjectData& project, const juce::File& folder = {});

    // Vuoto se non è un progetto Sol DAW o se viene da una versione più recente. I clip audio hanno il file
    // (relativo a folder) ma non il suono: lo legge AudioClips::loadSounds
    std::optional<ProjectData> fromXml (const juce::XmlElement& xml, const juce::File& folder = {});

    // Scrive prima in un file temporaneo e poi lo sostituisce: un crash a metà
    // non rovina il file esistente. Con keepBackup la versione precedente diventa .soldaw.bak
    bool save (const juce::XmlElement& xml, const juce::File& file, bool keepBackup);

    std::unique_ptr<juce::XmlElement> load (const juce::File& file);
}
