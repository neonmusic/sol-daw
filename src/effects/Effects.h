#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Gli effetti di Sol DAW: come si chiamano e come se ne crea uno dal suo tipo (quello salvato nel brano)
namespace Effects
{
    struct Kind
    {
        juce::String type, name, shortName; // "utility", "Utility", "Util"
        juce::String category;              // la famiglia nel menu "+ effect": "Dynamics", "Modulation"...
    };

    const std::vector<Kind>& all();  // per famiglia, nell'ordine del menu "+ effect"
    juce::StringArray categories();  // le famiglie, in ordine

    std::unique_ptr<juce::AudioProcessor> create (const juce::String& type);
    juce::String nameOf (const juce::String& type);
    juce::String shortNameOf (const juce::String& type);
}
