#pragma once

#include "AudioEngine.h"
#include "AudioSample.h"
#include <optional>

// I clip audio delle tracce audio: farne uno da un file, leggere i suoni quando si apre un brano e, quando
// si salva, copiare i file nella cartella "Audio" accanto al brano (così spostando o cancellando l'originale
// non si perde niente). I file non si modificano mai.
namespace AudioClips
{
    // Tutto il file, dal battito start: lungo quanto il file al tempo bpm (il giro è il file intero)
    Clip makeClip (std::shared_ptr<const AudioSample> sound, double start, double bpm);

    // Lo stesso al tempo dove comincia, per un file che suona com'è (non segue il tempo): lungo quanto il file anche
    // se il tempo del brano cambia sotto di lui
    Clip makeClip (std::shared_ptr<const AudioSample> sound, double start, const TempoMap& tempo);

    // Il tempo di un loop da mettere nel brano: quello stimato (o il suo doppio o la sua metà, il più vicino al
    // brano), aggiustato perché il loop duri un numero intero di battiti. Se non si capisce o è troppo lontano dal
    // brano (più di un terzo), il tempo del brano: il loop suona com'è
    double loopTempo (double seconds, std::optional<double> guessed, double songBpm);

    // Il tempo del file com'è (il doppio o la metà della stima, il più vicino al brano; aggiustato), anche lontano dal brano
    double fileTempo (double seconds, double guessed, double songBpm);

    // Il tempo scritto nel nome del file ("... (90 bpm)", "loop_124BPM"), se c'è
    std::optional<double> tempoFromName (const juce::String& name);

    // Scrive il suono in un WAV nuovo (24 bit, stereo) nella cartella, con quel nome (o "nome 2"...), e lo rilegge.
    // nullptr se non si riesce (il file a metà si cancella): in error il motivo, in inglese
    std::shared_ptr<const AudioSample> writeNewSound (const juce::AudioBuffer<float>& sound, double sampleRate,
                                                      const juce::File& folder, const juce::String& name, juce::String& error);

    // Legge i suoni dei clip audio (lo stesso file una volta sola). Restituisce i file che non si leggono:
    // quei clip restano, muti, con il loro percorso
    juce::StringArray loadSounds (std::vector<TrackData>& tracks);

    // La cartella dei suoni di un brano: "Audio" accanto al file del brano
    juce::File folderFor (const juce::File& songFile);

    // Copia nella cartella Audio del brano i file dei clip che stanno altrove e fa puntare i clip alle copie
    // (non è una modifica da annullare). Un file con lo stesso nome e la stessa misura c'è già: si usa quello.
    // Restituisce i file che non si è riusciti a copiare
    juce::StringArray collect (AudioEngine& engine, const juce::File& songFile);
}
