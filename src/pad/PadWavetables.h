#pragma once

#include <juce_core/juce_core.h>

// Le tabelle d'onda di Sol Pad (lo strato A, WAVE): 12 tabelle create dal codice, scure e lente, ognuna una fila di 32
// forme d'onda che cambiano poco a poco (Position sceglie dove, anche fra due forme). Come quelle di Sol Drum ENGINE:
// ogni forma è fatta armonica per armonica, in 9 versioni con sempre meno armoniche, così le note alte non friggono.
// prepare() le calcola una volta sola (sul thread della finestra, quando nasce il primo Sol Pad); il thread audio poi
// le legge soltanto.
namespace PadWavetables
{
    constexpr int numTables = 12;
    constexpr int numFrames = 32;
    constexpr int frameSize = 1024;
    constexpr int numLevels = 9; // 256, 128, ... 1 armoniche

    // "Ghosts", "Abyss", "Glass Choir", "Cold Organ", "Dead Signal", "Ash Bells", "Drowned Choir", "Iron Lung",
    // "Night Ferry", "Sea of Glass", "Static Saints", "Void Strings"
    const juce::StringArray& names();

    void prepare();

    // La versione giusta per una nota: con le armoniche che stanno sotto metà della frequenza di campionamento
    int levelFor (double frequency, double sampleRate);

    // Il valore dell'onda: tabella, posizione da 0 a 1, fase in giri, la versione (levelFor)
    float sample (int table, float position, double phase, int level);

    // Una forma intera (per disegnarla): frameSize valori, con tutte le armoniche
    void frameAt (int table, float position, float* out);
}
