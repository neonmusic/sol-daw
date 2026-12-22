#pragma once

#include <functional>
#include <map>
#include <optional>
#include <juce_audio_basics/juce_audio_basics.h>
#include "MidiTrack.h"

// Operazioni sui clip di una traccia, separate dalla grafica così si possono testare.
// I clip di una traccia non si sovrappongono mai.
namespace ClipEditing
{
    // Un clip nuovo e vuoto che parte dalla battuta in cui cade beat, lungo lengthBeats,
    // accorciato se il clip seguente comincia prima. Vuoto se beat è già dentro un clip.
    std::optional<Clip> makeEmptyClip (const ClipList& clips, double beat, double lengthBeats);

    // Mette le note registrate (in battiti della timeline) nei clip: ogni nota va nel clip
    // che c'è nel suo punto (dentro il suo giro); dove non c'è un clip se ne crea uno nuovo,
    // a battute intere, nello spazio libero tra i clip. Le note registrate restano selezionate.
    ClipList addRecordedNotes (ClipList clips, const NoteList& recorded);

    // Mette il clip sulla traccia: i clip che copre vengono accorciati, divisi in due o tolti
    ClipList placeClip (ClipList clips, Clip clip);

    // Sposta il bordo sinistro: il contenuto resta dov'è sulla timeline
    Clip withStart (Clip clip, double newStart);

    // Incolla: una copia del clip con il numero newId, che parte da beat (copre quello che c'era lì)
    ClipList paste (ClipList clips, Clip copied, double beat, int newId);

    // Divide il clip in due nel punto beat: il primo pezzo tiene il numero, il secondo ha newId
    std::pair<Clip, Clip> split (const Clip& clip, double beat, int newId);

    // Cambia la lunghezza del giro. Se il clip suonava il giro una volta sola, si allunga
    // o si accorcia insieme al giro (e i clip che copre vengono accorciati).
    ClipList setLoopLength (ClipList clips, int clipId, double loopLength);

    // --- Clip audio: un tratto della timeline, da from a to (battiti) ---

    // Il pezzo del clip in quel tratto (senza dissolvenze né take), con il numero newId
    Clip pieceOf (const Clip& clip, double from, double to, int newId);

    // Toglie quello che suona nel tratto da tutti i clip: resta silenzio. Un clip a cavallo si divide in due
    // (il pezzo a sinistra tiene il numero; se c'è solo quello a destra, lo tiene lui)
    ClipList removeRange (ClipList clips, double from, double to);

    // Sposta un clip audio a newStart. Dove si sovrappone a un vicino nasce una dissolvenza incrociata (il primo
    // scende mentre il secondo sale, per tutta la parte in comune); un clip coperto tutto sparisce, uno che lo
    // contiene si divide intorno. Le dissolvenze incrociate che il clip aveva e che non servono più tornano a zero.
    // clips: come erano prima di cominciare a trascinare
    ClipList moveAudioClip (const ClipList& clips, int clipId, double newStart);

    // Il tempo del file cambia (si era capito male): il clip resta lo stesso suono, ma misurato in battiti a quel
    // tempo (inizio, lunghezza, giro, dissolvenze e take si allungano o si accorciano insieme)
    Clip withFileBpm (Clip clip, double newBpm);

    // Il volume del clip che porta il suo punto più forte a -0,3 dB (vuoto se è tutto silenzio). bpm: il tempo del brano
    std::optional<float> normalizedGainDb (const Clip& clip, double bpm);

    // Il suono che il clip fa sentire, al contrario (dalla fine all'inizio), alla frequenza del file
    juce::AudioBuffer<float> reversedAudio (const Clip& clip, double bpm);

    // --- Più clip insieme (più tracce scelte: si dividono, si spostano e si accorciano tutte insieme) ---

    // I numeri dei clip che suonano in parte fra from e to (non quelli che li toccano soltanto), dal primo all'ultimo
    std::vector<int> overlapping (const ClipList& clips, double from, double to);

    // I numeri dei clip che cominciano da beat in poi
    std::vector<int> startingFrom (const ClipList& clips, double beat);

    // Divide nel punto beat i clip ids che lo attraversano (tutti quelli che lo attraversano, se ids è vuoto): il
    // pezzo a sinistra tiene il numero, quello a destra ne ha uno nuovo
    ClipList splitAt (ClipList clips, double beat, const std::vector<int>& ids = {});

    // Sposta i clip ids tutti dello stesso delta (battiti): coprono quello che trovano, come placeClip.
    // copyIds (uno per clip, nello stesso ordine): restano anche gli originali, e le copie hanno quei numeri
    ClipList moveClips (ClipList clips, const std::vector<int>& ids, double delta, const std::vector<int>& copyIds = {});

    // Sposta lo stesso bordo dei clip ids dello stesso delta (fromStart: quello sinistro, il contenuto resta dov'è).
    // Nessun clip diventa più corto di minimumLength, né comincia prima di 0
    ClipList trimClips (ClipList clips, const std::vector<int>& ids, bool fromStart, double delta, double minimumLength);

    // --- Più clip insieme, anche su più tracce (Copia/Incolla e Duplica del gruppo) ---

    // Da dove a dove stanno: dal primo inizio all'ultima fine
    std::pair<double, double> spanOf (const std::vector<Clip>& clips);

    // Le copie dei clip (traccia, clip), spostate tutte di delta (nessuna prima di 0) con numeri nuovi (newId), ognuna
    // sulla sua traccia in tracks (traccia → i suoi clip): coprono quello che trovano, come placeClip. Restituisce le
    // copie (traccia, numero), nello stesso ordine
    std::vector<std::pair<int, int>> placeCopies (std::map<int, ClipList>& tracks, const std::vector<std::pair<int, Clip>>& clips,
                                                  double delta, const std::function<int()>& newId);

    // --- Consolidate: più clip di una traccia diventano uno solo ---

    // I clip da mettere insieme: quelli che suonano fra l'inizio del primo di ids e la fine dell'ultimo (anche quelli
    // in mezzo non scelti, che il clip unico coprirebbe), dal primo all'ultimo. Vuoto se ids ne ha meno di due
    std::vector<int> toConsolidate (const ClipList& clips, const std::vector<int>& ids);

    // Clip di note: uno solo (numero newId) dal primo inizio all'ultima fine, con le note come suonavano (i giri
    // ripetuti diventano note vere, le colonne zittite del Tracker restano fuori). Nome, colore e Tracker del primo
    Clip consolidatedNotes (const ClipList& clips, const std::vector<int>& ids, int newId);

    // Clip audio: il suono che fanno sentire messi insieme (volume, dissolvenze, i 3 millesimi ai bordi), dal primo
    // inizio all'ultima fine, alla frequenza rate; bpm: il tempo del brano. Dove non c'è un clip, silenzio
    juce::AudioBuffer<float> consolidatedAudio (const ClipList& clips, const std::vector<int>& ids, double bpm, double rate);

    // Il nome del clip unico: "Vox" → "Vox (consolidated)" (una volta sola)
    juce::String consolidatedName (const juce::String& firstName);

    // Il clip con quel numero; nullptr se non c'è
    const Clip* find (const ClipList& clips, int clipId);
    ClipList without (ClipList clips, int clipId);
}
