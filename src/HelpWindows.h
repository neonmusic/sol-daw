#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Le finestre del menu Aiuto
namespace HelpWindows
{
    // Tutte le scorciatoie, divise per zona, con una casella per cercare. Una sola aperta alla volta.
    void showShortcuts (juce::Component& parent);

    // Nome, versione, chi l'ha fatta e con cosa
    void showAbout (juce::Component& parent);
}
