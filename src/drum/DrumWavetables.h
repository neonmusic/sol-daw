#pragma once

#include <juce_core/juce_core.h>

// Le tabelle d'onda di ENGINE (l'onda WT di Tone 1 e Tone 2): 8 tabelle create dal codice, ognuna una fila di 16
// forme d'onda che cambiano poco a poco (Position sceglie dove, anche fra due forme). Ogni forma è fatta armonica per
// armonica, e ne esistono 9 versioni con sempre meno armoniche: per una nota alta si legge quella che non supera metà
// della frequenza di campionamento, così non frigge (niente aliasing).
// prepare() le calcola (una volta sola, sul thread della finestra: Sol Drum lo chiama quando nasce); il thread audio
// poi le legge soltanto.
namespace DrumWavetables
{
    constexpr int numTables = 8;
    constexpr int numFrames = 16;
    constexpr int frameSize = 1024;
    constexpr int numLevels = 9; // 256, 128, ... 1 armoniche

    const juce::StringArray& names(); // "Analog", "Pulse", "Vocal", "Metal", "Bell", "Digital", "Glass", "Grit"

    void prepare();

    // Il valore dell'onda: tabella, posizione da 0 a 1, fase in giri, la frequenza che suona (per le armoniche) e la
    // frequenza di campionamento
    float sample (int table, float position, double phase, double frequency, double sampleRate);

    // Una forma intera (per disegnarla): frameSize valori, con tutte le armoniche
    void frameAt (int table, float position, float* out);
}
