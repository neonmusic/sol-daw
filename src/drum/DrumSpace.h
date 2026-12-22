#pragma once

#include <juce_core/juce_core.h>
#include "DrumSounds.h"

// Lo Space di ENGINE: un piccolo riverbero o un'eco solo per un pad, dopo i suoi colpi (Sol Drum ne fa uno per ogni pad
// che lo usa). Room: una stanza, coda da 0,15 a 2 secondi; Plate: la piastra, più brillante e più lunga (da 0,4 a 5
// secondi); Echo: l'eco che rimbalza fra sinistra e destra (da 40 a 500 ms fra una ripetizione e l'altra).
// Il riverbero è una rete di otto linee di ritardo che si mescolano, con le code che si muovono appena: niente suono
// metallico. Quando non riceve più niente e la coda è finita si addormenta (non costa niente).
class DrumSpace
{
public:
    using Kind = DrumSounds::Recipe::Space;

    void prepare (double sampleRate); // prepara le linee (non sul thread audio)

    // Thread audio: il tipo e la grandezza (a ogni colpo del pad). Cambiando tipo la coda di prima sparisce
    void configure (Kind kind, float size);

    // Aggiunge il suono dello Space a left e right; hasInput: in questo blocco qualche colpo ci è arrivato
    void process (const float* inLeft, const float* inRight, float* left, float* right, int numSamples, bool hasInput);

    bool isAwake() const { return awake; }
    bool isPrepared() const { return rate > 0.0; }

    // Quanto dura la coda di un tipo con quella grandezza (in secondi), e il tempo dell'eco
    static double tailSeconds (Kind kind, float size);
    static double reverbSeconds (Kind kind, float size);
    static double echoSeconds (float size);

private:
    static constexpr int numLines = 8;

    void clear();
    void update();
    float readLine (int line, double delay) const;

    double rate = 0.0;
    Kind kind = Kind::off;
    float size = -1.0f;
    bool awake = false;
    juce::int64 quietSamples = 0, tailSamples = 0;

    // Il riverbero: le otto linee (un solo buffer), quanto è lunga ognuna, quanto torna indietro, il filtro che scurisce
    std::vector<float> lines;
    int lineSize = 0, writeIndex = 0;
    std::array<double, numLines> lengths {};
    std::array<float, numLines> feedback {}, damping {};
    float dampCoefficient = 0.5f;
    std::array<double, numLines> wobblePhase {};
    double wobbleDepth = 0.0;

    // All'ingresso: quattro filtri passa-tutto che sciolgono il colpo
    std::vector<float> diffusers;
    int diffuserSize = 0;
    std::array<int, 4> diffuserLengths {};
    std::array<int, 4> diffuserIndex {};

    // L'eco: due linee, una per lato
    std::vector<float> echoLeft, echoRight;
    int echoSize = 0, echoIndex = 0;
    double echoDelay = 0.0;
    float echoDampLeft = 0.0f, echoDampRight = 0.0f;
};
