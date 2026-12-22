#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// I due effetti nuovi di Sol Pad, comandati dalle macro Shimmer e Freeze.
// Una nuvola di riverbero (otto linee che si mescolano, appena ondeggianti) è il cuore di tutti e due.
namespace PadFx
{
    class Cloud
    {
    public:
        void prepare (double sampleRate);
        void clear();

        // Quanto dura la coda (secondi a -60 dB; infinita: niente si perde) e quanto si scuriscono le ripetizioni
        void set (double seconds, float damping, bool endless);

        // Un campione stereo dentro, uno fuori
        void process (float inLeft, float inRight, float& outLeft, float& outRight);

    private:
        static constexpr int numLines = 8;
        std::array<std::vector<float>, numLines> lines;
        std::array<int, numLines> writes {};
        std::array<float, numLines> lengths {}, gains {}, damp {};
        std::array<double, numLines> wobble {};
        int mask = 0;
        double rate = 44100.0;
        float dampCoefficient = 0.3f;
    };

    // Shimmer: il suono entra in un riverbero che lo rimanda su di un'ottava, giro dopo giro: sale come luce
    class Shimmer
    {
    public:
        void prepare (double sampleRate);
        void process (juce::AudioBuffer<float>& buffer, float amount);
        bool isSounding() const { return sounding; }

    private:
        float shift (int channel, float input);

        Cloud cloud;
        std::array<std::vector<float>, 2> shiftBuffers;
        std::array<int, 2> shiftWrite {};
        double shiftPhase = 0.0, window = 2400.0, rate = 44100.0;
        std::array<float, 2> loop {}, highPass {};
        float amountNow = 0.0f;
        int quiet = 0;
        bool sounding = false;
    };

    // Freeze: una nuvola che a metà corsa è una coda lunghissima e in cima non finisce più (e non prende più suono
    // nuovo): tu suoni sopra, la nuvola resta
    class Freeze
    {
    public:
        void prepare (double sampleRate);
        void process (juce::AudioBuffer<float>& buffer, float amount);
        bool isSounding() const { return sounding; }

    private:
        Cloud cloud;
        float amountNow = 0.0f, inputNow = 1.0f; // l'ingresso si chiude piano: la nuvola prende gli ultimi due secondi
        double rate = 44100.0;
        int quiet = 0;
        bool sounding = false;
    };
}
