#include "IntroSound.h"
#include "IntroData.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#if SOL_INTRO_VOICE
 #include "IntroVoiceData.h"
#endif

namespace IntroSound
{
    namespace
    {
        constexpr float sunriseGain = 0.45f, voiceGain = 0.35f, loudest = 0.8f; // la voce più bassa (14/12: era 0,6)

        // Un WAV dentro il programma, letto tutto
        juce::AudioBuffer<float> read (const void* data, int size, double& sampleRate)
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true));

            if (reader == nullptr)
                return {};

            juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
            sampleRate = reader->sampleRate;
            return audio;
        }

        // Aggiunge source (mono o stereo) dentro target da start, con il volume gain
        void mixInto (juce::AudioBuffer<float>& target, const juce::AudioBuffer<float>& source, int start, float gain)
        {
            const auto length = std::min (source.getNumSamples(), target.getNumSamples() - start);

            for (int channel = 0; channel < target.getNumChannels() && length > 0; ++channel)
                target.addFrom (channel, start, source, std::min (channel, source.getNumChannels() - 1), 0, length, gain);
        }
    }

    bool hasVoice()
    {
       #if SOL_INTRO_VOICE
        return true;
       #else
        return false;
       #endif
    }

    Sound make (bool withVoice, int bars)
    {
        Sound sound;
        const auto sunrise = read (IntroData::sunrise_wav, IntroData::sunrise_wavSize, sound.sampleRate);
        juce::AudioBuffer<float> voice;

       #if SOL_INTRO_VOICE
        if (withVoice)
        {
            auto voiceRate = sound.sampleRate;
            voice = read (IntroVoiceData::voice_wav, IntroVoiceData::voice_wavSize, voiceRate);
        }
       #else
        juce::ignoreUnused (withVoice);
       #endif

        const auto voiceAt = (int) (voiceStart * sound.sampleRate);
        const auto length = std::max (sunrise.getNumSamples(), voice.getNumSamples() > 0 ? voiceAt + voice.getNumSamples() : 0);
        sound.audio.setSize (2, length);
        sound.audio.clear();
        mixInto (sound.audio, sunrise, 0, sunriseGain);

        if (voice.getNumSamples() > 0)
            mixInto (sound.audio, voice, voiceAt, voiceGain);

        if (const auto peak = sound.audio.getMagnitude (0, length); peak > loudest)
            sound.audio.applyGain (loudest / peak);

        sound.levels = levelsOf (sound.audio, sound.sampleRate, bars);
        return sound;
    }

    std::vector<std::vector<float>> levelsOf (const juce::AudioBuffer<float>& audio, double sampleRate, int bars)
    {
        constexpr int order = 11, size = 1 << order;
        constexpr float range = 45.0f; // dB tra la barra vuota e quella piena
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);

        const auto frames = (int) std::ceil (audio.getNumSamples() / sampleRate * framesPerSecond);
        std::vector<std::vector<float>> decibels ((size_t) frames, std::vector<float> ((size_t) bars, -200.0f));
        std::vector<float> data ((size_t) size * 2);
        auto loudest = -200.0f;

        // Le fasce: da 60 Hz a 12 kHz, larghe uguali a orecchio (in ottave)
        auto binOf = [&] (int edge)
        {
            const auto hertz = 60.0 * std::pow (200.0, (double) edge / bars);
            return juce::jlimit (1, size / 2 - 1, (int) std::round (hertz * size / sampleRate));
        };

        for (int frame = 0; frame < frames; ++frame)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            const auto centre = (int) (frame * sampleRate / framesPerSecond);

            for (int i = 0; i < size; ++i)
            {
                const auto at = centre - size / 2 + i;

                if (at >= 0 && at < audio.getNumSamples())
                    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                        data[(size_t) i] += audio.getSample (channel, at) / (float) audio.getNumChannels();
            }

            window.multiplyWithWindowingTable (data.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (data.data(), true);

            for (int bar = 0; bar < bars; ++bar)
            {
                const auto from = binOf (bar), to = std::max (from + 1, binOf (bar + 1));
                auto energy = 0.0f;

                for (int bin = from; bin < to; ++bin)
                    energy += data[(size_t) bin] * data[(size_t) bin];

                // + 3 dB per ottava: senza, i bassi coprirebbero tutto (come fanno gli analizzatori)
                const auto tilt = 3.0f * std::log2 (200.0f) * (float) bar / (float) bars;
                const auto db = 10.0f * std::log10 (energy / (float) (to - from) + 1.0e-12f) + tilt;
                decibels[(size_t) frame][(size_t) bar] = db;
                loudest = std::max (loudest, db);
            }
        }

        for (auto& frame : decibels)
            for (auto& value : frame)
                value = juce::jlimit (0.0f, 1.0f, (value - (loudest - range)) / range);

        return decibels;
    }
}
