#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "Sidechain.h"
#include "EffectPresets.h"

// Compressor: abbassa il suono quando supera la soglia (Threshold), di quanto dice il Ratio, con la piega morbida del
// Knee. Il suo carattere:
// - Color: una saturazione calda, come una valvola, che si sente di più quando comprime di più;
// - Release: quanto ci mette a tornare su, con una curva a "bolla" (due stadi: resta giù un momento, poi risale
//   morbido): il pumping;
// - Auto release: oltre al rilascio veloce ce n'è uno lento che cresce con la compressione lunga: le note lunghe non
//   "pompano", ma quando il suono smette (fra un colpo e l'altro) il rilascio è libero;
// - Mix: parte del suono resta senza compressione (compressione parallela): botta senza perdere la dinamica;
// - Auto gain: rimette il volume perso, per confrontare a orecchio;
// - Sidechain: lo comanda il suono di un altro canale (la cassa che fa "pompare" il basso), con un filtro per
//   scegliere su che frequenze ascolta, il suo Gain e il Mix fra il suono proprio e quello della sorgente.
// Per il pannello tiene da parte i livelli, la riduzione, la sua storia (4 secondi) e il suono della sorgente.
class CompressorProcessor final : public SolEffect,
                                  public Sidechain::User
{
public:
    CompressorProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorEditor* createEditor() override;

    // --- Sidechain ---
    Sidechain::Request request() const override;
    void setSidechainSource (Sidechain::Kind kind, int index); // finestra: si salva nel brano
    std::pair<Sidechain::Kind, int> getSidechainSource() const;

    enum class Filter { highPass, bandPass, lowPass, bell };
    static constexpr float bellGainDb = 12.0f; // il Bell alza la sua fascia: il compressore ascolta soprattutto lì

    // I coefficienti del filtro del sidechain (anche per disegnarne la curva)
    static juce::dsp::IIR::Coefficients<float>::Ptr filterFor (Filter type, double sampleRate, float frequency, float q);
    static std::array<float, 6> arrayFor (Filter type, double sampleRate, float frequency, float q);

    // I preset di fabbrica: il pumping (con il sidechain della cassa), la colla, la batteria, il basso, la voce...
    static const std::vector<EffectPresets::Factory>& factoryPresets();

    // Quanti dB toglie la curva a un suono di inputDb (con soglia, ratio e knee di adesso)
    float reductionFor (float inputDb) const;
    static float reductionFor (float inputDb, float threshold, float ratio, float knee);

    // --- Per il pannello ---
    static constexpr int historySize = 240;   // 4 secondi, 60 valori al secondo
    static constexpr int sourceSize = 2048;   // gli ultimi campioni della sorgente, per vederne le frequenze

    float getReduction() const { return reduction.load(); }       // dB tolti adesso (positivo)
    float getDetectorDb() const { return detectorDb.load(); }     // il livello che il compressore sente
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getHistory (int index) const;   // dal più vecchio (0) al più nuovo: dB tolti
    float getSourceSample (int index) const;
    bool isReceivingSidechain() const { return receivingSidechain.load(); }
    double getSampleRate() const { return currentSampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readSource();

    std::atomic<float>* threshold = nullptr;
    std::atomic<float>* ratio = nullptr;
    std::atomic<float>* knee = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* autoRelease = nullptr;
    std::atomic<float>* detector = nullptr;
    std::atomic<float>* color = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* autoGain = nullptr;
    std::atomic<float>* sidechainOn = nullptr;
    std::atomic<float>* sidechainTap = nullptr;
    std::atomic<float>* sidechainGain = nullptr;
    std::atomic<float>* sidechainMix = nullptr;
    std::atomic<float>* sidechainListen = nullptr;
    std::atomic<float>* eqOn = nullptr;
    std::atomic<float>* eqType = nullptr;
    std::atomic<float>* eqFrequency = nullptr;
    std::atomic<float>* eqQ = nullptr;

    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 };

    double currentSampleRate = 44100.0;
    float fastReduction = 0.0f, slowReduction = 0.0f, smoothReduction = 0.0f, meanSquare = 0.0f;
    std::array<float, 2> dcIn {}, dcOut {};
    juce::SmoothedValue<float> mixValue, outputGain, makeupGain;
    std::array<juce::dsp::IIR::Filter<float>, 2> eq;
    Filter currentType = Filter::highPass;
    float currentFrequency = -1.0f, currentQ = -1.0f;

    // Per il pannello
    std::atomic<float> reduction { 0.0f }, detectorDb { -100.0f };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::array<std::atomic<float>, historySize> history {};
    std::atomic<int> historyWrite { 0 };
    int historyCount = 0;
    float historyMax = 0.0f;
    std::array<std::atomic<float>, sourceSize> source {};
    std::atomic<int> sourceWrite { 0 };
    std::atomic<bool> receivingSidechain { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompressorProcessor)
};
