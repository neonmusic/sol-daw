// Test dei due EQ. EQ: spento lascia il suono uguale, un Bell alza la sua frequenza e non le altre, i tagli e la loro
// pendenza, il Notch, Mid/Side e un lato solo, Listen, l'Output, il grafico uguale al suono, accendere una banda
// senza scatti, il brano che ricorda tutto. Channel EQ: piatto lascia il suono uguale, Low/Mid/High, il Low cut, le
// curve adattive e la "spalla" degli shelf.

#include "../src/effects/ChannelEqProcessor.h"
#include "../src/effects/Effects.h"
#include "../src/effects/EqProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    float get (juce::AudioProcessor& processor, const juce::String& id)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                return ranged->convertFrom0to1 (ranged->getValue());

        return 0.0f;
    }

    // Un seno a hz per un secondo (a sinistra left, a destra right volte l'ampiezza); risponde con il volume
    // dell'ultimo quarto di secondo, in dB, per lato
    std::pair<float, float> run (juce::AudioProcessor& processor, double hz, float left = 1.0f, float right = 1.0f, float amplitude = 0.25f)
    {
        processor.reset();
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, blockSize);
        double sumLeft = 0.0, sumRight = 0.0;
        int counted = 0;
        const auto total = (int) rate;

        for (int start = 0; start < total; start += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const auto value = amplitude * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (start + i) / rate);
                buffer.setSample (0, i, value * left);
                buffer.setSample (1, i, value * right);
            }

            processor.processBlock (buffer, midi);

            if (start >= total * 3 / 4)
                for (int i = 0; i < blockSize; ++i)
                {
                    sumLeft += buffer.getSample (0, i) * buffer.getSample (0, i);
                    sumRight += buffer.getSample (1, i) * buffer.getSample (1, i);
                    ++counted;
                }
        }

        const auto reference = amplitude * amplitude / 2.0; // il volume del seno che entra
        const auto toDb = [&] (double sum, float side) { return juce::exactlyEqual (side, 0.0f) ? -200.0f : (float) (10.0 * std::log10 (std::max (1.0e-20, sum / counted) / (reference * side * side))); };
        return { toDb (sumLeft, left), toDb (sumRight, right) };
    }

    float gainAt (juce::AudioProcessor& processor, double hz)
    {
        return run (processor, hz).first;
    }

    std::unique_ptr<EqProcessor> makeEq()
    {
        auto eq = std::make_unique<EqProcessor>();
        eq->prepareToPlay (rate, blockSize);
        return eq;
    }

    std::unique_ptr<ChannelEqProcessor> makeChannelEq()
    {
        auto channelEq = std::make_unique<ChannelEqProcessor>();
        channelEq->prepareToPlay (rate, blockSize);
        return channelEq;
    }

    bool near (float value, float expected, float tolerance) { return std::abs (value - expected) <= tolerance; }

    void band (EqProcessor& eq, int index, EqFilters::Type type, float hz, float gain = 0.0f, float q = 0.71f, int slopeIndex = 1)
    {
        set (eq, EqProcessor::id ("type", index), (float) type);
        set (eq, EqProcessor::id ("freq", index), hz);
        set (eq, EqProcessor::id ("gain", index), gain);
        set (eq, EqProcessor::id ("q", index), q);
        set (eq, EqProcessor::id ("slope", index), (float) slopeIndex);
        set (eq, EqProcessor::id ("on", index), 1.0f);
    }
}

