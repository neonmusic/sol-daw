#pragma once

#include <juce_core/juce_core.h>

class SolPadProcessor;

// Le idee di Sol Pad, come GENERATE e MUTATE degli altri strumenti di Sol DAW. GENERATE fa un pad nuovo di uno stile
// (Dark, Deep, Warm, Alien, Cinematic, Lab, Glass, Choir, Synthwave, Ambient): ogni stile ha le sue tabelle, i suoi
// rumori, il suo filtro, i suoi tempi e i suoi movimenti, e dentro quei confini tutto è a caso. MUTATE prende il suono
// che c'è e lo sposta un po' (Amount dice quanto). Tutti e due danno anche un nome al suono e lo portano allo stesso
// volume degli altri (lo suonano di nascosto un attimo e lo misurano).
namespace PadDesign
{
    // I valori dei parametri (in unità vere: Hz, secondi, la scelta come numero), uno per parametro che cambia
    using Values = std::vector<std::pair<juce::String, float>>;

    const juce::StringArray& styles();

    Values generate (const juce::String& style, juce::Random& random);
    Values mutate (const SolPadProcessor& pad, float amount, juce::Random& random);

    // Un nome scuro e lontano ("Drowned Harbour", "Pale Orbit")
    juce::String nameFor (juce::Random& random);

    // Il volume che porta questo suono alla forza dei suoni di fabbrica (un accordo misurato dopo l'attacco);
    // quiet: true se anche al massimo resta troppo piano (un suono da scartare)
    float levelledVolume (const Values& values, bool* quiet = nullptr);
}
