#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "../AudioSample.h"
#include "Slices.h"
#include "../NoteChannel.h"

// Suono unico del Sol Sampler: risponde a tutte le note e a tutti i canali MIDI.
struct SolSamplerSound final : public juce::SynthesiserSound
{
    bool appliesToNote (int) override    { return true; }
    bool appliesToChannel (int) override { return true; }
};

// Come suona il campione in questo momento: lo prepara il processore all'inizio di ogni blocco
struct SamplerSettings
{
    const AudioSample* sample = nullptr; // nullptr = niente campione, le note tacciono
    bool oneShot = false;     // "One shot": suona fino alla fine anche se lasci il tasto
    const Slices::List* slices = nullptr; // modo Fette: ogni tasto dal C-3 suona una fetta
    bool sliceToEnd = false;  // Fette: la fetta suona tutta anche se lasci il tasto (altrimenti l'OFF la ferma)
    bool loop = false;        // "Loop": ripete il tratto del giro finché tieni il tasto (e durante il rilascio)
    bool reverse = false;     // "Reverse"
    int rootNote = 60;        // la nota che suona il campione alla sua altezza
    double tuneSemitones = 0.0; // semitoni e centesimi insieme
    float start = 0.0f, end = 1.0f, loopStart = 0.0f, loopEnd = 1.0f; // da 0 a 1 del campione
    juce::ADSR::Parameters envelope;
    float cutoff = 20000.0f;  // Hz
    float resonance = 0.0f;   // da 0 a 1
    float velocityAmount = 0.6f; // 0 = la forza del tasto non conta, 1 = conta tutta
};

// Una voce: legge il campione all'altezza della nota (interpolazione cubica), con inviluppo ADSR
// e filtro passa-basso risonante. Alla fine del campione sfuma in 2 ms per non fare "clic".
class SolSamplerVoice final : public juce::SynthesiserVoice
{
public:
    static constexpr double pitchBendRangeSemitones = 2.0;

    void setSettings (const SamplerSettings& newSettings) { settings = newSettings; }

    // Gli effetti dei colpi del Tracker che sono arrivati su ogni canale (li tiene il synth del Sol Sampler)
    void setChannelStates (const NoteChannel::States* states) { channelStates = states; }

    // Dove è arrivata, da 0 a 1 del campione; -1 se tace. Per le linee sulla forma d'onda.
    float getPosition() const;

    bool canPlaySound (juce::SynthesiserSound* sound) override;
    void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition) override;
    void stopNote (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int newPitchWheelValue) override;
    void controllerMoved (int, int) override {}
    void aftertouchChanged (int newAftertouchValue) override; // V nel Tracker: il volume di questa nota scivola
    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;
    using juce::SynthesiserVoice::renderNextBlock;

private:
    // Il tratto che suona, in campioni del file
    struct Region { double start, end, loopStart, loopEnd; bool loops; };
    Region regionFor (const AudioSample& sample) const;
    void updateStep();
    void updateFilter();
    void finish();

    SamplerSettings settings;
    const AudioSample* playing = nullptr; // il campione di questa nota
    juce::ADSR adsr;

    int noteNumber = 60;
    int sliceIndex = -1; // nel modo Fette: quale fetta suona questa nota
    double pitchBendSemitones = 0.0;
    double position = 0.0, step = 1.0; // in campioni del file
    float velocityGain = 1.0f;

    // Il colpo con i suoi effetti (Tracker, canali 2-16): la rotella larga, al contrario, pan, filtro, crush
    const NoteChannel::States* channelStates = nullptr;
    NoteChannel::State hit;
    bool fxChannel = false;
    NoteChannel::Crusher crusher;
    bool reversed() const { return settings.reverse != hit.reverse; }
    double bendFromWheel (int wheelValue) const;
    float pressureNow = 1.0f, pressureTarget = 1.0f, startVelocity = 1.0f; // l'aftertouch rispetto alla forza d'inizio
    bool keyReleased = false;

    // Filtro a variabili di stato (TPT), uno per lato
    float filterG = 0.0f, filterK = 1.4f;
    std::array<float, 2> ic1 {}, ic2 {};
};