void runEqTests()
{
    std::cout << "\nEQ\n";

    {
        auto eq = makeEq();
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::Random random (7);

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < blockSize; ++i)
                buffer.setSample (channel, i, random.nextFloat() * 2.0f - 1.0f);

        juce::AudioBuffer<float> original (buffer);
        juce::MidiBuffer midi;
        eq->processBlock (buffer, midi);
        auto same = true;

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < blockSize; ++i)
                same = same && juce::exactlyEqual (buffer.getSample (channel, i), original.getSample (channel, i));

        check (same, "EQ appena messo (bande spente): il suono passa identico");
    }

    {
        auto eq = makeEq();
        band (*eq, 2, EqFilters::Type::bell, 1000.0f, 6.0f, 1.0f);
        const auto at1k = gainAt (*eq, 1000.0), at100 = gainAt (*eq, 100.0);
        check (near (at1k, 6.0f, 0.3f), "Bell +6 dB a 1 kHz: a 1 kHz sale di 6 dB (" + juce::String (at1k, 2) + ")");
        check (near (at100, 0.0f, 0.3f), "...e a 100 Hz resta uguale (" + juce::String (at100, 2) + ")");
        check (near (eq->totalDecibels (1000.0), at1k, 0.3f), "Il grafico dice quello che si sente (" + juce::String (eq->totalDecibels (1000.0), 2) + " dB)");
    }

    {
        auto eq = makeEq();
        band (*eq, 0, EqFilters::Type::lowCut, 200.0f, 0.0f, 0.71f, 1);
        const auto at50 = gainAt (*eq, 50.0), at2k = gainAt (*eq, 2000.0);
        check (at50 < -20.0f, "Low cut 24 dB a 200 Hz: 50 Hz scende molto (" + juce::String (at50, 1) + " dB)");
        check (near (at2k, 0.0f, 0.3f), "...e 2 kHz resta uguale (" + juce::String (at2k, 2) + ")");

        set (*eq, EqProcessor::id ("slope", 0), 0.0f);
        const auto gentle = gainAt (*eq, 100.0);
        set (*eq, EqProcessor::id ("slope", 0), 2.0f);
        const auto steep = gainAt (*eq, 100.0);
        check (steep < gentle - 20.0f, "Un'ottava sotto, 48 dB taglia molto più di 12 dB (" + juce::String (gentle, 1) + " / " + juce::String (steep, 1) + ")");
    }

    {
        auto eq = makeEq();
        band (*eq, 7, EqFilters::Type::highCut, 2000.0f, 0.0f, 0.71f, 1);
        check (gainAt (*eq, 8000.0) < -20.0f && near (gainAt (*eq, 200.0), 0.0f, 0.3f), "High cut a 2 kHz: 8 kHz scende, 200 Hz resta");
    }

    {
        auto eq = makeEq();
        band (*eq, 3, EqFilters::Type::notch, 1000.0f, 0.0f, 4.0f);
        check (gainAt (*eq, 1000.0) < -25.0f && near (gainAt (*eq, 300.0), 0.0f, 0.5f), "Notch a 1 kHz: 1 kHz sparisce, 300 Hz resta");
    }

    {
        auto eq = makeEq();
        band (*eq, 2, EqFilters::Type::bell, 1000.0f, 6.0f, 1.0f);
        set (*eq, EqProcessor::id ("where", 2), 3.0f); // Mid
        const auto centre = run (*eq, 1000.0, 1.0f, 1.0f).first;
        const auto sides = run (*eq, 1000.0, 1.0f, -1.0f).first;
        check (near (centre, 6.0f, 0.3f) && near (sides, 0.0f, 0.3f), "Una banda solo Mid: alza il suono al centro, non quello sui lati ("
                                                                        + juce::String (centre, 1) + " / " + juce::String (sides, 1) + ")");

        set (*eq, EqProcessor::id ("where", 2), 4.0f); // Side
        check (near (run (*eq, 1000.0, 1.0f, -1.0f).first, 6.0f, 0.3f) && near (run (*eq, 1000.0, 1.0f, 1.0f).first, 0.0f, 0.3f),
               "Una banda solo Side: alza i lati, non il centro");

        set (*eq, EqProcessor::id ("where", 2), 1.0f); // Left
        const auto [left, right] = run (*eq, 1000.0);
        check (near (left, 6.0f, 0.3f) && near (right, 0.0f, 0.3f), "Una banda solo Left: la destra resta uguale");
    }

    {
        auto eq = makeEq();
        band (*eq, 2, EqFilters::Type::bell, 1000.0f, 0.0f, 2.0f);
        eq->setListenBand (2);
        const auto inside = gainAt (*eq, 1000.0), outside = gainAt (*eq, 100.0);
        check (near (inside, 0.0f, 0.5f) && outside < -15.0f, "Listen: si sente solo la fascia della banda (" + juce::String (inside, 1) + " / "
                                                                  + juce::String (outside, 1) + ")");
        eq->setListenBand (-1);
        check (near (gainAt (*eq, 100.0), 0.0f, 0.3f), "Listen spento: si sente di nuovo tutto");
    }

    {
        auto eq = makeEq();
        set (*eq, "output", -6.0f);
        check (near (gainAt (*eq, 440.0), -6.0f, 0.1f), "Output -6 dB: il suono scende di 6 dB");
    }

    {
        // Accendere una banda mentre suona: nessuno scatto (il passo fra due campioni resta quello di un seno)
        auto eq = makeEq();
        set (*eq, EqProcessor::id ("type", 0), (float) EqFilters::Type::lowCut);
        set (*eq, EqProcessor::id ("freq", 0), 2000.0f);
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        auto previous = 0.0f, biggestStep = 0.0f;

        for (int block = 0; block < 20; ++block)
        {
            if (block == 10)
                set (*eq, EqProcessor::id ("on", 0), 1.0f);

            for (int i = 0; i < blockSize; ++i)
            {
                const auto value = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * (block * blockSize + i) / rate);
                buffer.setSample (0, i, value);
                buffer.setSample (1, i, value);
            }

            eq->processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
            {
                if (block > 0 || i > 0)
                    biggestStep = std::max (biggestStep, std::abs (buffer.getSample (0, i) - previous));

                previous = buffer.getSample (0, i);
            }
        }

        const auto sineStep = 0.5f * 2.0f * juce::MathConstants<float>::pi * 200.0f / (float) rate;
        check (biggestStep < sineStep * 1.5f, "Accendere una banda mentre suona: niente scatti");
    }

    {
        auto eq = makeEq();
        band (*eq, 4, EqFilters::Type::highShelf, 6000.0f, 3.5f, 0.9f, 2);
        set (*eq, EqProcessor::id ("where", 4), 4.0f);
        juce::MemoryBlock state;
        eq->getStateInformation (state);

        auto again = makeEq();
        again->setStateInformation (state.getData(), (int) state.getSize());
        check (again->settingsOf (4).on && again->settingsOf (4).type == EqFilters::Type::highShelf
                   && near (again->settingsOf (4).frequency, 6000.0f, 1.0f) && near (again->settingsOf (4).gain, 3.5f, 0.05f)
                   && again->settingsOf (4).slope == 48 && again->settingsOf (4).where == EqProcessor::Where::side,
               "Il brano ricorda le bande dell'EQ");
    }

    check (Effects::create ("eq") != nullptr && Effects::create ("channelEq") != nullptr && Effects::nameOf ("channelEq") == "Channel EQ",
           "EQ e Channel EQ sono nel menu degli effetti");

    std::cout << "\nChannel EQ\n";

    {
        auto channelEq = makeChannelEq();
        const auto flat100 = gainAt (*channelEq, 100.0), flat3k = gainAt (*channelEq, 3000.0);
        check (near (flat100, 0.0f, 0.01f) && near (flat3k, 0.0f, 0.01f), "Channel EQ piatto: il suono passa uguale");

        set (*channelEq, "low", 6.0f);
        check (gainAt (*channelEq, 40.0) > 4.5f && near (gainAt (*channelEq, 3000.0), 0.0f, 0.3f), "Low +6 dB: i bassi salgono, i medi no");
        set (*channelEq, "low", 0.0f);

        set (*channelEq, "midFreq", 2000.0f);
        set (*channelEq, "mid", -6.0f);
        check (near (gainAt (*channelEq, 2000.0), -6.0f, 0.3f), "Mid -6 dB a 2 kHz: a 2 kHz scende di 6 dB");
        set (*channelEq, "mid", 0.0f);

        set (*channelEq, "high", 6.0f);
        check (gainAt (*channelEq, 15000.0) > 4.5f && near (gainAt (*channelEq, 200.0), 0.0f, 0.3f), "High +6 dB: gli acuti salgono, i bassi no");
        set (*channelEq, "high", 0.0f);

        set (*channelEq, "lowCut", 1.0f);
        check (gainAt (*channelEq, 30.0) < -12.0f && near (gainAt (*channelEq, 1000.0), 0.0f, 0.3f), "Low cut: 30 Hz scende, 1 kHz resta");
        set (*channelEq, "lowCut", 0.0f);

        set (*channelEq, "output", 3.0f);
        check (near (gainAt (*channelEq, 1000.0), 3.0f, 0.1f), "Output +3 dB");
    }

    check (ChannelEqProcessor::midQ (2.0f) < ChannelEqProcessor::midQ (10.0f) && ChannelEqProcessor::shelfQ (2.0f) < ChannelEqProcessor::shelfQ (12.0f),
           "Curve adattive: un ritocco leggero è largo, uno forte si stringe");

    {
        // La spalla: un Low spinto alza i bassi e, appena sopra, scende un poco
        auto channelEq = makeChannelEq();
        set (*channelEq, "low", 12.0f);
        auto lowest = 0.0f;

        for (double hz = 150.0; hz < 1500.0; hz *= 1.05)
            lowest = std::min (lowest, channelEq->totalDecibels (hz));

        check (lowest < -0.3f && lowest > -3.0f, "Low spinto: la piccola spalla sopra i bassi (" + juce::String (lowest, 2) + " dB)");
        check (near (channelEq->totalDecibels (2000.0), get (*channelEq, "mid"), 0.5f), "...e i medi alti restano quasi uguali");
    }
}
