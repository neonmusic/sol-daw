#pragma once

#include "SolSynthProcessor.h"
#include <map>

// I suoni di Sol Synth: quelli di fabbrica (per categoria: Pad, Bass, Lead, Pluck, Keys, Brass, Arp, FX, Lab; per stile:
// Synthwave, Darksynth, Techno, Minimal, House, Trance, EDM, Drum and bass, Electro, Lo-fi, Ambient, Industrial), GENERATE (un suono nuovo di una categoria, pescato dentro i suoi confini: un basso
// resta un basso) e MUTATE (sposta di Amount il suono che hai). Un suono è una "patch": i valori dei parametri che
// cambia; tutti gli altri restano come in un Sol Synth nuovo. Il nome e la categoria stanno nello stato del synth
// (si salvano con il brano e con i preset).
namespace SynthDesign
{
    using Patch = std::map<juce::String, float>;

    struct Preset
    {
        juce::String name, category, style;
        Patch values;
    };

    const juce::StringArray& categories(); // "Pad", "Bass", "Lead", "Pluck", "Keys", "Brass", "Arp", "FX", "Lab"
    const juce::StringArray& styles();     // "Synthwave", "Darksynth", "Techno", "Minimal", "House"... (12, nell'ordine del menu)
    const std::vector<Preset>& factory();

    // Il suono sul synth: prima tutto come nuovo, poi i valori della patch (come girati a mano: si può automatizzare)
    void apply (SolSynthProcessor& synth, const Patch& patch, const juce::String& name, const juce::String& category);
    Patch current (const SolSynthProcessor& synth); // tutti i parametri, com'è adesso

    juce::String nameOf (const SolSynthProcessor& synth);     // "Neon Highway Pad" (vuoto: nessuno)
    juce::String categoryOf (const SolSynthProcessor& synth); // "Pad"

    Patch generate (const juce::String& category, juce::Random& random, juce::String& name);
    Patch mutate (const Patch& patch, float amount, juce::Random& random);
}
