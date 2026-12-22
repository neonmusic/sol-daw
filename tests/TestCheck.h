#pragma once

#include <juce_core/juce_core.h>
#include <iostream>

// Controllo minimo per i test: stampa OK o ERRORE e conta gli errori.
inline int& testFailures()
{
    static int failures = 0;
    return failures;
}

inline void check (bool condition, const juce::String& description)
{
    std::cout << (condition ? "  OK    " : "  ERRORE ") << description << "\n";

    if (! condition)
        ++testFailures();
}
