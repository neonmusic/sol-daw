#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Il piccolo synth dentro il Vocoder (il "carrier": il suono a cui la voce dà le parole). Due oscillatori (Saw,
// Square, Pulse, Sine, Noise) con l'Unison e il Detune, il filtro passa-basso con la risonanza, l'ADSR, Poly (8 voci,
// gli accordi) o Mono con il Glide. Suona le note che arrivano (MIDI); con Drone, senza note tiene una nota ferma:
// si sente subito qualcosa. Stereo: le voci dell'Unison si aprono a sinistra e a destra.
class VocoderSynth
{
public:
    enum class Wave { saw, square, pulse, sine, noise };
    static constexpr int numWaves = 5, maxVoices = 8, maxUnison = 5;
    static juce::String waveName (Wave wave);

    struct Settings
    {
        Wave wave1 = Wave::saw, wave2 = Wave::pulse;
        float tune2 = 0.0f;        // semitoni dell'oscillatore 2
        float oscMix = 0.3f;       // 0 = solo il primo, 1 = solo il secondo
        int unison = 1;
        float detune = 10.0f;      // cents fra le voci dell'Unison
        float cutoff = 12000.0f, resonance = 0.1f;
        float attack = 0.005f, decay = 0.3f, sustain = 1.0f, release = 0.15f; // secondi (sustain 0..1)
        bool mono = false;
        float glide = 0.0f;        // secondi
        float transpose = 0.0f;    // semitoni (il Pitch del Vocoder)
        bool drone = true;
        int droneNote = 48;
    };

    void prepare (double sampleRate);
    void reset();

    // Somma il suono in left e right, seguendo le note; firstSample: dove comincia questo pezzo nel blocco delle note
    void render (float* left, float* right, int numSamples, const juce::MidiBuffer& midi, const Settings& settings, int firstSample = 0) noexcept;

    bool isHeld (int note) const noexcept { return held[(size_t) juce::jlimit (0, 127, note)].load (std::memory_order_relaxed); }
    bool isDroning() const noexcept { return droning.load (std::memory_order_relaxed); }

private:
    struct Voice
    {
        int note = -1;
        bool active = false, releasing = false;
        float velocity = 1.0f, frequency = 0.0f, target = 0.0f;
        enum class Stage { attack, decay, sustain, release } stage = Stage::attack;
        float envelope = 0.0f;
        std::array<double, 2 * maxUnison> phases {};
        std::array<std::array<float, 2>, 2> filter {}; // per lato: i due stati del filtro
        juce::uint64 age = 0;
    };

    void noteOn (int note, float velocity, const Settings& settings) noexcept;
    void noteOff (int note, const Settings& settings) noexcept;
    void renderVoices (float* left, float* right, int start, int count, const Settings& settings) noexcept;
    float noise() noexcept;

    double sampleRate = 44100.0;
    std::array<Voice, maxVoices> voices;
    std::vector<int> monoStack;            // Mono: le note tenute, l'ultima suona
    juce::uint64 counter = 0;
    juce::uint32 seed = 1234567u;
    std::array<std::atomic<bool>, 128> held {};
    std::atomic<bool> droning { false };
    int heldCount = 0, droneNote = 48;
    bool droneOn = false;
};
