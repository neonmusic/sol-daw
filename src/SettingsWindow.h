#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "AppSettings.h"

// La finestra Impostazioni (Ctrl+,): le pagine a sinistra, Audio, MIDI, Sol e Generale.
// Audio: scheda di uscita e d'ingresso, frequenza, buffer con il ritardo, ingressi accesi, su quali uscite va il
// Master, suono di prova, carico e interruzioni. MIDI: le tastiere con l'interruttore e la lucina.
// Sol: la chiave Anthropic (con "Prendi una chiave" e "Prova la chiave"), il modello, la spesa.
// Generale: cartella dei brani, salvataggio automatico, ultimo brano all'avvio.
// Plugins: le cartelle dove cercare i VST3 e LV2, la ricerca, la lista di quelli trovati e scartati.
// Ce n'è una sola aperta: chiedendone un'altra pagina, quella già aperta cambia pagina.
namespace SettingsWindow
{
    enum class Page { audio, midi, sol, general, plugins };

    struct Context
    {
        juce::AudioDeviceManager& deviceManager;
        juce::ApplicationProperties& settings;
        std::function<void()> onAudioChosen;                                 // Franco ha scelto la scheda o i canali
        std::function<void (const AppSettings::General&)> onGeneralChanged;  // pagina Generale cambiata
    };

    void show (const Context& context, juce::Component& parent, std::optional<Page> page = {}); // senza pagina: l'ultima vista
    void close();
}
