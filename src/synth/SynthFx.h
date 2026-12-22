#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "../effects/DelayLine.h"

// Gli effetti di Sol Synth, dopo le voci, in fila: Age (il nastro vecchio di TAPE: più scuro, un po' saturo, il
// fruscio che segue il suono, ogni tanto un calo), CHORUS (I e II come i chorus degli anni '80, I+II veloce, WIDE
// largo), DELAY (a tempo del brano o in millisecondi, anche ping-pong fra sinistra e destra), SPACE (Room, Plate, Hall).
// Spenti non costano niente e non toccano il suono.
struct SynthFxSettings
{
    bool tape = false;
    float age = 0.3f;

    bool chorus = false;
    int chorusMode = 0;               // 0 I, 1 II, 2 I+II, 3 WIDE
    float chorusRate = 0.6f, chorusDepth = 0.5f, chorusMix = 0.5f;

    bool delay = false, delaySync = true, pingPong = true;
    double delayBeats = 0.75;         // con SYNC: quanti quarti
    float delayMs = 350.0f, feedback = 0.4f, tone = 0.6f, delayMix = 0.25f;

    bool space = false;
    int spaceType = 2;                // 0 Room, 1 Plate, 2 Hall
    float spaceSize = 0.6f, spaceDamp = 0.4f, spaceMix = 0.3f;

    double bpm = 120.0;

    bool anyOn() const { return (tape && age > 0.0f) || chorus || delay || space; }

    // Quanto suonano ancora gli effetti dopo l'ultima nota (secondi)
    double tailSeconds() const;
    double delaySeconds() const;
    static double reverbSeconds (int type, float size);
};

class SynthFx
{
public:
    struct Division
    {
        const char* name;
        double beats;
    };

    static const std::vector<Division>& delayDivisions(); // "1/2", "1/4.", "1/4", "1/4T", "1/8."...

    void prepare (double sampleRate); // la memoria (non sul thread audio)
    void process (juce::AudioBuffer<float>& buffer, const SynthFxSettings& settings);

private:
    void processAge (float* left, float* right, int n, float age);
    void processChorus (float* left, float* right, int n, const SynthFxSettings& s);
    void processDelay (float* left, float* right, int n, const SynthFxSettings& s);
    void processSpace (float* left, float* right, int n, const SynthFxSettings& s);
    float noise();

    double rate = 0.0;
    juce::uint32 seed = 0x1234567u;

    // Age
    std::array<float, 4> ageLow {};
    float ageFollower = 0.0f, dropNow = 1.0f, dropTarget = 1.0f;
    int dropCountdown = 0;

    // Chorus
    DelayLine chorusLeft, chorusRight;
    double chorusPhase = 0.0, chorusPhase2 = 0.0;
    std::array<float, 2> chorusDamp {};
    bool chorusWasOn = false;

    // Delay
    DelayLine delayLeft, delayRight;
    float delayNow = -1.0f;
    std::array<float, 2> delayDamp {};
    bool delayWasOn = false;

    // Space: otto linee che si mescolano (come lo Space di Sol Drum, ma stereo e con la Hall), il predelay, i
    // passa-tutto che sciolgono il suono all'ingresso
    static constexpr int numLines = 8;
    std::array<DelayLine, numLines> lines;
    std::array<float, numLines> lineLength {}, lineFeedback {}, lineDamp {};
    std::array<double, numLines> wobblePhase {};
    std::array<AllpassLine, 8> diffusers;
    DelayLine predelayLeft, predelayRight;
    int predelay = 1;
    float spaceDampCoefficient = 0.5f;
    int spaceType = -1;
    float spaceSize = -1.0f, spaceDamp = -1.0f;
    bool spaceWasOn = false;
};
