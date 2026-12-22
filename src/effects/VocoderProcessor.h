#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "Sidechain.h"
#include "EqFilters.h"
#include "VocoderSynth.h"

// SOL VOCODER: la voce (il modulator) dà le parole a un altro suono (il carrier): il synth interno, suonato dalle note
// di una traccia MIDI (o da Drone, una nota ferma), oppure il suono di questa traccia o di un'altra (Key).
// - Le bande: da 8 a 32, fra 100 Hz e 8 kHz. Per ogni banda quanto è forte la voce (Attack, Release) decide quanto
//   passa la stessa banda del carrier, spostata dal Formant (e da Size). Il carrier si "appiattisce" prima (le sue
//   bande deboli si alzano): la voce si capisce, il volume segue la voce. Sens: sotto quella soglia una banda tace;
//   Response: bande larghe (morbide) o strette (taglienti); Unvoiced: sulle S, F, T il carrier diventa rumore;
//   HF Thru: le frequenze altissime della voce passano dritte; Stereo: le bande a sinistra e a destra;
// - sette algoritmi: Classic, Smooth (largo e morbido), Vintage (12 dB, saturato, un po' instabile), Robotic (le
//   bande a scatti), Choir (ogni banda respira per conto suo, il synth si moltiplica), Spectral (sullo spettro intero,
//   1024 punti: il più comprensibile, con un ritardo dichiarato), Creative (bande al contrario, trascinate);
// - Character: Size, Bright, Nasal, Breath, Robot, Choir; Freeze (le bande si fermano), Pitch (il synth si sposta);
//   FX leggeri (Chorus, Reverb); Width, Mix, Output.
class VocoderProcessor final : public SolEffect,
                               public Sidechain::User,
                               public Sidechain::NotesUser
{
public:
    VocoderProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    void setStateInformation (const void* data, int sizeInBytes) override;
    bool acceptsMidi() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;

    enum class Algorithm { classic, smooth, vintage, robotic, choir, spectral, creative };
    enum class Source { thisTrack, key, synth };
    static constexpr int numAlgorithms = 7, maxBands = 32, spectralOrder = 10, spectralSize = 1 << spectralOrder;
    static juce::String algorithmName (Algorithm algorithm);
    static float lowestHz() { return 100.0f; }
    static float highestHz() { return 8000.0f; }

    Source modulatorSource() const;
    Source carrierSource() const;    // se modulator e carrier chiedono la stessa cosa, il carrier diventa il synth

    // --- Key da un altro canale (il modulator o il carrier) ---
    Sidechain::Request request() const override;
    void setKeySource (Sidechain::Kind kind, int index); // si salva nel brano
    std::pair<Sidechain::Kind, int> getKeySource() const;
    bool isReceivingKey() const { return receivingKey.load(); }

    // --- Le note (il synth) ---
    int notesTrack() const override { return notesFrom.load(); }
    void setNotesTrack (int trackId); // un numero di traccia, Sidechain::thisTrackNotes o Sidechain::noNotes; si salva
    const VocoderSynth& getSynth() const { return synth; }

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    int getNumBands() const { return shownBands.load(); }
    float getBandLevel (int band) const { return bandLevels[(size_t) juce::jlimit (0, maxBands - 1, band)].load(); } // 0..1
    float getModulatorLevel() const { return modulatorLevel.load(); }
    float getCarrierLevel() const { return carrierLevel.load(); }
    float getOutputLevel() const { return outputLevel.load(); }
    float getUnvoiced() const { return unvoicedShown.load(); }   // quanto sono S, F, T adesso (0..1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readState();
    void designBands (int count, Algorithm algorithm);
    void processBands (const float* modulator, float* carrierLeft, float* carrierRight, int numSamples, Algorithm algorithm) noexcept;
    void processSpectral (const float* modulator, float* carrierLeft, float* carrierRight, int numSamples) noexcept;
    void spectralFrame() noexcept;
    float noise() noexcept;

    std::atomic<float>* modulator = nullptr;
    std::atomic<float>* modGain = nullptr;
    std::atomic<float>* modLowCut = nullptr;
    std::atomic<float>* drone = nullptr;
    std::atomic<float>* droneNote = nullptr;
    std::atomic<float>* carrier = nullptr;
    std::atomic<float>* wave1 = nullptr;
    std::atomic<float>* wave2 = nullptr;
    std::atomic<float>* tune2 = nullptr;
    std::atomic<float>* oscMix = nullptr;
    std::atomic<float>* unison = nullptr;
    std::atomic<float>* detune = nullptr;
    std::atomic<float>* cutoff = nullptr;
    std::atomic<float>* resonance = nullptr;
    std::atomic<float>* synthAttack = nullptr;
    std::atomic<float>* synthDecay = nullptr;
    std::atomic<float>* synthSustain = nullptr;
    std::atomic<float>* synthRelease = nullptr;
    std::atomic<float>* voiceMode = nullptr;
    std::atomic<float>* glide = nullptr;
    std::atomic<float>* algorithm = nullptr;
    std::atomic<float>* formant = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* bands = nullptr;
    std::atomic<float>* sens = nullptr;
    std::atomic<float>* response = nullptr;
    std::atomic<float>* unvoiced = nullptr;
    std::atomic<float>* hfThru = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* characterOn = nullptr;
    std::atomic<float>* size = nullptr;
    std::atomic<float>* bright = nullptr;
    std::atomic<float>* nasal = nullptr;
    std::atomic<float>* breath = nullptr;
    std::atomic<float>* robot = nullptr;
    std::atomic<float>* choir = nullptr;
    std::atomic<float>* freeze = nullptr;
    std::atomic<float>* pitch = nullptr;
    std::atomic<float>* fxOn = nullptr;
    std::atomic<float>* chorus = nullptr;
    std::atomic<float>* reverb = nullptr;
    std::atomic<float>* roomSize = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;
    VocoderSynth synth;
    juce::AudioBuffer<float> carrierBuffer, dryBuffer;
    std::vector<float> modulatorBuffer;

    // Le bande
    struct Band
    {
        EqFilters::Coefficients analysis, synthesis;
        std::array<EqFilters::State, 2> modulatorStates {};
        std::array<std::array<EqFilters::State, 2>, 2> carrierStates {}; // per lato
        float envelope = 0.0f, carrierEnvelope = 0.0f, held = 0.0f, breath = 1.0f, breathTarget = 1.0f, panLeft = 0.7f, panRight = 0.7f;
        int breathLeft = 0;
        std::vector<float> trail; // Creative: la voce di questa banda arriva un po' dopo
        int trailWrite = 0, trailLength = 1;
    };

    std::array<Band, maxBands> bandList;
    int numBands = 0, designedBands = -1, designedAlgorithm = -1;
    float designedShift = -100.0f, designedResponse = -1.0f;
    int holdCountdown = 0;
    bool twoStages = true;

    // La voce: il taglio dei bassi, il rivelatore di S, F, T, le frequenze altissime
    std::array<EqFilters::State, 2> lowCutStates {}, hissStates {}, bodyStates {}, thruStates {};
    EqFilters::Coefficients lowCutFilter, hissFilter, bodyFilter, thruFilter;
    float hissEnvelope = 0.0f, bodyEnvelope = 0.0f, voiceEnvelope = 0.0f, unvoicedAmount = 0.0f;

    // Character e Vintage: i filtri sul suono finale (per lato)
    enum Colour { brightFilter, nasalFilter, nasalDip, vintageFilter, numColours };
    std::array<EqFilters::Coefficients, numColours> colours;
    std::array<std::array<EqFilters::State, numColours>, 2> colourStates {};
    std::array<EqFilters::State, 2> breathStates {};
    EqFilters::Coefficients breathFilter;

    // Spectral
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, modulatorFifo, frame, modulatorSpectrum, envelopeTemp, frozenEnvelope, modulatorEnvelope, carrierEnvelopeSpectral;
    std::array<std::vector<float>, 2> carrierFifo, carrierSpectrum, accumulator, outFifo;
    std::array<std::vector<float>, 2> dryRing;   // Spectral: il suono pulito e la voce aspettano quanto lo spettro
    std::vector<float> modulatorRing;
    int rover = 0, ringWrite = 0;
    bool frozenReady = false;

    juce::dsp::Chorus<float> chorusEffect;
    juce::Reverb reverbEffect;
    juce::SmoothedValue<float> smoothMix, smoothOutput, smoothWidth, smoothGain;
    juce::uint32 seed = 987654u;

    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 }, notesFrom { Sidechain::noNotes };
    std::atomic<bool> receivingKey { false };
    std::array<std::atomic<float>, maxBands> bandLevels {};
    std::atomic<int> shownBands { 20 };
    std::atomic<float> modulatorLevel { 0.0f }, carrierLevel { 0.0f }, outputLevel { 0.0f }, unvoicedShown { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocoderProcessor)
};
