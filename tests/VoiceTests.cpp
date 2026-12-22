// Test di Sol Voice (solo con SOL_PERSONAL_VOICE): quello che si chiede a Piper e a espeak-ng (velocità, altezza,
// espressione, pause, monotono, i segni speciali della frase), le voci trovate nelle cartelle, la voce finale
// (all'altezza giusta, senza silenzi, a -1 dB), il nome del file, i COLOR e, se i programmi ci sono, una frase vera.
// SING: il testo in pezzi (parole, sillabe giapponesi), le parole sulle note, la melodia una nota alla volta, il
// progetto per OpenUtau, i recenti di OpenUtau e le voci DiffSinger trovate.

#include "../src/voice/SolVoice.h"
#include "../src/voice/SolSing.h"
#include "../src/effects/Effects.h"
#include "TestCheck.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
    juce::AudioBuffer<float> sine (double rate, double hz, double seconds, double silence)
    {
        const auto lead = (int) (silence * rate), length = (int) (seconds * rate);
        juce::AudioBuffer<float> buffer (1, lead * 2 + length);
        buffer.clear();

        for (int i = 0; i < length; ++i)
            buffer.setSample (0, lead + i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));

        return buffer;
    }

    // La frequenza dagli zeri che salgono
    double frequencyOf (const juce::AudioBuffer<float>& buffer, double rate)
    {
        const auto* data = buffer.getReadPointer (0);
        int crossings = 0, first = -1, last = -1;

        for (int i = 1; i < buffer.getNumSamples(); ++i)
            if (data[i - 1] < 0.0f && data[i] >= 0.0f && std::abs (data[i]) + std::abs (data[i - 1]) > 0.01f)
            {
                if (first < 0)
                    first = i;

                last = i;
                ++crossings;
            }

        return crossings > 1 ? (crossings - 1) * rate / (last - first) : 0.0;
    }

    float energyAbove (const juce::AudioBuffer<float>& buffer, float hz)
    {
        // Un passa-alto semplice: quello che resta è la parte acuta
        const auto coefficient = std::exp (-juce::MathConstants<float>::twoPi * hz / (float) SolVoice::outputRate);
        float low = 0.0f, energy = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto sample = buffer.getSample (0, i);
            low = sample + coefficient * (low - sample);
            energy += (sample - low) * (sample - low);
        }

        return energy;
    }
}

