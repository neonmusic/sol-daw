#include "SolVoice.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../ProjectFile.h"
#include "../drum/DrumRender.h"
#include "../effects/Effects.h"
#include "../effects/LofiProcessor.h"
#include "../effects/PitchProcessor.h"
#include "../effects/ReverbProcessor.h"
#include "../effects/VocoderProcessor.h"

namespace SolVoice
{
    namespace
    {
        juce::File home() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory); }

        juce::File solDawSettings()
        {
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SolDaw");
        }

       #if JUCE_WINDOWS
        constexpr auto pathSeparator = ";", programSuffix = ".exe";
       #else
        constexpr auto pathSeparator = ":", programSuffix = "";
       #endif

        // Un programma nel PATH (come lo trova il terminale)
        juce::File findInPath (const juce::String& name)
        {
            for (const auto& folder : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), pathSeparator, {}))
                if (const auto file = juce::File::createFileWithoutCheckingPath (folder).getChildFile (name + programSuffix); folder.isNotEmpty() && file.existsAsFile())
                    return file;

            return {};
        }

        // Dove sta Sol DAW installato (/opt/sol-daw, C:\Program Files\Sol DAW): l'installer ci mette le voci (e Piper)
        juce::File installedFolder()
        {
            return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
        }

        // I nomi delle voci di Piper: il nome del modello è "serena", "northern_english_male"
        juce::String prettyName (const juce::String& dataset)
        {
            static const std::map<juce::String, juce::String> known { { "serena", "Serena (woman)" }, { "lessac", "Lessac (woman)" },
                                                                      { "ryan", "Ryan (man)" }, { "alba", "Alba (woman)" },
                                                                      { "northern_english_male", "Northern (man)" } };

            if (const auto found = known.find (dataset.toLowerCase()); found != known.end())
                return found->second;

            auto words = juce::StringArray::fromTokens (dataset.replaceCharacter ('_', ' '), " ", {});

            for (auto& word : words)
                word = word.substring (0, 1).toUpperCase() + word.substring (1);

            return words.joinIntoString (" ");
        }

        // Il suono si legge dal WAV che il programma ha scritto (mono: i canali in più si sommano)
        bool readWav (const juce::File& file, juce::AudioBuffer<float>& audio, double& rate)
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));

            if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) (reader->sampleRate * 600.0))
                return false;

            juce::AudioBuffer<float> all ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&all, 0, all.getNumSamples(), 0, true, true);
            audio.setSize (1, all.getNumSamples());
            audio.clear();

            for (int c = 0; c < all.getNumChannels(); ++c)
                audio.addFrom (0, 0, all, c, 0, all.getNumSamples(), 1.0f / (float) all.getNumChannels());

            rate = reader->sampleRate;
            return true;
        }

        // Fa partire il programma e aspetta che finisca (si può fermare); l'errore è quello che ha scritto
        juce::String run (const juce::StringArray& arguments, std::function<bool()> shouldStop)
        {
            juce::ChildProcess process;
            const auto flags = juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr;

           #if JUCE_WINDOWS
            // cmd.exe con la riga già scritta (Piper pronto): JUCE rovinerebbe le virgolette, la si passa com'è
            const auto started = arguments.size() == 3 && arguments[0] == "cmd.exe" ? process.start ("cmd.exe /c \"" + arguments[2] + "\"", flags)
                                                                                     : process.start (arguments, flags);
           #else
            const auto started = process.start (arguments, flags);
           #endif

            if (! started)
                return "Could not start " + juce::File (arguments[0]).getFileName() + ".";

            // I programmi scrivono poco (qualche riga): si legge tutto alla fine
            const auto startedAt = juce::Time::getMillisecondCounter();

            while (! process.waitForProcessToFinish (50))
            {
                if ((shouldStop != nullptr && shouldStop()) || juce::Time::getMillisecondCounter() - startedAt > 120000)
                {
                    process.kill();
                    return "Stopped.";
                }
            }

            const auto said = process.readAllProcessOutput();

            if (process.getExitCode() != 0)
            {
                const auto lines = juce::StringArray::fromLines (said.trim());
                return juce::File (arguments[0]).getFileName() + " stopped with an error"
                       + (lines.isEmpty() ? juce::String (".") : ": " + lines[lines.size() - 1].substring (0, 200));
            }

            return {};
        }

        template <typename Processor>
        bool applyPoint (juce::AudioProcessor& effect, const juce::String& name)
        {
            if (auto* processor = dynamic_cast<Processor*> (&effect))
                for (const auto& point : Processor::startingPoints())
                    if (point.name == name)
                    {
                        processor->applyStartingPoint (point);
                        return true;
                    }

            return false;
        }
    }

    juce::String Settings::key() const
    {
        return text + "|" + voiceId + "|" + juce::String (speed, 3) + "|" + juce::String (pitch, 2) + "|" + juce::String (expression, 3) + "|"
               + juce::String (monotone, 3) + "|" + juce::String (pauses, 3);
    }

    //==============================================================================

    juce::File espeakProgram()
    {
        if (const juce::File usual ("/usr/bin/espeak-ng"); usual.existsAsFile())
            return usual;

        if (const auto installed = installedFolder().getChildFile ("espeak-ng").getChildFile (juce::String ("espeak-ng") + programSuffix); installed.existsAsFile())
            return installed;

        return findInPath ("espeak-ng");
    }

    juce::File defaultPiperProgram()
    {
        // Quello di SOL_UNIT_01: si usa com'è, non si scrive niente nella sua cartella
        if (const auto unit = home().getChildFile ("SOL_UNIT_01/core/sol-env/bin/piper"); unit.existsAsFile())
            return unit;

        // Quello che l'installer ha messo accanto a Sol DAW
        if (const auto installed = installedFolder().getChildFile ("piper").getChildFile (juce::String ("piper") + programSuffix); installed.existsAsFile())
            return installed;

        return findInPath ("piper");
    }

    juce::File voicesFolder() { return solDawSettings().getChildFile ("voices"); }
    juce::File workFolder()   { return solDawSettings().getChildFile ("voice-work"); }

    juce::Array<juce::File> defaultVoiceFolders()
    {
        return { voicesFolder(), installedFolder().getChildFile ("voices"), home().getChildFile ("SOL_UNIT_01/core") };
    }

    juce::String describeModel (const juce::File& onnx, juce::String& language)
    {
        const auto json = juce::JSON::parse (onnx.getSiblingFile (onnx.getFileName() + ".json"));
        const auto code = json["language"]["code"].toString();
        const auto dataset = json["dataset"].toString();

        if (code.startsWith ("en_US"))
            language = "English US";
        else if (code.startsWith ("en_GB"))
            language = "English UK";
        else if (const auto english = json["language"]["name_english"].toString(); english.isNotEmpty())
            language = english;
        else
            language = code.isNotEmpty() ? code : juce::String ("?");

        // "it_IT-serena-medium": senza il .json il nome viene dal file
        return prettyName (dataset.isNotEmpty() ? dataset : onnx.getFileNameWithoutExtension().fromFirstOccurrenceOf ("-", false, false)
                                                                                     .upToLastOccurrenceOf ("-", false, false));
    }

    juce::Array<Voice> piperVoices (const juce::Array<juce::File>& folders)
    {
        juce::Array<Voice> voices;
        juce::StringArray seen;

        for (const auto& folder : folders)
        {
            auto models = folder.findChildFiles (juce::File::findFiles, false, "*.onnx");
            models.sort();

            for (const auto& model : models)
            {
                // Serve anche il .json accanto (Piper lo legge); lo stesso modello in due cartelle: una volta sola
                if (! model.getSiblingFile (model.getFileName() + ".json").existsAsFile() || seen.contains (model.getFileName()))
                    continue;

                seen.add (model.getFileName());
                Voice voice;
                voice.engine = Engine::piper;
                voice.model = model;
                voice.id = "piper:" + model.getFullPathName();
                voice.name = describeModel (model, voice.language);
                voices.add (voice);
            }
        }

        // Prima l'italiano, poi l'inglese
        std::stable_sort (voices.begin(), voices.end(), [] (const Voice& a, const Voice& b)
        {
            const auto rank = [] (const Voice& v) { return v.language == "Italian" ? 0 : v.language.startsWith ("English") ? 1 : 2; };
            return rank (a) < rank (b);
        });

        return voices;
    }

    juce::Array<Voice> espeakVoices()
    {
        static const std::pair<const char*, const char*> languages[] { { "it", "Italian" }, { "en-us", "English US" }, { "en-gb", "English UK" } };
        static const std::pair<const char*, const char*> variants[] { { "", "Male" }, { "+f3", "Female" }, { "+UniRobot", "Robot" },
                                                                      { "+robosoft", "Robosoft" }, { "+klatt", "Retro 80s" },
                                                                      { "+announcer", "Announcer" }, { "+whisper", "Whisper" },
                                                                      { "+croak", "Croak" }, { "+Demonic", "Demonic" } };
        juce::Array<Voice> voices;

        for (const auto& [code, language] : languages)
            for (const auto& [variant, name] : variants)
            {
                Voice voice;
                voice.engine = Engine::espeak;
                voice.espeakName = juce::String (code) + variant;
                voice.id = "espeak:" + voice.espeakName;
                voice.name = name;
                voice.language = language;
                voices.add (voice);
            }

        return voices;
    }

    //==============================================================================

    double pitchRatio (float semitones)
    {
        return std::pow (2.0, juce::jlimit (-12.0f, 12.0f, semitones) / 12.0);
    }

    juce::String ssml (const juce::String& text, float monotone, float pauses)
    {
        // Le pause: dopo ogni fine frase (. ! ? e gli a capo)
        const auto pause = "<break time=\"" + juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, pauses) * 1200.0f)) + "ms\"/>";
        juce::String body;

        for (const auto& line : juce::StringArray::fromLines (text))
        {
            auto escaped = line.trim().replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;");

            for (const auto* end : { ". ", "! ", "? " })
                escaped = escaped.replace (end, juce::String (end).trimEnd() + pause + " ");

            if (escaped.isNotEmpty())
                body << escaped << pause << " ";
        }

        body = body.trimEnd();

        // MONOTONE: l'altezza si muove sempre meno; tutta su, una nota sola
        if (monotone > 0.001f)
            body = "<prosody range=\"" + juce::String (juce::roundToInt ((1.0f - juce::jlimit (0.0f, 1.0f, monotone)) * 100.0f)) + "%\">" + body
                   + "</prosody>";

        return "<speak>" + body + "</speak>";
    }

    // Il Piper "pronto" (quello degli installer per la famiglia, 2023.11.14): accanto ha espeak-ng-data. Ha altre
    // opzioni (--length_scale) e legge la frase solo da stdin: la si passa con sh (Linux) o cmd (Windows)
    bool isReadyMadePiper (const juce::File& piper)
    {
        return piper.getSiblingFile ("espeak-ng-data").isDirectory();
    }

    juce::StringArray piperArguments (const juce::File& piper, const Voice& voice, const Settings& settings, const juce::File& textFile,
                                      const juce::File& wavFile)
    {
        // L'altezza si cambia dopo, ricampionando (che accorcia la voce): qui la si fa più lunga di quanto basta
        const auto ratio = pitchRatio (settings.pitch);
        const auto speed = juce::jlimit (0.5f, 2.0f, settings.speed);
        const auto expression = juce::jlimit (0.0f, 1.0f, settings.expression);

        if (isReadyMadePiper (piper))
        {
            const juce::StringArray options { "-q", "-m", voice.model.getFullPathName(), "-f", wavFile.getFullPathName(),
                                              "--length_scale", juce::String (ratio / speed, 4),
                                              "--noise_scale", juce::String (0.1f + 0.9f * expression, 3),
                                              "--noise_w", juce::String (0.2f + 1.0f * expression, 3),
                                              "--sentence_silence", juce::String (juce::jlimit (0.0f, 1.0f, settings.pauses) * 1.2f, 3) };
           #if JUCE_WINDOWS
            juce::String command (piper.getFullPathName().quoted());

            for (const auto& option : options)
                command << ' ' << (option.containsChar (' ') ? option.quoted() : option);

            return { "cmd.exe", "/c", command + " < " + textFile.getFullPathName().quoted() };
           #else
            juce::StringArray arguments { "/bin/sh", "-c", "t=$1; shift; exec \"$0\" \"$@\" < \"$t\"", piper.getFullPathName(), textFile.getFullPathName() };
            arguments.addArray (options);
            return arguments;
           #endif
        }

        return { piper.getFullPathName(), "-m", voice.model.getFullPathName(), "-i", textFile.getFullPathName(), "-f", wavFile.getFullPathName(),
                 "--data-dir", wavFile.getParentDirectory().getFullPathName(),
                 "--length-scale", juce::String (ratio / speed, 4),
                 "--noise-scale", juce::String (0.1f + 0.9f * expression, 3),
                 "--noise-w-scale", juce::String (0.2f + 1.0f * expression, 3),
                 "--sentence-silence", juce::String (juce::jlimit (0.0f, 1.0f, settings.pauses) * 1.2f, 3) };
    }

    juce::StringArray espeakArguments (const juce::File& espeak, const Voice& voice, const Settings& settings, const juce::File& wavFile)
    {
        const auto wordsPerMinute = juce::jlimit (80, 450, juce::roundToInt (175.0 * juce::jlimit (0.5f, 2.0f, settings.speed) / pitchRatio (settings.pitch)));

        return { espeak.getFullPathName(), "-v", voice.espeakName, "-s", juce::String (wordsPerMinute), "-m", "-w", wavFile.getFullPathName(),
                 ssml (settings.text, settings.monotone, settings.pauses) };
    }

    //==============================================================================

    juce::AudioBuffer<float> finish (const juce::AudioBuffer<float>& raw, double rawRate, double ratio)
    {
        if (raw.getNumSamples() == 0 || rawRate <= 0.0)
            return {};

        // All'altezza giusta e a 48 kHz in un passo solo: si legge il file ratio volte più veloce
        const auto step = rawRate * ratio / outputRate;
        const auto length = (int) std::floor (raw.getNumSamples() / step);
        juce::AudioBuffer<float> out (1, std::max (1, length));
        juce::AudioBuffer<float> padded (1, raw.getNumSamples() + 64);
        padded.clear();
        padded.copyFrom (0, 0, raw, 0, 0, raw.getNumSamples());
        juce::WindowedSincInterpolator interpolator;
        interpolator.process (step, padded.getReadPointer (0), out.getWritePointer (0), out.getNumSamples(), padded.getNumSamples(), 0);

        // Il silenzio prima e dopo (sotto -50 dB): se ne tengono 20 ms
        const auto* data = out.getReadPointer (0);
        const auto threshold = juce::Decibels::decibelsToGain (-50.0f) * std::max (1.0e-6f, out.getMagnitude (0, 0, out.getNumSamples()));
        auto first = 0, last = out.getNumSamples() - 1;

        while (first < last && std::abs (data[first]) < threshold)
            ++first;

        while (last > first && std::abs (data[last]) < threshold)
            --last;

        const auto keep = (int) (0.02 * outputRate);
        first = std::max (0, first - keep);
        last = std::min (out.getNumSamples() - 1, last + keep);

        juce::AudioBuffer<float> voice (1, last - first + 1);
        voice.copyFrom (0, 0, out, 0, first, voice.getNumSamples());

        // Forte fino a -1 dB, e niente scatti all'inizio e alla fine
        if (const auto peak = voice.getMagnitude (0, 0, voice.getNumSamples()); peak > 1.0e-6f)
            voice.applyGain (juce::Decibels::decibelsToGain (-1.0f) / peak);

        const auto fade = std::min (voice.getNumSamples() / 2, (int) (0.005 * outputRate));
        voice.applyGainRamp (0, fade, 0.0f, 1.0f);
        voice.applyGainRamp (voice.getNumSamples() - fade, fade, 1.0f, 0.0f);
        return voice;
    }

    Spoken speak (const Settings& settings, const Voice& voice, const juce::File& piper, std::function<bool()> shouldStop)
    {
        Spoken result;

        if (settings.text.trim().isEmpty())
        {
            result.error = "Type what Sol should say.";
            return result;
        }

        const auto program = voice.engine == Engine::piper ? piper : espeakProgram();

        if (! program.existsAsFile())
        {
            result.error = voice.engine == Engine::piper ? "Piper is not there (right-click VOICE to choose it)." : "espeak-ng is not installed.";
            return result;
        }

        if (voice.engine == Engine::piper && ! voice.model.existsAsFile())
        {
            result.error = "The voice \"" + voice.name + "\" is no longer there.";
            return result;
        }

        // I file di passaggio: una cartella per volta (anche con due frasi insieme), cancellata alla fine
        const auto work = workFolder().getChildFile (juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
        work.createDirectory();
        const auto wavFile = work.getChildFile ("voice.wav");
        const auto textFile = work.getChildFile ("phrase.txt");

        juce::StringArray arguments;

        if (voice.engine == Engine::piper)
        {
            textFile.replaceWithText (settings.text.trim());
            arguments = piperArguments (program, voice, settings, textFile, wavFile);
        }
        else
        {
            arguments = espeakArguments (program, voice, settings, wavFile);
        }

        result.error = run (arguments, shouldStop);

        if (result.error.isEmpty())
        {
            juce::AudioBuffer<float> raw;
            double rate = 0.0;

            if (! readWav (wavFile, raw, rate))
                result.error = "The voice came out empty.";
            else
                result.audio = finish (raw, rate, pitchRatio (settings.pitch));
        }

        work.deleteRecursively();
        return result;
    }

    //==============================================================================

    const juce::StringArray& colourNames()
    {
        static const juce::StringArray names { "CLEAN", "RADIO", "ROBOT", "LOFI", "SPACE", "ALIEN" };
        return names;
    }

    std::vector<ColourEffect> effectsFor (int colour)
    {
        switch (colour)
        {
            case 1: return { { "lofi", "Radio From The Past" } };
            case 2: return { { "vocoder", "Robot Talk" } };
            case 3: return { { "lofi", "Cassette Memories" } };
            case 4: return { { "reverb", "Big hall" } };
            case 5: return { { "pitch", "Alien Voice" } };
            default: return {};
        }
    }

    bool applyStartingPoint (juce::AudioProcessor& effect, const juce::String& name)
    {
        return applyPoint<LofiProcessor> (effect, name) || applyPoint<VocoderProcessor> (effect, name)
               || applyPoint<ReverbProcessor> (effect, name) || applyPoint<PitchProcessor> (effect, name);
    }

    juce::AudioBuffer<float> withColour (const juce::AudioBuffer<float>& voice, int colour)
    {
        constexpr int blockSize = 512;
        const auto effects = effectsFor (colour);
        auto tail = 0.0;
        std::vector<std::unique_ptr<juce::AudioProcessor>> chain;

        for (const auto& wanted : effects)
            if (auto effect = Effects::create (wanted.type))
            {
                effect->setPlayConfigDetails (2, 2, outputRate, blockSize);
                effect->prepareToPlay (outputRate, blockSize);
                applyStartingPoint (*effect, wanted.startingPoint);
                tail = std::max (tail, wanted.type == "reverb" ? 5.0 : 0.3);
                chain.push_back (std::move (effect));
            }

        juce::AudioBuffer<float> out (2, voice.getNumSamples() + (int) (tail * outputRate));
        out.clear();

        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, 0, voice, 0, 0, voice.getNumSamples());

        juce::MidiBuffer noMidi;

        for (int start = 0; start < out.getNumSamples(); start += blockSize)
        {
            juce::AudioBuffer<float> block (out.getArrayOfWritePointers(), 2, start, std::min (blockSize, out.getNumSamples() - start));

            for (auto& effect : chain)
            {
                noMidi.clear();
                effect->processBlock (block, noMidi);
            }
        }

        // La coda finisce quando tace (sotto -80 dB)
        auto end = out.getNumSamples();

        while (end > voice.getNumSamples() && out.getMagnitude (end - 1, 1) < 1.0e-4f)
            --end;

        out.setSize (2, std::max (1, end), true);
        return out;
    }

    //==============================================================================

    juce::File folder()
    {
        return ProjectFile::defaultFolder().getChildFile ("Samples").getChildFile ("Sol Voice");
    }

    juce::String fileNameFor (const juce::String& text)
    {
        // Lettere (anche accentate), numeri, apostrofi e trattini; il resto diventa uno spazio
        // (le lettere accentate sono oltre l'ASCII: si tengono tutte, tranne virgolette e trattini lunghi)
        const auto punctuation = juce::String::fromUTF8 ("\xe2\x80\x9c\xe2\x80\x9d\xe2\x80\x98\xe2\x80\x99\xc2\xab\xc2\xbb\xe2\x80\xa6\xe2\x80\x93\xe2\x80\x94\xc2\xb7\xc2\xbf\xc2\xa1");
        juce::String clean;

        for (auto c : text)
        {
            const auto keep = c < 128 ? juce::CharacterFunctions::isLetterOrDigit (c) || c == '\'' || c == '-' : ! punctuation.containsChar (c);
            clean += keep ? c : (juce::juce_wchar) ' ';
        }

        auto words = juce::StringArray::fromTokens (clean, " ", {});
        words.removeEmptyStrings();
        juce::String name;

        for (const auto& word : words)
        {
            if (name.length() + (name.isEmpty() ? 0 : 1) + word.length() > 40)
                break;

            name << (name.isEmpty() ? "" : " ") << word;
        }

        return name.isNotEmpty() ? name : juce::String ("Sol Voice");
    }

    juce::File save (const juce::AudioBuffer<float>& voice, const juce::String& text, const juce::File& where)
    {
        if (voice.getNumSamples() == 0 || ! where.createDirectory())
            return {};

        const auto file = DrumRender::freeFile (where, fileNameFor (text));
        return DrumRender::writeWav (voice, outputRate, file) ? file : juce::File();
    }
}
