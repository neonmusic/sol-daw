#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "Sidechain.h"
#include "EqFilters.h"

// SOL RESONATOR: il suono che entra fa risuonare uno strumento accordato. Tre modi:
// - Strings: cinque corde (Karplus-Strong: una linea di ritardo lunga un periodo, con il filtro che le scurisce),
//   accordate su Root + Chord. Decay (quanto suonano), Bright, Pluck (solo gli attacchi le pizzicano), Spread;
// - Body: un oggetto che vibra (Beam, Marimba, String, Membrane, Plate, Pipe, Tube): fino a 24 modi, ognuno un
//   risuonatore a due poli con i rapporti di quell'oggetto. Tune, Decay, Material (legno: i modi alti muoiono
//   presto; metallo: suonano tutti), Hit (dove lo colpisci), Inharm (i modi si allargano: una campana);
// - Spectral: lo spettro del suono (2048 punti, ogni 256 campioni) è raccolto sulle note di una scala (in tutte le
//   ottave); ogni nota è un oscillatore che suona con l'energia raccolta e la tiene per Decay. Focus (quanto
//   stretto raccoglie), Shimmer (l'ottava sopra), Blur (le note si sfumano fra loro), Freeze (resta tutto fermo).
// Le note possono venire da una traccia MIDI (Notes ▾): le corde prendono le note tenute, il corpo l'ultima, lo
// spettro la loro scala. Input (taglia i bassi che entrano), Mix, Width, Output; niente ritardo.
class ResonatorProcessor final : public SolEffect,
                                 public Sidechain::NotesUser
{
public:
    ResonatorProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    void setStateInformation (const void* data, int sizeInBytes) override;
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 30.0; }

    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { strings, body, spectral };
    enum class Object { beam, marimba, string, membrane, plate, pipe, tube };
    static constexpr int numModes = 3, numStrings = 5, numObjects = 7, maxBodyModes = 24, numChords = 8, numScales = 11;
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hop = 256, lowestNote = 24, highestNote = 120;

    static juce::String modeName (Mode mode);
    static juce::String objectName (Object object);
    static juce::String chordName (int chord);
    static juce::String scaleName (int scale);
    static juce::String noteName (int note);   // "C2" (il Do centrale è C3, come nel resto di Sol)
    static const std::array<int, numStrings>& chordIntervals (int chord);
    static std::vector<float> objectRatios (Object object); // i rapporti dei modi, dal primo (1) in su
    static std::pair<int, int> plateShape (int which);        // Plate: quante pance in largo e in alto ha il modo

    Mode currentMode() const;

    // --- Le note ---
    int notesTrack() const override { return notesFrom.load(); }
    void setNotesTrack (int trackId); // un numero di traccia, Sidechain::thisTrackNotes o Sidechain::noNotes; si salva

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    int getStringNote (int string) const { return stringNotes[(size_t) juce::jlimit (0, numStrings - 1, string)].load(); }
    float getStringLevel (int string) const { return stringLevels[(size_t) juce::jlimit (0, numStrings - 1, string)].load(); }
    int getBodyNote() const { return bodyNote.load(); }
    int getBodyModes() const { return bodyModesShown.load(); }
    float getModeLevel (int which) const { return modeLevels[(size_t) juce::jlimit (0, maxBodyModes - 1, which)].load(); }
    float getNoteLevel (int note) const { return noteLevels[(size_t) juce::jlimit (0, 127, note)].load(); }
    bool isNoteAllowed (int note) const;
    bool isPlayingNotes() const { return playingNotes.load(); } // le note arrivano da una traccia MIDI (e ne è arrivata una)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readNotes (const juce::MidiBuffer& midi);
    void tuneStrings();
    void designBody();
    void chooseNotes();
    void processStrings (const float* input, float* left, float* right, int numSamples) noexcept;
    void processBody (const float* input, float* left, float* right, int numSamples) noexcept;
    void processSpectral (const float* input, float* left, float* right, int numSamples) noexcept;
    void analyse() noexcept;

    std::atomic<float>* mode = nullptr;
    std::atomic<float>* root = nullptr;
    std::atomic<float>* chord = nullptr;
    std::atomic<float>* decay = nullptr;
    std::atomic<float>* bright = nullptr;
    std::atomic<float>* pluck = nullptr;
    std::atomic<float>* spread = nullptr;
    std::atomic<float>* object = nullptr;
    std::atomic<float>* tune = nullptr;
    std::atomic<float>* bodyDecay = nullptr;
    std::atomic<float>* material = nullptr;
    std::atomic<float>* hit = nullptr;
    std::atomic<float>* inharm = nullptr;
    std::atomic<float>* key = nullptr;
    std::atomic<float>* scale = nullptr;
    std::atomic<float>* spectralDecay = nullptr;
    std::atomic<float>* focus = nullptr;
    std::atomic<float>* shimmer = nullptr;
    std::atomic<float>* blur = nullptr;
    std::atomic<float>* freeze = nullptr;
    std::atomic<float>* inputCut = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* output = nullptr;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;
    juce::AudioBuffer<float> wetBuffer;
    std::vector<float> inputBuffer;
    std::array<EqFilters::State, 2> cutStates {};
    juce::SmoothedValue<float> smoothMix, smoothOutput, smoothWidth;

    // Le note da una traccia MIDI
    std::array<bool, 128> held {};
    std::vector<int> heldNotes;        // le note tenute, in ordine
    std::vector<int> playedChord;      // le ultime note tenute (restano finché non ne arrivano altre)
    int lastNote = -1, listeningTo = Sidechain::noNotes;

    // Strings
    struct Strand
    {
        std::vector<float> line;
        int write = 0, length = 1;
        float allpass = 0.0f, apIn = 0.0f, apOut = 0.0f, previous = 0.0f, feedback = 0.0f, smoothing = 0.0f, gain = 0.0f, pan = 0.0f;
        float level = 0.0f;
        int note = -1;
        float tunedDecay = -1.0f, tunedBright = -1.0f;
    };

    std::array<Strand, numStrings> strings;
    float fastEnvelope = 0.0f, slowEnvelope = 0.0f;

    // Body
    struct BodyMode
    {
        float re = 0.0f, im = 0.0f, cosine = 1.0f, sine = 0.0f, radius = 0.0f, gain = 0.0f, panLeft = 0.7f, panRight = 0.7f, level = 0.0f;
    };

    std::array<BodyMode, maxBodyModes> bodyModes;
    int activeModes = 0;
    std::array<float, 7> designed { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };

    // Spectral
    struct Voice
    {
        float re = 1.0f, im = 0.0f, stepRe = 1.0f, stepIm = 0.0f;   // l'oscillatore (e la sua ottava sopra)
        float octaveRe = 1.0f, octaveIm = 0.0f, octaveStepRe = 1.0f, octaveStepIm = 0.0f;
        float amplitude = 0.0f, target = 0.0f, held = 0.0f, panLeft = 0.7f, panRight = 0.7f;
    };

    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, ring, frame, power;
    std::array<Voice, 128> voices;
    std::array<bool, 128> allowed {};
    int ringWrite = 0, untilAnalysis = hop;
    float spectralMakeup = 1.0f;

    std::atomic<int> notesFrom { Sidechain::noNotes }, bodyNote { 60 }, bodyModesShown { 0 };
    std::atomic<bool> playingNotes { false };
    std::array<std::atomic<int>, numStrings> stringNotes {};
    std::array<std::atomic<float>, numStrings> stringLevels {};
    std::array<std::atomic<float>, maxBodyModes> modeLevels {};
    std::array<std::atomic<float>, 128> noteLevels {};
    std::atomic<juce::uint64> allowedLow { 0 }, allowedHigh { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ResonatorProcessor)
};
