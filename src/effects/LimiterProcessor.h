#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "../Loudness.h"

// Limiter: il tetto. Il suono (alzato di Gain) non supera mai il Ceiling. Come lavora:
// - guarda avanti (lookahead: 1, 3 o 6 ms secondo Attack): sa che arriva una punta e scende in tempo, con una rampa
//   morbida; il suono esce in ritardo di quel tanto (il ritardo è dichiarato, latenza costante);
// - True peak: misura anche le punte fra un campione e l'altro (il suono rifatto a 4 volte i campioni), quelle che
//   fanno distorcere MP3 e streaming;
// - Release: torna su in modo musicale; con Auto il tempo si adatta: dopo un colpo breve torna in fretta, quando
//   schiaccia a lungo torna piano (niente "pompaggio");
// - Link: sinistra e destra scendono insieme (lo stereo resta fermo) o ognuna per sé;
// - Saturate: prima del limiter un clipper morbido (a 4 volte i campioni, niente sporco digitale) arrotonda le punte:
//   più forte senza schiacciare, un po' di grana.
// Per il pannello tiene la storia (punte in entrata e in uscita, riduzione) e misura la loudness (LUFS).
class LimiterProcessor final : public SolEffect
{
public:
    LimiterProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    static constexpr std::array<float, 3> lookaheadMs { 1.0f, 3.0f, 6.0f }; // Fast, Normal, Slow

    // I punti di partenza (tasto destro sul pannello)
    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    static constexpr int historySize = 300; // 5 secondi, 60 punti al secondo
    enum class History { input, output, reduction };
    float getHistory (History which, int index) const; // dB, dal più vecchio (0); la riduzione è positiva
    float getReduction (int channel) const { return reductionNow[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    Loudness::Meter& getLoudness() { return loudness; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Il minimo degli ultimi campioni (una coda "monotona": costa poco anche con finestre lunghe)
    struct SlidingMinimum
    {
        std::vector<float> values;
        std::vector<int> stamps;
        int mask = 0, head = 0, tail = 0, now = 0, window = 1;

        void allocate (int capacity);
        void reset();
        float push (float value) noexcept;
    };

    // Una linea di ritardo semplice (numeri interi)
    struct Ring
    {
        std::vector<float> data;
        int mask = 0, write = 0;

        void allocate (int samples);
        void clear() { std::fill (data.begin(), data.end(), 0.0f); }
        float exchange (float value, int delay) noexcept // scrive value, rende quello di delay campioni fa
        {
            data[(size_t) write] = value;
            const auto out = data[(size_t) ((write - delay) & mask)];
            write = (write + 1) & mask;
            return out;
        }
    };

    struct Channel
    {
        SlidingMinimum minimum;
        Ring average, gainDelay, audioDelay, peakDelay;
        double sum = 0.0;
        float releaseDb = 0.0f;
    };

    std::atomic<float>* gain = nullptr;
    std::atomic<float>* ceiling = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* autoRelease = nullptr;
    std::atomic<float>* link = nullptr;
    std::atomic<float>* saturate = nullptr;
    std::atomic<float>* truePeak = nullptr;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;
    std::unique_ptr<juce::dsp::Oversampling<float>> saturation, detection;
    juce::AudioBuffer<float> detectionCopy;
    int detectionLatency = 0, saturationLatency = 0, maxLookahead = 1, currentLookahead = -1;
    std::array<Channel, 2> channels;
    juce::SmoothedValue<float> smoothGain, smoothSaturate;
    float averageReduction = 0.0f;

    // Per il pannello
    std::array<std::array<std::atomic<float>, historySize>, 3> history {};
    std::atomic<int> historyWrite { 0 };
    int historyCount = 0;
    std::array<float, 3> historyPeak {};
    std::array<std::atomic<float>, 2> levels {}, reductionNow {};
    Loudness::Meter loudness;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LimiterProcessor)
};
