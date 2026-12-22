#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Sol Voice: scrivi una frase e Sol DAW la dice con una voce. Solo per Franco: si compila con SOL_PERSONAL_VOICE
// (acceso di solito, spento per l'installer). Sol DAW non porta dentro di sé nessuna voce: usa due programmi già sul
// computer, come FFmpeg per i video.
//  - PIPER: voci naturali (Serena in italiano, Lessac, Ryan, Alba, Northern in inglese). Il programma è quello di
//    SOL_UNIT_01, usato com'è senza toccarlo; le voci sono file .onnx (con il loro .onnx.json) nelle cartelle delle voci.
//  - ESPEAK: le voci robotiche di espeak-ng (italiano, inglese americano e britannico; uomo, donna, sussurro...).
// La frase diventa un WAV (48 kHz) che va su una traccia audio; il COLOR mette sulla traccia gli effetti di Sol DAW
// (Lo-fi, Vocoder, Reverb) con un punto di partenza, così restano da regolare.
namespace SolVoice
{
    enum class Engine { piper, espeak };

    struct Voice
    {
        Engine engine = Engine::piper;
        juce::String id;         // "piper:<percorso del modello>" o "espeak:it+f3"
        juce::String name;       // "Serena", "Male"
        juce::String language;   // "Italiano", "English US"
        juce::File model;        // PIPER: il file .onnx
        juce::String espeakName; // ESPEAK: la voce con la variante, "en-us+f3"

        juce::String label() const { return name + juce::String::fromUTF8 (" \xc2\xb7 ") + language; }
    };

    struct Settings
    {
        juce::String text, voiceId;
        float speed = 1.0f;      // da 0.5 (lenta) a 2 (veloce)
        float pitch = 0.0f;      // semitoni, da -12 a +12
        float expression = 0.6f; // PIPER: da 0 (piatta, sempre uguale) a 1 (viva, ogni volta diversa)
        float monotone = 0.0f;   // ESPEAK: da 0 (com'è) a 1 (una nota sola, robot)
        float pauses = 0.3f;     // da 0 a 1: la pausa dopo ogni frase (fino a 1.2 secondi)
        int colour = 0;          // colourNames()

        juce::String key() const; // cambia se cambia qualcosa che cambia il suono (non il COLOR)
    };

    // --- I programmi e le voci ---
    juce::File espeakProgram();                                   // espeak-ng, vuoto se non c'è
    juce::File defaultPiperProgram();                             // quello di SOL_UNIT_01, se c'è; se no "piper" nel PATH
    juce::Array<juce::File> defaultVoiceFolders();                // ~/.config/SolDaw/voices e la cartella di Serena
    juce::File voicesFolder();                                    // ~/.config/SolDaw/voices
    juce::File workFolder();                                      // ~/.config/SolDaw/voice-work (i file di passaggio)

    juce::Array<Voice> piperVoices (const juce::Array<juce::File>& folders);
    juce::Array<Voice> espeakVoices();
    juce::String describeModel (const juce::File& onnx, juce::String& language); // il nome (e la lingua) dal .onnx.json

    // --- Quello che si chiede ai programmi (si prova senza farli partire) ---
    double pitchRatio (float semitones);
    juce::String ssml (const juce::String& text, float monotone, float pauses);
    juce::StringArray piperArguments (const juce::File& piper, const Voice& voice, const Settings& settings,
                                      const juce::File& textFile, const juce::File& wavFile);
    juce::StringArray espeakArguments (const juce::File& espeak, const Voice& voice, const Settings& settings,
                                       const juce::File& wavFile);

    // --- La voce ---
    constexpr double outputRate = 48000.0;

    struct Spoken
    {
        juce::AudioBuffer<float> audio; // mono, a outputRate
        juce::String error;             // vuoto se è andato tutto bene
    };

    // Fa parlare il programma (qualche secondo: da un thread a parte). shouldStop: per fermarlo a metà
    Spoken speak (const Settings& settings, const Voice& voice, const juce::File& piper, std::function<bool()> shouldStop = nullptr);

    // Il suono del programma diventa la voce finale: all'altezza giusta (ricampionata a outputRate), senza silenzio
    // all'inizio e alla fine, forte fino a -1 dB, con due dissolvenze brevissime
    juce::AudioBuffer<float> finish (const juce::AudioBuffer<float>& raw, double rawRate, double ratio);

    // --- COLOR ---
    const juce::StringArray& colourNames(); // CLEAN, RADIO, ROBOT, LOFI, SPACE

    struct ColourEffect
    {
        juce::String type, startingPoint; // "lofi", "Radio From The Past"
    };

    std::vector<ColourEffect> effectsFor (int colour);
    bool applyStartingPoint (juce::AudioProcessor& effect, const juce::String& name);

    // La voce con gli effetti del COLOR, come suonerà sulla traccia (stereo, con la coda): per il preascolto
    juce::AudioBuffer<float> withColour (const juce::AudioBuffer<float>& voice, int colour);

    // --- I file ---
    juce::File folder();                                // ~/Musica/Sol DAW/Samples/Sol Voice
    juce::String fileNameFor (const juce::String& text); // le prime parole, senza segni strani
    juce::File save (const juce::AudioBuffer<float>& voice, const juce::String& text, const juce::File& where);
}
