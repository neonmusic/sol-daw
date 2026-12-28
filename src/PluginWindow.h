#pragma once

#include "effects/EffectChain.h"

class PluginHost;

// La finestra di un plugin degli altri: in alto una striscia di Sol DAW (Bypass per quelli della pagina Plugins,
// i preset del plugin, il ritardo), sotto il pannello del plugin com'è fatto da lui. Una sola finestra per plugin: chiedendola di nuovo viene davanti.
// Si chiude da sola quando il plugin non c'è più (tolto, traccia cancellata, brano chiuso).
namespace PluginWindow
{
    void show (std::shared_ptr<EffectChain::Slot> slot, const juce::String& where); // where: "Track \"Bass\""

    // Un synth plugin, strumento di una traccia: owner (la traccia) lo tiene vivo finché la finestra è aperta
    void show (PluginHost& host, std::shared_ptr<void> owner, const juce::String& where);

    void closeFor (int slotId);
    void closeFor (const PluginHost& host); // prima di mettere un altro plugin nello stesso posto
    void closeAll(); // prima di chiudere Sol DAW

    // Audio in ▾: il canale (traccia, gruppo, ritorno) che entra nell'ingresso di un synth plugin, come AUDIO PLANET
    // di BESSEL, e il punto da cui si prende. changed: dopo una scelta (per ridisegnare)
    juce::PopupMenu audioInMenu (PluginHost& host, std::function<void()> changed);
    juce::String audioInText (const PluginHost& host); // "Audio in: Kick", "Audio in: none"

    // Automate ▾ nella striscia: la finestra principale apre la corsia di quella manopola sotto la sua traccia.
    // write: e la scrive muovendo la manopola mentre suona
    inline std::function<void (const PluginHost& host, const juce::String& parameterId, bool write)> onAutomate;
}
