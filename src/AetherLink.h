#pragma once

#include "AudioEngine.h"

class PluginHost;

// Aether, il programma di mastering di Neon, sul Master di Sol DAW. Aether è un plugin VST3 come gli altri: qui lo si
// trova da soli (senza cercare i plugin in Settings), lo si mette per ultimo fra i plugin del Master e lo si comanda
// dal tasto destro sul Master. Quando c'è, il Limiter di Sol sul Master si spegne (il Maximizer di Aether fa già quel
// lavoro) e si riaccende togliendo Aether. C'è anche l'app Aether a parte: "Master in the Aether app…" ci manda il mix.
namespace AetherLink
{
    inline const juce::String website { "https://neonmusic.github.io/aether/" };

    // Il plugin Aether su questo computer (dalla lista dei plugin, o nelle cartelle solite dei VST3); vuoto se non c'è
    std::optional<juce::PluginDescription> findPlugin();

    // L'app Aether (installata, o costruita accanto al plugin); un File vuoto se non c'è
    juce::File findApp();

    bool isAether (const juce::PluginDescription& description);

    // Aether sul Master: il suo posto fra i plugin del Master (nullptr se non c'è) e il plugin
    std::shared_ptr<EffectChain::Slot> slotOf (AudioEngine& engine);
    PluginHost* hostOf (AudioEngine& engine);

    // Lo mette per ultimo sul Master e spegne il Limiter di Sol lì; false con il motivo (Aether non c'è: why vuoto)
    bool addToMaster (AudioEngine& engine, juce::String& why);
    void removeFromMaster (AudioEngine& engine); // e riaccende il Limiter che aveva spento

    void open (AudioEngine& engine);        // la finestra di Aether
    void askAssistant (AudioEngine& engine); // la finestra, sulla schermata dell'Assistant

    // Il preset di Aether che suona adesso ("Synthwave · Neon Nights"); vuoto se sono regolazioni tue
    juce::String presetOf (PluginHost& host);

    // Le voci del tasto destro sul Master: "Master with Aether", o apri, spegni, preset, Assistant, togli
    void addMasterItems (juce::PopupMenu& menu, AudioEngine& engine, juce::Component* near);

    // "Aether is not installed": porta al sito
    void showNotInstalled (juce::Component* near);
}
