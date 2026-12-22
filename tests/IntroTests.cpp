// Test dell'introduzione: il suono (l'alba di Sol Synth, piano), le barre che ballano sul suono vero, le impostazioni
#include "../src/IntroSound.h"
#include "../src/AppSettings.h"
#include "TestCheck.h"

void runIntroTests()
{
    std::cout << "Introduzione\n";

    {
        const auto sound = IntroSound::make (false, 8);
        const auto seconds = sound.audio.getNumSamples() / sound.sampleRate;
        const auto peak = sound.audio.getMagnitude (0, sound.audio.getNumSamples());
        check (sound.audio.getNumChannels() == 2 && seconds > 3.3 && seconds < 4.0 && peak > 0.1f && peak <= 0.8f,
               "l'alba: stereo, " + juce::String (seconds, 2) + " s, piano (punto più forte " + juce::String (peak, 2) + ")");

        auto inRange = true;

        for (const auto& frame : sound.levels)
            for (auto value : frame)
                inRange = inRange && value >= 0.0f && value <= 1.0f;

        const auto expectedFrames = (size_t) std::ceil (seconds * IntroSound::framesPerSecond);
        check (sound.levels.size() == expectedFrames && sound.levels.front().size() == 8 && inRange,
               "le barre: una riga per fotogramma (60 al secondo), 8 barre da 0 a 1");

        auto average = [&sound] (size_t from, size_t to)
        {
            auto sum = 0.0f;

            for (auto f = from; f < to; ++f)
                for (auto value : sound.levels[f])
                    sum += value;

            return sum / (float) ((to - from) * sound.levels[from].size());
        };

        check (average (0, 3) < average (60, 90) && average (60, 90) > 0.3f,
               "le barre salgono con il suono (all'inizio quasi ferme, dopo un secondo ballano)");

        // Un suono solo acuto fa ballare le barre di destra, uno basso quelle di sinistra
        juce::AudioBuffer<float> high (2, 48000), low (2, 48000);

        for (int i = 0; i < 48000; ++i)
            for (int channel = 0; channel < 2; ++channel)
            {
                high.setSample (channel, i, 0.5f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 9000.0f / 48000.0f));
                low.setSample (channel, i, 0.5f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 80.0f / 48000.0f));
            }

        const auto highLevels = IntroSound::levelsOf (high, 48000.0, 8)[30], lowLevels = IntroSound::levelsOf (low, 48000.0, 8)[30];
        check (highLevels[7] > highLevels[0] + 0.3f && lowLevels[0] > lowLevels[7] + 0.3f, "i bassi a sinistra (rosso), gli acuti a destra (violetto)");
    }

    if (IntroSound::hasVoice())
    {
        const auto plain = IntroSound::make (false, 8), spoken = IntroSound::make (true, 8);
        const auto at = (int) (1.6 * spoken.sampleRate), length = (int) (0.6 * spoken.sampleRate);
        check (spoken.audio.getRMSLevel (0, at, length) > plain.audio.getRMSLevel (0, at, length) * 1.2f
                   && spoken.audio.getMagnitude (0, spoken.audio.getNumSamples()) <= 0.8f,
               "con la voce: \"This is your sound\" si sente sopra l'alba, sempre piano");
    }

    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolIntroTest");
        folder.deleteRecursively();
        folder.createDirectory();
        juce::PropertiesFile::Options options;
        options.applicationName = "prova";
        options.filenameSuffix = ".settings";
        juce::PropertiesFile settings (folder.getChildFile ("prova.settings"), options);

        const auto initial = AppSettings::readGeneral (settings);
        check (initial.showIntro && initial.introSound && initial.introVoice, "all'inizio l'introduzione è accesa, con il suono");

        auto changed = initial;
        changed.showIntro = false;
        changed.introSound = false;
        AppSettings::writeGeneral (settings, changed);
        const auto reread = AppSettings::readGeneral (settings);
        check (! reread.showIntro && ! reread.introSound && reread.introVoice, "spenta in Impostazioni resta spenta");
        folder.deleteRecursively();
    }
}
