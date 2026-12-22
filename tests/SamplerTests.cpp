// Test del Sol Sampler: suona il campione com'è, altezza delle note, Classico e Un colpo, giro,
// al contrario, inizio e fine, velocity, filtro; lo stato (con il campione e un campione che manca);
// lo strumento delle tracce nel motore e nel brano; preset; trascinamenti dalla Libreria.
// I file vanno in una cartella temporanea, cancellata alla fine.

#include "../src/AudioEngine.h"
#include "../src/LibraryPanel.h"
#include "../src/ProjectFile.h"
#include "../src/SynthPresets.h"
#include "../src/sampler/SolSamplerProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int sampleLength = 4800;

    // Un wav mono a 48 kHz: una rampa da 0 a 1 (così si vede dove sta leggendo) o un'onda velocissima
    juce::File writeWav (const juce::File& folder, const juce::String& name, bool fastWave)
    {
        auto file = folder.getChildFile (name);
        juce::AudioBuffer<float> audio (1, sampleLength);

        for (int i = 0; i < sampleLength; ++i)
            audio.setSample (0, i, fastWave ? (i % 2 == 0 ? 0.5f : -0.5f) : (float) i / sampleLength);

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                       .withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, sampleLength);
        return file;
    }

    void setParameter (SolSamplerProcessor& sampler, const char* id, float value)
    {
        auto* parameter = sampler.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Suona una nota: tasto giù all'inizio, su dopo holdSamples. Restituisce il lato sinistro.
    std::vector<float> play (SolSamplerProcessor& sampler, int note, int holdSamples, int totalSamples, float velocity = 1.0f)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer midi;

            if (done == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, velocity), 0);

            if (holdSamples >= done && holdSamples < done + blockSize)
                midi.addEvent (juce::MidiMessage::noteOff (1, note), holdSamples - done);

            sampler.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        sampler.reset();
        return output;
    }

    // Quanti campioni suonano (l'ultimo non muto + 1)
    int soundingLength (const std::vector<float>& samples)
    {
        for (auto i = (int) samples.size() - 1; i >= 0; --i)
            if (std::abs (samples[(size_t) i]) > 1.0e-6f)
                return i + 1;

        return 0;
    }

    bool near (int value, int expected, int tolerance) { return std::abs (value - expected) <= tolerance; }
}

