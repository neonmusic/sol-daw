#pragma once

#include <juce_data_structures/juce_data_structures.h>

// Le impostazioni di Sol DAW che non sono della scheda audio (quelle le salva il gestore audio di JUCE):
// le pagine Generale e Sol della finestra Impostazioni, e qualche calcolo che serve alla pagina Audio.
// Tutto qui si può provare senza finestre.
namespace AppSettings
{
    // --- Generale ---
    struct General
    {
        juce::File songsFolder;    // dove stanno i brani (vuoto = ~/Musica/Sol DAW)
        int autosaveMinutes = 1;   // salvataggio automatico per i crash
        bool openLastProject = false; // all'avvio riapre l'ultimo brano (spento: si parte da un brano vuoto)
        bool showIntro = true;        // l'introduzione all'avvio (il logo che nasce dalle barre)
        bool introSound = true;       // con il suono (l'alba di Sol Synth)
        bool introVoice = true;       // e la voce "Sol DAW! This is your sound!" (solo nella versione personale)
    };

    inline constexpr int autosaveChoices[] { 1, 2, 5, 10 };

    General readGeneral (juce::PropertiesFile& settings);
    void writeGeneral (juce::PropertiesFile& settings, const General& general);

    // --- Audio ---
    // Il ritardo del buffer in millisecondi ("5,3 ms"): quanto passa tra il tasto e il suono, per la scheda
    double bufferMilliseconds (int bufferSize, double sampleRate);
    juce::String describeBuffer (int bufferSize, double sampleRate); // "256 samples · latency 5.3 ms"

    // La scheda salvata non c'è più (per esempio la UMC scollegata) e se ne usa un'altra: va detto
    bool savedDeviceMissing (const juce::XmlElement* savedState, const juce::String& currentOutputName);
    juce::String savedOutputName (const juce::XmlElement* savedState);

    // Mentre si usa una scheda di ripiego, lo stato da salvare tiene la scheda scelta da Franco
    // (così ricollegando la UMC torna lei); il resto (le tastiere MIDI) è quello di adesso
    std::unique_ptr<juce::XmlElement> keepSavedDevice (const juce::XmlElement& current, const juce::XmlElement* savedState);

    // --- Sol ---
    inline constexpr auto modelId = "claude-opus-5-5";
    inline constexpr auto modelName = "Claude Opus 5.5";
    inline constexpr auto keysPage = "https://console.anthropic.com/settings/keys";

    // La chiave sta in un file a parte, leggibile solo dall'utente (permessi 600), fuori dal codice e da Git
    juce::File keyFile(); // ~/.config/SolDaw/anthropic.key
    juce::String readKey (const juce::File& file);
    bool writeKey (const juce::File& file, const juce::String& key); // chiave vuota = cancella il file

    // "sk-ant-…" coperta da pallini, tranne le ultime 4 lettere
    juce::String maskKey (const juce::String& key);

    // La risposta di Anthropic alla prova della chiave, in parole (status 0 = nessuna connessione)
    juce::String describeKeyCheck (int status);

    // La spesa di Sol, in dollari: di questo mese (si azzera quando cambia il mese) e in tutto.
    // month è "2026-11"; vuoto = il mese di adesso
    void addSolSpend (juce::PropertySet& settings, double dollars, juce::String month = {});
    double solSpendThisMonth (const juce::PropertySet& settings, juce::String month = {});
    double solSpendTotal (const juce::PropertySet& settings);

    // "3,2 cent" sotto il dollaro, "$ 1,25" sopra
    juce::String describeSpend (double dollars);
}
