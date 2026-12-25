#pragma once

#include "AudioEngine.h"

// I parametri che si possono automatizzare su una traccia (o su un gruppo, un ritorno, il Master) e come si leggono e
// si muovono. Il valore di una curva va da 0 a 1 come la manopola; qui diventa dB, pan o il valore dello strumento.
// - "volume", "pan": il canale (il volume con la stessa scala del fader: 0 dB a circa 4/5)
// - "sendA".."sendD": le mandate ai ritorni
// - "synth:id", "sampler:id", "drum:id": una manopola dello strumento (si muove solo se la traccia usa quello)
// - "fx<numero>:id": una manopola di un effetto della catena
// - "plugin:id": una manopola del synth plugin della traccia (Surge XT, OB-Xd...)
// - "pl<numero>:id": una manopola di un plugin della pagina Plugins della traccia
namespace Automation
{
    struct Parameter
    {
        juce::String id, name, section; // section: "Mixer", "Sol Synth"...
    };

    // Chi si automatizza: un canale con la sua catena di effetti; lo strumento solo per le tracce, i plugin per le tracce
    // e il Master. Il Master non ha il pan, i ritorni non hanno mandate
    struct Target
    {
        MixerChannel& channel;
        EffectChain& effects;
        AudioEngine::Track* track = nullptr;
        bool hasPan = true;
        int sends = 0;                 // quante mandate (i ritorni che ci sono)
        EffectChain* plugins = nullptr; // i plugin della traccia (pagina Plugins), o quelli del Master (Aether)
    };

    Target of (AudioEngine& engine, AudioEngine::Track& track);
    Target ofGroup (AudioEngine& engine, int group);
    Target ofReturn (AudioEngine& engine, int index);
    Target ofMaster (AudioEngine& engine);

    std::vector<Parameter> parametersOf (const Target& target);
    juce::String nameOf (const Target& target, const juce::String& id);
    std::optional<float> read (const Target& target, const juce::String& id);
    void apply (const Target& target, const juce::String& id, float value);
    juce::String text (const Target& target, const juce::String& id, float value);
    void applyAll (const Target& target, const AutomationList& lanes, double beat);

    // Quelli di questa traccia: mixer (con le mandate dei ritorni che ci sono) e strumento
    std::vector<Parameter> parametersOf (AudioEngine& engine, AudioEngine::Track& track);

    juce::String nameOf (AudioEngine::Track& track, const juce::String& id);

    // Il valore che ha adesso (da 0 a 1); vuoto se il parametro non c'è (lo strumento è un altro)
    std::optional<float> read (AudioEngine::Track& track, const juce::String& id);

    // Lo muove (dal thread audio mentre suona, o dalla finestra)
    void apply (AudioEngine::Track& track, const juce::String& id, float value);

    // Il valore come si legge: "-2.4 dB", "30L", "1200 Hz"
    juce::String text (AudioEngine::Track& track, const juce::String& id, float value);

    // Alza o abbassa di un passo (1 dB per volume e mandate, 5 per il pan, un cinquantesimo per lo strumento)
    float shifted (const juce::String& id, float value, int direction);

    // Tutte le curve della traccia al battito beat (thread audio, mentre suona); quelle in scrittura no
    void applyAll (AudioEngine::Track& track, const AutomationList& lanes, double beat);
}