void runSamplerTests()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("SolDawSampler", "", false);
    folder.createDirectory();
    const auto rampFile = writeWav (folder, "rampa.wav", false);
    const auto fastFile = writeWav (folder, "veloce.wav", true);

    std::cout << "Sol Sampler: suono\n";
    {
        SolSamplerProcessor sampler;
        sampler.prepareToPlay (sampleRate, blockSize);

        check (sampler.isAtDefaults() && ! sampler.isSampleMissing(), "appena creato: valori iniziali, nessun campione");
        check (soundingLength (play (sampler, 60, 100000, 9600)) == 0, "senza campione le note tacciono");

        check (sampler.loadSample (rampFile) && sampler.getSample() != nullptr && ! sampler.isAtDefaults(),
               "un campione si carica");

        const auto plain = play (sampler, 60, 100000, 9600);
        check (std::abs (plain[1000] - 1000.0f / sampleLength) < 0.002f, "sulla nota base suona il campione com'è");
        check (near (soundingLength (plain), sampleLength, 2), "tenendo il tasto suona fino alla fine, una volta");

        check (near (soundingLength (play (sampler, 72, 100000, 9600)), sampleLength / 2, 2), "un'ottava sopra dura la metà");
        check (near (soundingLength (play (sampler, 48, 100000, 14400)), sampleLength * 2, 4), "un'ottava sotto dura il doppio");

        setParameter (sampler, "semitones", 12.0f);
        check (near (soundingLength (play (sampler, 60, 100000, 9600)), sampleLength / 2, 2), "Semitoni +12 alza di un'ottava");
        setParameter (sampler, "semitones", 0.0f);

        const auto released = soundingLength (play (sampler, 60, 1000, 9600));
        check (released > 1000 && released < 1000 + (int) (0.06 * sampleRate), "Classico: lasciando il tasto si spegne col rilascio");

        setParameter (sampler, "mode", 1.0f);
        check (near (soundingLength (play (sampler, 60, 1000, 9600)), sampleLength, 2), "Un colpo: arriva alla fine anche lasciando il tasto");
        setParameter (sampler, "mode", 0.0f);

        setParameter (sampler, "loop", 1.0f);
        const auto looped = play (sampler, 60, 100000, 24000);
        check (soundingLength (looped) >= 24000 && std::abs (looped[sampleLength + 100] - 100.0f / sampleLength) < 0.01f,
               "Giro: finché tieni il tasto riparte dall'inizio del giro");
        setParameter (sampler, "mode", 1.0f);
        check (near (soundingLength (play (sampler, 60, 100000, 24000)), sampleLength, 2), "in Un colpo il giro non si ripete");
        setParameter (sampler, "mode", 0.0f);
        setParameter (sampler, "loop", 0.0f);

        setParameter (sampler, "reverse", 1.0f);
        const auto reversed = play (sampler, 60, 100000, 9600);
        check (std::abs (reversed[1000] - (float) (sampleLength - 1001) / sampleLength) < 0.002f, "Al contrario: dalla fine all'inizio");
        setParameter (sampler, "reverse", 0.0f);

        setParameter (sampler, "start", 0.5f);
        const auto fromHalf = play (sampler, 60, 100000, 9600);
        check (near (soundingLength (fromHalf), sampleLength / 2, 2) && std::abs (fromHalf[100] - 0.5f - 100.0f / sampleLength) < 0.002f,
               "Inizio a metà: suona solo la seconda metà");
        setParameter (sampler, "start", 0.0f);
        setParameter (sampler, "end", 0.25f);
        check (near (soundingLength (play (sampler, 60, 100000, 9600)), sampleLength / 4, 2), "Fine a un quarto: si ferma lì");
        setParameter (sampler, "end", 1.0f);

        const auto soft = play (sampler, 60, 100000, 9600, 0.5f);
        check (std::abs (soft[1000] - 0.7f * 1000.0f / sampleLength) < 0.002f, "velocity a metà con Vel → vol al 60%: volume al 70%");

        setParameter (sampler, "volume", -6.0f);
        play (sampler, 60, 100000, 9600); // il volume cambia dolcemente in 20 ms
        const auto quieter = play (sampler, 60, 100000, 9600);
        check (std::abs (quieter[1000] - 0.501f * 1000.0f / sampleLength) < 0.002f, "Volume -6 dB: metà");
        setParameter (sampler, "volume", 0.0f);

        sampler.loadSample (fastFile);
        auto loudest = [] (const std::vector<float>& samples)
        {
            auto highest = 0.0f;

            for (size_t i = 1000; i < 4000; ++i)
                highest = std::max (highest, std::abs (samples[i]));

            return highest;
        };

        const auto open = loudest (play (sampler, 60, 100000, 9600));
        setParameter (sampler, "cutoff", 200.0f);
        const auto filtered = loudest (play (sampler, 60, 100000, 9600));
        check (open > 0.45f && filtered < 0.01f, "il Filtro a 200 Hz toglie gli acuti");

        setParameter (sampler, "start", 0.3f);
        setParameter (sampler, "loopEnd", 0.6f);
        sampler.loadSample (rampFile);
        check (sampler.parameters.getRawParameterValue ("start")->load() < 1.0e-6f
                   && sampler.parameters.getRawParameterValue ("loopEnd")->load() > 0.9999f,
               "caricando un campione nuovo inizio, fine e giro tornano a tutto il file");
    }

    std::cout << "Sol Sampler: fette\n";
    {
        SolSamplerProcessor sampler;
        sampler.prepareToPlay (sampleRate, blockSize);
        sampler.loadSample (rampFile);
        setParameter (sampler, "mode", 2.0f);
        setParameter (sampler, "sliceBy", 1.0f); // 4 parti uguali
        sampler.divideSlices();

        check (sampler.getSlices() == Slices::List { 0.0f, 0.25f, 0.5f, 0.75f }, "Dividi in 4: quattro fette uguali");

        const auto first = play (sampler, Slices::firstNote, 100000, 9600);
        check (near (soundingLength (first), sampleLength / 4, 2) && std::abs (first[100] - 100.0f / sampleLength) < 0.002f,
               "il C-3 suona la prima fetta, fino alla sua fine");

        setParameter (sampler, "release", 0.005f);
        const auto cut = soundingLength (play (sampler, Slices::firstNote, 300, 9600));
        check (cut > 300 && cut < 300 + (int) (0.006 * sampleRate), "l'OFF (o il tasto lasciato) ferma la fetta, con il Rilascio");

        setParameter (sampler, "sliceToEnd", 1.0f);
        check (near (soundingLength (play (sampler, Slices::firstNote, 300, 9600)), sampleLength / 4, 2),
               "con Fino alla fine la fetta suona tutta anche lasciando il tasto");
        setParameter (sampler, "sliceToEnd", 0.0f);
        setParameter (sampler, "release", 0.05f);

        const auto third = play (sampler, Slices::firstNote + 2, 100000, 9600);
        check (near (soundingLength (third), sampleLength / 4, 2) && std::abs (third[100] - 0.5f - 100.0f / sampleLength) < 0.002f,
               "il D-3 suona la terza fetta, alla sua altezza");

        check (soundingLength (play (sampler, Slices::firstNote + 4, 100000, 9600)) == 0
                   && soundingLength (play (sampler, Slices::firstNote - 1, 100000, 9600)) == 0,
               "i tasti senza fetta tacciono");

        setParameter (sampler, "semitones", 12.0f);
        check (near (soundingLength (play (sampler, Slices::firstNote + 1, 100000, 9600)), sampleLength / 8, 2),
               "Semitoni +12 alza tutte le fette");
        setParameter (sampler, "semitones", 0.0f);

        setParameter (sampler, "sliceBy", 4.0f);
        sampler.divideSlices();
        check (sampler.getSlices().size() == 32, "Dividi in 32");

        sampler.setSlices ({ 0.0f, 0.1f, 0.6f });
        const auto state = sampler.getStateXml();
        SolSamplerProcessor copy;
        copy.setStateXml (*state);
        check (copy.getSlices() == Slices::List { 0.0f, 0.1f, 0.6f } && juce::roundToInt (copy.parameters.getRawParameterValue ("mode")->load()) == 2,
               "le fette spostate a mano tornano uguali dallo stato");

        auto older = std::make_unique<juce::XmlElement> (*state);
        older->removeAttribute ("slices");
        SolSamplerProcessor fromOlder;
        fromOlder.setStateXml (*older);
        check (fromOlder.getSlices().size() == 32, "uno stato di prima delle fette le rifà come dice Dividi");

        sampler.loadSample (rampFile);
        check (sampler.getSlices().size() == 32, "caricando un campione le fette si rifanno");
    }

    std::cout << "Sol Sampler: stato e campioni che mancano\n";
    {
        SolSamplerProcessor sampler;
        sampler.loadSample (rampFile);
        setParameter (sampler, "start", 0.25f);
        setParameter (sampler, "root", 48.0f);
        const auto state = sampler.getStateXml();

        check (state != nullptr && state->hasTagName (SolSamplerProcessor::stateType)
                   && state->getStringAttribute ("sample") == rampFile.getFullPathName(),
               "lo stato ricorda il percorso del campione");

        SolSamplerProcessor copy;
        check (copy.setStateXml (*state) && copy.getSample() != nullptr && copy.getSampleFile() == rampFile
                   && std::abs (copy.parameters.getRawParameterValue ("start")->load() - 0.25f) < 1.0e-4f
                   && (int) copy.parameters.getRawParameterValue ("root")->load() == 48,
               "dallo stato tornano campione, inizio e nota base");

        check (! copy.setStateXml (juce::XmlElement ("SolSynth1")), "lo stato di un altro strumento viene rifiutato");

        auto moved = std::make_unique<juce::XmlElement> (*state);
        moved->setAttribute ("sample", folder.getChildFile ("sparito.wav").getFullPathName());
        SolSamplerProcessor lost;
        lost.prepareToPlay (sampleRate, blockSize);
        check (lost.setStateXml (*moved) && lost.isSampleMissing() && lost.getSampleFile().getFileName() == "sparito.wav"
                   && soundingLength (play (lost, 60, 100000, 4800)) == 0,
               "un campione che non c'è più: resta il percorso, la traccia tace");

        juce::String error;
        check (! sampler.loadSample (folder.getChildFile ("nessuno.wav"), &error) && error.isNotEmpty()
                   && sampler.getSampleFile() == rampFile,
               "un file che non si legge non cambia il campione di prima");
    }

    std::cout << "Sol Sampler: strumento delle tracce\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        auto& track = engine.getTrack (0);
        const auto trackId = track.midi.getId();

        check (track.getInstrumentKind() == AudioEngine::InstrumentKind::synth && track.isInstrumentAtDefaults(),
               "una traccia nuova ha il Sol Synth ai valori iniziali");

        engine.setInstrument (trackId, AudioEngine::InstrumentKind::sampler);
        track.sampler.loadSample (rampFile);
        check (track.getInstrumentKind() == AudioEngine::InstrumentKind::sampler && &track.instrument() == &track.sampler
                   && ! track.isInstrumentAtDefaults(),
               "la traccia passa al Sol Sampler");

        auto renderLoudest = [&engine] (int numSamples)
        {
            juce::AudioBuffer<float> buffer (2, blockSize);
            auto highest = 0.0f;

            for (int done = 0; done < numSamples; done += blockSize)
            {
                engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
                highest = std::max (highest, buffer.getMagnitude (0, 0, blockSize));
            }

            return highest;
        };

        engine.previewNote (trackId, 60, true);
        check (renderLoudest (2400) > 0.2f, "le note suonano con il Sampler");

        engine.setInstrument (trackId, AudioEngine::InstrumentKind::synth);
        renderLoudest (blockSize);
        engine.previewNote (trackId, 60, false);
        renderLoudest ((int) sampleRate);
        engine.setInstrument (trackId, AudioEngine::InstrumentKind::sampler);
        check (renderLoudest (blockSize * 4) < 1.0e-6f, "cambiando strumento le note di quello di prima si fermano");

        // Nel brano: versione corrente, il tipo di strumento e lo stato del Sampler
        const auto xml = ProjectFile::toXml (engine.captureProject());
        const auto* instrument = xml->getChildByName ("Track")->getChildByName ("Instrument");
        check (xml->getIntAttribute ("version") == ProjectFile::currentVersion && instrument->getStringAttribute ("type") == SolSamplerProcessor::stateType,
               "il brano dice che la traccia ha il Sampler");

        AudioEngine reopened;
        reopened.applyProject (std::move (*ProjectFile::fromXml (*xml)));
        auto& again = reopened.getTrack (0);
        check (again.getInstrumentKind() == AudioEngine::InstrumentKind::sampler && again.sampler.getSampleFile() == rampFile
                   && again.sampler.getSample() != nullptr,
               "riaprendo il brano la traccia ha il Sampler con il suo campione");

        AudioEngine plain;
        reopened.setInstrument (again.midi.getId(), AudioEngine::InstrumentKind::synth);
        plain.applyProject (std::move (*ProjectFile::fromXml (*ProjectFile::toXml (reopened.captureProject()))));
        check (plain.getTrack (0).getInstrumentKind() == AudioEngine::InstrumentKind::synth, "una traccia con il Synth resta con il Synth");
    }

    std::cout << "Sol Sampler: preset e Libreria\n";
    {
        SolSamplerProcessor sampler;
        sampler.loadSample (rampFile);
        const auto presetFile = SynthPresets::fileFor (folder, "Rampa");
        const auto saved = SynthPresets::save (presetFile, *sampler.getStateXml());
        const auto loaded = SynthPresets::load (presetFile);
        check (saved && loaded != nullptr && loaded->hasTagName (SolSamplerProcessor::stateType)
                   && loaded->getStringAttribute ("sample") == rampFile.getFullPathName(),
               "un preset del Sampler ricorda il campione");
        check (SynthPresets::samplerFolder().getFileName() == "Sol Sampler"
                   && SynthPresets::samplerFolder().getParentDirectory() == SynthPresets::defaultFolder().getParentDirectory(),
               "i preset del Sampler stanno accanto a quelli del Synth");

        using Drag = LibraryPanel::Drag;
        const auto audio = Drag::fromDescription (Drag::describe (Drag::Kind::audio, rampFile));
        const auto samplerDrag = Drag::fromDescription (Drag::describe (Drag::Kind::sampler));
        const auto midi = Drag::fromDescription (Drag::describe (Drag::Kind::midi, rampFile));
        check (audio.kind == Drag::Kind::audio && audio.file == rampFile && audio.goesOnTrack(), "un campione trascinato va sulla traccia");
        check (samplerDrag.kind == Drag::Kind::sampler && samplerDrag.goesOnTrack(), "anche lo strumento Sol Sampler");
        check (midi.kind == Drag::Kind::midi && ! midi.goesOnTrack(), "un file MIDI invece diventa un clip");
        check (Drag::fromDescription ("audio\nnon/assoluto.wav").kind == Drag::Kind::none, "un percorso non valido viene ignorato");
    }

    folder.deleteRecursively();
}