void runVoiceTests()
{
    std::cout << "\nSol Voice\n";

    // --- Quello che si chiede ai programmi ---
    {
        const auto text = SolVoice::ssml ("Rock & roll <now>. Second line!\nThird", 0.0f, 0.5f);
        check (text.startsWith ("<speak>") && text.endsWith ("</speak>") && text.contains ("Rock &amp; roll &lt;now&gt;.<break time=\"600ms\"/>")
                   && text.contains ("line!<break") && text.contains ("Third<break") && ! text.contains ("prosody"),
               "espeak: i segni speciali non rompono la frase, una pausa dopo ogni frase e a capo, niente monotono a 0");

        const auto flat = SolVoice::ssml ("Robot", 1.0f, 0.0f);
        check (flat.contains ("<prosody range=\"0%\">") && flat.contains ("<break time=\"0ms\"/>"), "MONOTONE tutto su: una nota sola (range 0 %)");

        SolVoice::Settings settings;
        settings.text = "Hello";
        settings.pitch = 12.0f;
        settings.speed = 1.0f;
        settings.expression = 0.0f;
        settings.pauses = 1.0f;
        SolVoice::Voice voice;
        voice.engine = SolVoice::Engine::piper;
        voice.model = juce::File ("/voices/en_US-ryan-high.onnx");
        const auto piper = SolVoice::piperArguments (juce::File ("/bin/piper"), voice, settings, juce::File ("/w/p.txt"), juce::File ("/w/v.wav"));
        auto valueOf = [&piper] (const char* name) { return piper[piper.indexOf (name) + 1]; };
        check (piper[0] == "/bin/piper" && valueOf ("-m") == "/voices/en_US-ryan-high.onnx" && valueOf ("-i") == "/w/p.txt" && valueOf ("-f") == "/w/v.wav"
                   && std::abs (valueOf ("--length-scale").getDoubleValue() - 2.0) < 1.0e-3 && std::abs (valueOf ("--noise-scale").getDoubleValue() - 0.1) < 1.0e-3
                   && std::abs (valueOf ("--sentence-silence").getDoubleValue() - 1.2) < 1.0e-3,
               "Piper: un'ottava su = la voce lunga il doppio (il ricampionamento la riporta giusta), Expression 0 piatta, pause 1.2 s");

        settings.pitch = 0.0f;
        settings.speed = 2.0f;
        voice.engine = SolVoice::Engine::espeak;
        voice.espeakName = "it+f3";
        const auto espeak = SolVoice::espeakArguments (juce::File ("/usr/bin/espeak-ng"), voice, settings, juce::File ("/w/v.wav"));
        check (espeak[espeak.indexOf ("-v") + 1] == "it+f3" && espeak[espeak.indexOf ("-s") + 1] == "350" && espeak.contains ("-m")
                   && espeak[espeak.size() - 1].startsWith ("<speak>"),
               "espeak: la voce con la variante, Speed x2 = 350 parole al minuto, la frase in SSML");
    }

    // --- Le voci ---
    {
        const auto espeak = SolVoice::espeakVoices();
        juce::StringArray ids;

        for (const auto& voice : espeak)
            ids.addIfNotAlreadyThere (voice.id);

        check (espeak.size() == 27 && ids.size() == 27 && espeak[0].espeakName == "it" && espeak[1].label() == juce::String::fromUTF8 ("Female \xc2\xb7 Italian"),
               "espeak: 9 voci per italiano, inglese US e UK, tutte diverse");

        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTestVoci");
        root.deleteRecursively();
        const auto first = root.getChildFile ("a"), second = root.getChildFile ("b");
        first.createDirectory();
        second.createDirectory();
        first.getChildFile ("en_US-ryan-high.onnx").replaceWithText ("x");
        first.getChildFile ("en_US-ryan-high.onnx.json").replaceWithText (R"({"dataset":"ryan","language":{"code":"en_US","name_english":"English"}})");
        first.getChildFile ("no-json.onnx").replaceWithText ("x");
        second.getChildFile ("it_IT-serena-medium.onnx").replaceWithText ("x");
        second.getChildFile ("it_IT-serena-medium.onnx.json").replaceWithText (R"({"dataset":"serena","language":{"code":"it_IT","name_english":"Italian"}})");
        second.getChildFile ("en_US-ryan-high.onnx").replaceWithText ("x");
        second.getChildFile ("en_US-ryan-high.onnx.json").replaceWithText ("{}");

        const auto piper = SolVoice::piperVoices ({ first, second });
        check (piper.size() == 2 && piper[0].name == "Serena (woman)" && piper[0].language == "Italian" && piper[1].name == "Ryan (man)"
                   && piper[1].language == "English US" && piper[1].model == first.getChildFile ("en_US-ryan-high.onnx"),
               "Piper: le voci con il loro .json, prima l'italiano; senza .json o due volte la stessa: non contano");
        root.deleteRecursively();
    }

    // --- La voce finale ---
    {
        const auto raw = sine (22050.0, 200.0, 1.0, 0.5);
        const auto voice = SolVoice::finish (raw, 22050.0, SolVoice::pitchRatio (12.0f));
        const auto seconds = voice.getNumSamples() / SolVoice::outputRate;
        check (std::abs (frequencyOf (voice, SolVoice::outputRate) - 400.0) < 4.0 && seconds > 0.5 && seconds < 0.56,
               "Pitch +12: un'ottava sopra e lunga la metà, il silenzio prima e dopo tolto (ne restano 20 ms) ("
                   + juce::String (frequencyOf (voice, SolVoice::outputRate), 1) + " Hz, " + juce::String (seconds, 3) + " s)");
        check (std::abs (juce::Decibels::gainToDecibels (voice.getMagnitude (0, 0, voice.getNumSamples())) + 1.0f) < 0.3f
                   && std::abs (voice.getSample (0, 0)) < 1.0e-4f && std::abs (voice.getSample (0, voice.getNumSamples() - 1)) < 1.0e-4f,
               "La voce arriva a -1 dB e comincia e finisce nel silenzio (niente scatti)");
    }

    // --- Il nome del file ---
    check (SolVoice::fileNameFor ("Ciao, Franco! Sono Sol.") == "Ciao Franco Sono Sol"
               && SolVoice::fileNameFor (juce::String::fromUTF8 ("Citt\xc3\xa0 / perch\xc3\xa9?")) == juce::String::fromUTF8 ("Citt\xc3\xa0 perch\xc3\xa9")
               && SolVoice::fileNameFor ("?!") == "Sol Voice"
               && SolVoice::fileNameFor ("one two three four five six seven eight nine ten eleven twelve").length() <= 40,
           "Il nome del file: le parole della frase (anche accentate), senza segni, al massimo 40 lettere");

    // --- COLOR ---
    {
        juce::Random random (3);
        juce::AudioBuffer<float> noise (1, (int) SolVoice::outputRate);

        for (int i = 0; i < noise.getNumSamples(); ++i)
            noise.setSample (0, i, (random.nextFloat() * 2.0f - 1.0f) * 0.3f);

        const auto clean = SolVoice::withColour (noise, 0);
        const auto radio = SolVoice::withColour (noise, 1);
        const auto space = SolVoice::withColour (noise, 4);
        auto startingPoints = true;

        for (int colour = 1; colour < SolVoice::colourNames().size(); ++colour)
            for (const auto& effect : SolVoice::effectsFor (colour))
                if (auto processor = Effects::create (effect.type); processor == nullptr || ! SolVoice::applyStartingPoint (*processor, effect.startingPoint))
                    startingPoints = false;

        check (startingPoints && clean.getNumChannels() == 2 && clean.getNumSamples() == noise.getNumSamples()
                   && std::abs (clean.getSample (1, 100) - noise.getSample (0, 100)) < 1.0e-6f,
               "COLOR: ogni colore trova i suoi effetti e il loro punto di partenza; CLEAN lascia la voce com'è");
        check (energyAbove (radio, 6000.0f) < energyAbove (clean, 6000.0f) * 0.1f && space.getNumSamples() > noise.getNumSamples() + 24000,
               "RADIO toglie gli acuti; SPACE lascia la coda del riverbero");
    }

    // --- Una frase vera, se i programmi ci sono ---
    if (const auto espeak = SolVoice::espeakProgram(); espeak.existsAsFile())
    {
        SolVoice::Settings settings;
        settings.text = "Hello Franco.";
        const auto voice = SolVoice::espeakVoices()[9]; // English US, Male
        const auto spoken = SolVoice::speak (settings, voice, {});
        check (spoken.error.isEmpty() && spoken.audio.getNumSamples() > (int) (0.4 * SolVoice::outputRate)
                   && SolVoice::workFolder().findChildFiles (juce::File::findDirectories, false).isEmpty(),
               "espeak-ng dice la frase (" + juce::String (spoken.audio.getNumSamples() / SolVoice::outputRate, 2) + " s) e non lascia file in giro"
                   + (spoken.error.isEmpty() ? juce::String() : ": " + spoken.error));

        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTestVoce");
        folder.deleteRecursively();
        const auto file = SolVoice::save (spoken.audio, settings.text, folder);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
        check (file.getFileName() == "Hello Franco.wav" && reader != nullptr && juce::exactlyEqual (reader->sampleRate, 48000.0)
                   && reader->lengthInSamples == spoken.audio.getNumSamples(),
               "La frase si salva in un WAV a 48 kHz con il suo nome");
        reader.reset();
        folder.deleteRecursively();
    }

    if (const auto piper = SolVoice::defaultPiperProgram(); piper.existsAsFile())
    {
        const auto voices = SolVoice::piperVoices (SolVoice::defaultVoiceFolders());

        if (! voices.isEmpty())
        {
            SolVoice::Settings settings;
            settings.text = "Ciao.";
            const auto spoken = SolVoice::speak (settings, voices[0], piper);
            check (spoken.error.isEmpty() && spoken.audio.getNumSamples() > (int) (0.2 * SolVoice::outputRate),
                   "Piper dice la frase con " + voices[0].label() + (spoken.error.isEmpty() ? juce::String() : ": " + spoken.error));
        }
    }

    // Il Piper "pronto" degli installer (scaricato in build/piper-linux): stesse voci, altre opzioni, la frase da stdin
    if (const auto ready = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("piper-linux/piper/piper");
        ready.existsAsFile())
    {
        const auto voices = SolVoice::piperVoices (SolVoice::defaultVoiceFolders());

        if (! voices.isEmpty())
        {
            SolVoice::Settings settings;
            settings.text = "Hello, this is Sol DAW.";
            const auto spoken = SolVoice::speak (settings, voices[0], ready);
            check (spoken.error.isEmpty() && spoken.audio.getNumSamples() > (int) (0.5 * SolVoice::outputRate),
                   "il Piper pronto (degli installer) dice la frase con " + voices[0].label() + (spoken.error.isEmpty() ? juce::String() : ": " + spoken.error));
        }
    }

    SolVoice::Settings empty;
    check (SolVoice::speak (empty, SolVoice::espeakVoices()[0], {}).error.isNotEmpty(), "Senza frase: Sol chiede di scriverla");

    std::cout << "Sol Voice SING\n";
    const auto& english = SolSing::languages()[0];
    const auto& japanese = SolSing::languages()[1];

    {
        const auto words = SolSing::split ("Hello Franco, I'm Sol!  ", english);
        const auto kana = SolSing::split (juce::String (juce::CharPointer_UTF8 ("\xe3\x81\x8d\xe3\x82\x83\xe3\x82\x8a\xe3\x83\xbc\xe3\x80\x81"
                                                                                 "\xe3\x81\x8c\xe3\x81\xa3\xe3\x81\x93\xe3\x81\x86")), japanese); // きゃりー、がっこう
        check (words.joinIntoString ("|") == "hello|franco|i'm|sol" && kana.size() == 6 && kana[0] == juce::String (juce::CharPointer_UTF8 ("\xe3\x81\x8d\xe3\x82\x83"))
                   && kana[2] == "+" && kana[4] == juce::String (juce::CharPointer_UTF8 ("\xe3\x81\xa3\xe3\x81\x93")),
               "SING: il testo in parole; in giapponese una sillaba per nota (le piccole insieme, ー allunga, っ va con la dopo): "
                   + kana.joinIntoString (" "));
    }

    {
        check (SolSing::syllables ("hello") == 2 && SolSing::syllables ("time") == 1 && SolSing::syllables ("little") == 2
                   && SolSing::syllables ("beautiful") == 3 && SolSing::syllables ("sol") == 1 && SolSing::syllables ("canto") == 2,
               "SING: le sillabe delle parole (hello 2, time 1, little 2, beautiful 3)");

        const juce::StringArray pieces { "hello", "franco", "i", "am", "sol" };
        const auto seven = SolSing::fit (pieces, english, 7);
        const auto nine = SolSing::fit (pieces, english, 9);
        const auto three = SolSing::fit (pieces, english, 3);
        check (seven.lyrics.joinIntoString (" ") == "hello + franco + i am sol" && nine.lyrics.joinIntoString (" ") == "hello + franco + i am sol + +"
                   && three.lyrics.joinIntoString (" ") == "hello franco i" && three.left == 2 && SolSing::fit ({}, english, 2).lyrics.joinIntoString (" ") == "a a",
               "SING: le parole sulle note (le note in più alle parole lunghe, poi l'ultima si allunga; quelle senza nota si contano)");
    }

    {
        const auto line = SolSing::monophonic ({ { 0.0, 1.0, 60 }, { 0.0, 1.0, 64 }, { 0.5, 1.0, 62 }, { 2.0, 0.01, 70 }, { 3.0, 1.0, 65 } });
        check (line.size() == 3 && line[0].pitch == 64 && std::abs (line[0].length - 0.5) < 1.0e-9 && line[1].pitch == 62 && line[2].pitch == 65,
               "SING: la melodia una nota alla volta (negli accordi la più alta, niente sovrapposizioni, via le note troppo corte)");
    }

    {
        SolSing::Melody melody;
        melody.bpm = 96.0;
        melody.notes = { { 0.0, 1.0, 64 }, { 1.0, 0.5, 67 }, { 1.5, 2.0, 69 } };
        SolSing::Voice voice;
        voice.gender = 30.0f;
        const auto text = SolSing::ustx ("Hook", melody, { "hello", "+", "sol" }, japanese, "Chiaki", voice);
        check (text.contains ("phonemizer: OpenUtau.Core.DiffSinger.DiffSingerJapanesePhonemizer") && text.contains ("singer: \"Chiaki\"")
                   && text.contains ("bpm: 96") && text.contains ("  - position: 1920\n    duration: 480\n    tone: 64\n    lyric: \"hello\"")
                   && text.contains ("lyric: \"+\"") && text.contains ("abbr: genc") && text.contains ("abbr: brec") && ! text.contains ("abbr: tenc")
                   && text.contains ("track_name: Voice") && text.contains ("{length: 60") && text.contains ("{length: 0"),
               "SING: il progetto per OpenUtau (lingua, voce, tempo, una battuta vuota prima, le parole, vibrato e curve)");
    }

    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolSingTest");
        folder.deleteRecursively();
        const auto prefs = folder.getChildFile ("prefs.json");
        prefs.getParentDirectory().createDirectory();
        prefs.replaceWithText (juce::String::charToString (0xfeff) + "{\"Language\": \"en-US\", \"RecentFiles\": [\"/a.ustx\", \"/b.ustx\"], \"OnnxGpu\": 0}");
        const auto song = juce::File ("/songs/Sol Sing Hook.ustx");
        const auto added = SolSing::addToRecent (prefs, song) && SolSing::addToRecent (prefs, song);
        const auto parsed = juce::JSON::parse (prefs.loadFileAsString());
        const auto* recent = parsed.getProperty ("RecentFiles", {}).getArray();

        folder.getChildFile ("Singers/Chiaki").createDirectory();
        folder.getChildFile ("Singers/Chiaki/character.yaml").replaceWithText ("name: CHiAKi v1.8.1\nsinger_type: diffsinger\n");
        folder.getChildFile ("Singers/Teto").createDirectory();
        folder.getChildFile ("Singers/Teto/character.yaml").replaceWithText ("name: Teto\nsinger_type: classic\n");
        const auto found = SolSing::singers (folder.getChildFile ("Singers"));

        check (added && recent != nullptr && recent->size() == 3 && (*recent)[0].toString() == song.getFullPathName() && parsed.getProperty ("Language", {}).toString() == "en-US"
                   && found.size() == 1 && found[0].id == "Chiaki" && found[0].name == "CHiAKi v1.8.1"
                   && SolSing::exportedWav (song).getFullPathName() == "/songs/Export/Sol Sing Hook_Voice.wav",
               "SING: il progetto primo fra i recenti di OpenUtau (il resto resta), le voci DiffSinger, dove arriva il WAV");
        folder.deleteRecursively();
    }
}
