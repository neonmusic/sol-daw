#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

// Quanto è forte un suono per l'orecchio, in LUFS: la misura delle radio e di Spotify (ITU BS.1770, EBU R128).
// Prima il filtro "K", che imita l'orecchio (gli acuti contano un po' di più, i bassissimi quasi niente);
// poi la media dei quadrati a blocchi di 400 ms, scartando il silenzio e i pezzi molto più piani del resto.
// Serve alla traccia di riferimento: si abbassa (o si alza) della differenza con il tuo pezzo.
namespace Loudness
{
    constexpr double stepSeconds = 0.1; // pezzi da 100 ms: quattro di fila fanno un blocco da 400 ms

    // Il filtro K per un lato: due filtri in fila (acuti un po' su, bassissimi giù)
    class KFilter
    {
    public:
        void prepare (double sampleRate);
        void reset() { shelf.z1 = shelf.z2 = highPass.z1 = highPass.z2 = 0.0; }

        float process (float x)
        {
            return (float) highPass.process (shelf.process (x));
        }

    private:
        struct Biquad
        {
            double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
            double z1 = 0.0, z2 = 0.0;

            double process (double x)
            {
                const auto y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        };

        Biquad shelf, highPass;
    };

    // La forza di tutto, dai pezzi da 100 ms (media dei quadrati, sinistro + destro, dopo il filtro K).
    // Vuoto se non c'è almeno un blocco da 400 ms che non sia silenzio.
    std::optional<double> integrated (const std::vector<double>& stepPowers);

    // I pezzi da 100 ms di un suono intero (stereo; un solo canale vale per tutti e due i lati).
    // shouldStop interrompe un calcolo lungo (dà quello che ha fatto fino a lì).
    std::vector<double> stepsOf (const juce::AudioBuffer<float>& audio, double sampleRate, const std::function<bool()>& shouldStop = {});

    // La misura mentre suona, sul thread audio: i pezzi da 100 ms vanno alla finestra senza blocchi
    class Meter
    {
    public:
        void prepare (double sampleRate);                                       // prima di process
        void process (const juce::AudioBuffer<float>& buffer, int numSamples);  // thread audio
        void takeSteps (std::vector<double>& into);                             // thread della finestra

    private:
        static constexpr int capacity = 512; // 51 secondi: la finestra li prende 30 volte al secondo
        std::array<KFilter, 2> filters;
        double sum = 0.0;
        int counted = 0, stepLength = 4800;
        juce::AbstractFifo fifo { capacity };
        std::array<double, capacity> steps {};
    };
}
