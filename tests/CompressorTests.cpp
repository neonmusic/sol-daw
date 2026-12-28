// Test del Compressor: la curva (soglia, ratio, knee), Peak e RMS, Mix, Output, Auto gain, Color, e il sidechain:
// da solo (la sorgente nei canali 2 e 3, il Mix, l'EQ, Listen) e nel motore (una traccia che fa abbassare un'altra,
// anche muta prima del fader, anche se suona dopo; il brano ricorda la sorgente).

#include "../src/AudioClips.h"
#include "../src/ProjectFile.h"
#include "../src/effects/CompressorProcessor.h"
#include "../src/effects/EffectPresets.h"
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

    // Un compressore pronto, con i valori che servono ai test (niente colore, niente rilascio automatico)
    std::unique_ptr<CompressorProcessor> makeCompressor()
    {
        auto compressor = std::make_unique<CompressorProcessor>();
        compressor->prepareToPlay (rate, blockSize);
        set (*compressor, "color", 0.0f);
        set (*compressor, "autoRelease", 0.0f);
        set (*compressor, "knee", 0.0f);
        set (*compressor, "attack", 0.1f);
        set (*compressor, "release", 2000.0f);
        compressor->reset();
        return compressor;
    }

    // Un seno a hz e ampiezza sui due lati (e, se c'è, la sorgente nei canali 2 e 3) per due secondi;
    // risponde con il picco dell'ultimo blocco
    float run (CompressorProcessor& compressor, double hz, float amplitude, double sourceHz = 0.0, float sourceAmplitude = 0.0f,
               juce::AudioBuffer<float>* last = nullptr)
    {
        const auto channels = sourceAmplitude > 0.0f ? 4 : 2;
        juce::AudioBuffer<float> buffer (channels, blockSize);
        juce::MidiBuffer midi;
        long long sample = 0;

        for (int block = 0; block < (int) (2.0 * rate / blockSize); ++block)
        {
            for (int i = 0; i < blockSize; ++i, ++sample)
            {
                const auto t = (double) sample / rate;
                const auto value = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * t);
                buffer.setSample (0, i, value);
                buffer.setSample (1, i, value);

                if (channels == 4)
                {
                    const auto source = sourceAmplitude * (float) std::sin (juce::MathConstants<double>::twoPi * sourceHz * t);
                    buffer.setSample (2, i, source);
                    buffer.setSample (3, i, source);
                }
            }

            compressor.processBlock (buffer, midi);
        }

        if (last != nullptr)
            last->makeCopyOf (buffer);

        return buffer.getMagnitude (0, 0, blockSize);
    }

    float dB (float gain) { return juce::Decibels::gainToDecibels (gain); }

    std::shared_ptr<const AudioSample> flat (float value, const juce::String& name)
    {
        juce::AudioBuffer<float> audio (2, (int) rate * 4);

        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::fill (audio.getWritePointer (c), value, audio.getNumSamples());

        return AudioSample::fromBuffer (juce::File ("/prova/" + name + ".wav"), std::move (audio), rate);
    }

    AudioEngine::Track& audioTrack (AudioEngine& engine, float value, const juce::String& name)
    {
        auto& track = engine.addTrack (true);
        track.midi.name = name;
        auto clip = AudioClips::makeClip (flat (value, name), 0.0, 120.0);
        clip.followTempo = false;
        track.midi.setClips ({ clip });
        return track;
    }

    float engineOutput (AudioEngine& engine)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        engine.transport.stop();
        engine.transport.play();

        for (int i = 0; i < 60; ++i)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        return buffer.getSample (0, blockSize - 1);
    }
    // Il pumping: un basso fermo (seno a 55 Hz) e una cassa (seno a 60 Hz che si spegne in 60 ms) ogni mezzo secondo
    // nel sidechain. Risponde con i dB tolti, millisecondo per millisecondo, nel quinto colpo (da 2 secondi)
    std::vector<float> pumping (float releaseMs, bool autoRelease)
    {
        auto compressor = makeCompressor();
        set (*compressor, "scOn", 1.0f);
        set (*compressor, "threshold", -24.0f);
        set (*compressor, "ratio", 8.0f);
        set (*compressor, "attack", 1.0f);
        set (*compressor, "release", releaseMs);
        set (*compressor, "autoRelease", autoRelease ? 1.0f : 0.0f);
        compressor->reset();

        juce::AudioBuffer<float> buffer (4, 48);
        juce::MidiBuffer midi;
        std::vector<float> reduction;
        long long sample = 0;

        for (int block = 0; block < (int) rate * 3 / 48; ++block)
        {
            for (int i = 0; i < 48; ++i, ++sample)
            {
                const auto t = (double) sample / rate;
                const auto sinceKick = std::fmod (t, 0.5);
                const auto bass = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * t);
                const auto kick = 0.9f * (float) (std::exp (-sinceKick / 0.06) * std::sin (juce::MathConstants<double>::twoPi * 60.0 * sinceKick));
                buffer.setSample (0, i, bass);
                buffer.setSample (1, i, bass);
                buffer.setSample (2, i, kick);
                buffer.setSample (3, i, kick);
            }

            compressor->processBlock (buffer, midi);

            if (sample > (long long) rate * 2)
                reduction.push_back (compressor->getReduction());
        }

        return reduction;
    }

}

void runCompressorTests()
{
    std::cout << "Compressor: la curva\n";
    {
        check (std::abs (CompressorProcessor::reductionFor (-30.0f, -18.0f, 4.0f, 0.0f)) < 1.0e-6f
                   && std::abs (CompressorProcessor::reductionFor (-6.0f, -18.0f, 4.0f, 0.0f) - 9.0f) < 1.0e-4f,
               "sotto la soglia niente; 12 dB sopra con 4 : 1 ne toglie 9");
        check (std::abs (CompressorProcessor::reductionFor (-18.0f, -18.0f, 4.0f, 6.0f) - 0.5625f) < 1.0e-4f
                   && std::abs (CompressorProcessor::reductionFor (-21.0f, -18.0f, 4.0f, 6.0f)) < 1.0e-6f
                   && std::abs (CompressorProcessor::reductionFor (-15.0f, -18.0f, 4.0f, 6.0f) - 2.25f) < 1.0e-4f,
               "con il Knee la curva si piega morbida intorno alla soglia e si attacca dritta");
    }

    std::cout << "Compressor: il suono\n";
    {
        auto compressor = makeCompressor();
        check (std::abs (run (*compressor, 440.0, 0.05f) - 0.05f) < 0.001f, "un suono sotto la soglia passa com'è");

        compressor->reset();
        const auto loud = dB (run (*compressor, 440.0, 1.0f));
        check (std::abs (loud - (-13.5f)) < 0.5f, "a 0 dB con soglia -18 e 4 : 1 esce a -13.5 dB (" + juce::String (loud, 2) + ")");

        set (*compressor, "detector", 1.0f);
        compressor->reset();
        const auto rms = dB (run (*compressor, 440.0, 1.0f));
        check (std::abs (rms - (-13.5f)) < 1.0f, "RMS: un seno pesa come il suo picco (" + juce::String (rms, 2) + ")");
        set (*compressor, "detector", 0.0f);

        set (*compressor, "mix", 0.0f);
        compressor->reset();
        check (std::abs (run (*compressor, 440.0, 1.0f) - 1.0f) < 0.01f, "Mix 0 %: il suono originale");
        set (*compressor, "mix", 1.0f);

        set (*compressor, "output", 6.0206f);
        compressor->reset();
        check (std::abs (run (*compressor, 440.0, 0.05f) - 0.1f) < 0.002f, "Output +6 dB raddoppia");
        set (*compressor, "output", 0.0f);

        set (*compressor, "autoGain", 1.0f);
        compressor->reset();
        const auto madeUp = dB (run (*compressor, 440.0, 1.0f));
        check (std::abs (madeUp - (-13.5f + 6.75f)) < 0.6f, "Auto gain rimette metà di quello che toglie a 0 dB (" + juce::String (madeUp, 2) + ")");
        set (*compressor, "autoGain", 0.0f);

        set (*compressor, "color", 1.0f);
        compressor->reset();
        juce::AudioBuffer<float> coloured;
        const auto warmLevel = dB (run (*compressor, 440.0, 1.0f, 0.0, 0.0f, &coloured));
        auto positive = 0.0f, negative = 0.0f; // la saturazione storta: il mezzo seno su e quello giù non sono più uguali
        for (int i = 0; i < blockSize; ++i)
            (coloured.getSample (0, i) > 0.0f ? positive : negative) = std::max (coloured.getSample (0, i) > 0.0f ? positive : negative, std::abs (coloured.getSample (0, i)));
        check (std::abs (warmLevel - loud) < 2.5f && std::abs (positive - negative) > 0.005f,
               "Color scalda (le due metà del seno non sono più uguali) senza cambiare molto il volume (" + juce::String (warmLevel, 2) + " dB)");
    }

    std::cout << "Compressor: il sidechain\n";
    {
        auto compressor = makeCompressor();
        set (*compressor, "scOn", 1.0f);

        const auto ducked = run (*compressor, 440.0, 0.05f, 60.0, 1.0f);
        check (dB (ducked) < dB (0.05f) - 8.0f, "un suono basso si abbassa quando la sorgente è forte (" + juce::String (dB (ducked), 1) + " dB)");

        set (*compressor, "scMix", 0.0f);
        compressor->reset();
        check (std::abs (run (*compressor, 440.0, 0.05f, 60.0, 1.0f) - 0.05f) < 0.001f, "Mix del sidechain 0 %: comanda il suono proprio");
        set (*compressor, "scMix", 1.0f);

        // L'EQ: la sorgente a 5 kHz, un passa-basso a 150 Hz la toglie quasi tutta
        compressor->reset();
        const auto withoutEq = dB (run (*compressor, 440.0, 0.05f, 5000.0, 1.0f));
        set (*compressor, "eqOn", 1.0f);
        set (*compressor, "eqType", 2.0f);
        set (*compressor, "eqFreq", 150.0f);
        compressor->reset();
        const auto withEq = dB (run (*compressor, 440.0, 0.05f, 5000.0, 1.0f));
        check (withEq > withoutEq + 6.0f, "con il filtro il compressore non sente gli acuti della sorgente ("
                                              + juce::String (withoutEq, 1) + " -> " + juce::String (withEq, 1) + " dB)");

        // Listen: si sente la sorgente (filtrata)
        set (*compressor, "eqOn", 0.0f);
        set (*compressor, "scListen", 1.0f);
        compressor->reset();
        check (std::abs (run (*compressor, 440.0, 0.05f, 60.0, 0.7f) - 0.7f) < 0.01f, "Listen: esce il suono della sorgente");
        set (*compressor, "scListen", 0.0f);

        set (*compressor, "scOn", 0.0f);
        compressor->reset();
        check (std::abs (run (*compressor, 440.0, 0.05f, 60.0, 1.0f) - 0.05f) < 0.001f, "sidechain spento: la sorgente non conta");

        compressor->setSidechainSource (Sidechain::Kind::track, 7);
        set (*compressor, "scOn", 1.0f);
        const auto request = compressor->request();
        check (request.kind == Sidechain::Kind::track && request.index == 7 && request.tap == Sidechain::Tap::postEffects,
               "chiede la traccia 7, dopo gli effetti");
    }

    std::cout << "Compressor: il sidechain nel motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        engine.getTrack (0).channel.setMuted (true); // la traccia MIDI di partenza non conta

        // Il basso prima, la cassa dopo: la sorgente suona dopo chi la ascolta, il motore cambia l'ordine
        auto& bass = audioTrack (engine, 0.05f, "Bass");
        auto& kick = audioTrack (engine, 0.5f, "Kick");
        kick.channel.setVolumeDb (-100.0f); // la cassa non si sente: comanda e basta

        const auto alone = engineOutput (engine);
        check (std::abs (alone - 0.05f) < 0.002f, "senza compressore si sente solo il basso");

        auto* slot = bass.effects.add ("compressor");
        auto* compressor = dynamic_cast<CompressorProcessor*> (slot->processor.get());
        set (*compressor, "color", 0.0f);
        set (*compressor, "autoRelease", 0.0f);
        set (*compressor, "threshold", -30.0f);
        set (*compressor, "scOn", 1.0f);
        set (*compressor, "scTap", 0.0f); // prima degli effetti: anche con il fader giù
        compressor->setSidechainSource (Sidechain::Kind::track, kick.midi.getId());

        const auto ducked = engineOutput (engine);
        check (ducked < 0.05f * 0.5f, "la cassa (con il fader giù) fa abbassare il basso (" + juce::String (dB (ducked), 1) + " dB)");

        set (*compressor, "scTap", 2.0f); // dopo il fader: la cassa giù non comanda più
        const auto afterFader = engineOutput (engine);
        check (std::abs (afterFader - 0.05f) < 0.003f, "presa dopo il fader, la cassa abbassata non comanda");

        const auto choices = engine.sidechainChoices (compressor);
        const auto hasOwn = std::any_of (choices.begin(), choices.end(), [&bass] (const auto& c) { return c.kind == Sidechain::Kind::track && c.index == bass.midi.getId(); });
        const auto hasKick = std::any_of (choices.begin(), choices.end(), [&kick] (const auto& c) { return c.kind == Sidechain::Kind::track && c.index == kick.midi.getId() && c.name == "Kick"; });
        check (hasKick && ! hasOwn, "nella tendina c'è la cassa, non la traccia del compressore");

        // Il brano ricorda la sorgente
        // Come nel programma vero: prima di aprire il brano c'erano già altre tracce, quindi i numeri nuovi sono diversi
        auto read = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()));
        AudioEngine loaded;
        loaded.addTrack();
        loaded.addTrack();
        loaded.addTrack();

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        auto source = std::pair<Sidechain::Kind, int> { Sidechain::Kind::none, -1 };
        auto loadedKick = -1;

        for (int i = 0; i < loaded.getNumTracks(); ++i)
        {
            if (loaded.getTrack (i).midi.name == "Kick")
                loadedKick = loaded.getTrack (i).midi.getId();

            for (const auto& loadedSlot : loaded.getTrack (i).effects.getSlots())
                if (auto* loadedCompressor = dynamic_cast<CompressorProcessor*> (loadedSlot->processor.get()))
                    source = loadedCompressor->getSidechainSource();
        }

        check (source.first == Sidechain::Kind::track && source.second == loadedKick && loadedKick != kick.midi.getId(),
               "riaprendo il brano (con le tracce numerate diversamente) il compressore ascolta ancora la cassa");

        // Un brano di prima del 14/12 (senza il segno "position"): si riconosce, e all'apertura si indovina
        auto oldXml = ProjectFile::toXml (engine.captureProject());
        oldXml->removeAttribute ("effectTracks");
        const auto oldRead = ProjectFile::fromXml (*oldXml);
        check (oldRead.has_value() && ! oldRead->effectTracksByPosition, "un brano senza il segno di oggi si riconosce come vecchio");
    }

    std::cout << "\nSynth plugin: Audio in (il canale che entra nel suo ingresso)\n";
    {
        AudioEngine engine;
        auto& kick = audioTrack (engine, 0.5f, "Kick");
        auto& synth = engine.addTrack();
        synth.midi.name = "Bessel";

        // Un plugin che su questo computer non c'è: resta, muto, e tiene anche il canale che ascolta
        juce::XmlElement state ("PluginHost");
        state.setAttribute ("inputSource", Sidechain::toText (Sidechain::Kind::track, kick.midi.getId()));
        state.setAttribute ("inputTap", (int) Sidechain::Tap::preEffects);
        juce::PluginDescription missing;
        missing.name = "Not here";
        missing.pluginFormatName = "VST3";
        missing.fileOrIdentifier = "/nowhere/NotHere.vst3";
        state.addChildElement (missing.createXml().release());
        synth.pluginInstrument.setStateXml (state);
        synth.instrumentKind.store ((int) AudioEngine::InstrumentKind::plugin);

        auto request = synth.pluginInstrument.inputRequest();
        check (request.kind == Sidechain::Kind::track && request.index == kick.midi.getId() && request.tap == Sidechain::Tap::preEffects,
               "il synth ascolta la cassa, prima dei suoi effetti");

        const auto choices = engine.sidechainChoices (&synth.pluginInstrument);
        check (std::none_of (choices.begin(), choices.end(), [&synth] (const auto& c) { return c.kind == Sidechain::Kind::track && c.index == synth.midi.getId(); }),
               "nel menu Audio in non c'è la traccia del synth");

        auto read = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()));
        AudioEngine loaded;
        loaded.addTrack();
        loaded.addTrack();
        loaded.addTrack();

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        auto loadedKick = -1;
        request = {};

        for (int i = 0; i < loaded.getNumTracks(); ++i)
        {
            if (loaded.getTrack (i).midi.name == "Kick")
                loadedKick = loaded.getTrack (i).midi.getId();

            if (loaded.getTrack (i).midi.name == "Bessel")
                request = loaded.getTrack (i).pluginInstrument.inputRequest();
        }

        check (request.kind == Sidechain::Kind::track && request.index == loadedKick && loadedKick != kick.midi.getId()
                   && request.tap == Sidechain::Tap::preEffects,
               "riaprendo il brano (tracce numerate diversamente) il synth ascolta ancora la cassa");
    }

    std::cout << "\nCompressor: il pumping e i preset\n";
    {
        const auto curve = pumping (300.0f, false);
        const auto peak = *std::max_element (curve.begin(), curve.begin() + 30);
        check (peak > 15.0f, "la cassa schiaccia il basso (" + juce::String (peak, 1) + " dB)");
        check (curve[50] > 0.85f * peak, "50 ms dopo il colpo è ancora giù (" + juce::String (curve[50], 1) + " dB): schiaccia, non scatta su");
        check (curve[200] > 0.2f * peak && curve[200] < 0.6f * peak, "a metà risale, morbido (" + juce::String (curve[200], 1) + " dB a 200 ms): la bolla");
        check (curve[480] < 0.5f, "prima della cassa dopo è tornato su (" + juce::String (curve[480], 2) + " dB)");

        auto smooth = true;

        for (size_t i = 60; i < 480; ++i)
            smooth = smooth && curve[i] <= curve[i - 1] + 0.01f;

        check (smooth, "risale senza scatti, sempre in su");

        const auto shortRelease = pumping (120.0f, false), longRelease = pumping (450.0f, false);
        check (longRelease[200] - shortRelease[200] > 6.0f,
               "Release si sente: a 200 ms " + juce::String (shortRelease[200], 1) + " dB con 120 ms, " + juce::String (longRelease[200], 1) + " con 450");

        const auto withAuto = pumping (300.0f, true);
        check (withAuto[480] < 0.5f && std::abs (withAuto[200] - curve[200]) < 1.5f, "Auto release non toglie il pumping fra un colpo e l'altro");
    }

    {
        // Con una nota lunga sopra la soglia, Auto release tiene: niente pompa dopo un colpo breve dentro la nota
        auto compressor = makeCompressor();
        set (*compressor, "threshold", -20.0f);
        set (*compressor, "ratio", 4.0f);
        set (*compressor, "attack", 1.0f);
        set (*compressor, "release", 100.0f);
        set (*compressor, "autoRelease", 1.0f);
        compressor->reset();
        run (*compressor, 110.0, 0.5f); // due secondi di nota lunga a -6 dB
        check (compressor->getReduction() > 2.0f, "Auto release: sulla nota lunga resta giù (" + juce::String (compressor->getReduction(), 1) + " dB)");
    }

    {
        // I preset di fabbrica cambiano le manopole, non la sorgente del sidechain
        CompressorProcessor compressor;
        compressor.setSidechainSource (Sidechain::Kind::track, 42);
        const auto& presets = CompressorProcessor::factoryPresets();
        const auto pump = std::find_if (presets.begin(), presets.end(), [] (const EffectPresets::Factory& p) { return p.name == "Pumping bass"; });
        check (pump != presets.end() && presets.size() >= 8, "ci sono i preset di fabbrica, Pumping bass compreso");

        if (pump != presets.end())
        {
            set (compressor, "mix", 0.3f);
            EffectPresets::apply (compressor.parameters, *pump);
            const auto value = [&] (const char* id) { return compressor.parameters.getParameter (id)->convertFrom0to1 (compressor.parameters.getParameter (id)->getValue()); };

            check (std::abs (value ("threshold") + 30.0f) < 0.05f && std::abs (value ("release") - 300.0f) < 1.0f && value ("scOn") > 0.5f,
                   "Pumping bass: soglia, release e sidechain acceso");
            check (std::abs (value ("mix") - 1.0f) < 0.001f, "quello che il preset non dice torna al valore di partenza");
            check (compressor.getSidechainSource().second == 42, "la sorgente del sidechain resta quella scelta");
            check (EffectPresets::currentName (compressor.parameters) == "Pumping bass", "il pannello sa quale preset è");

            // Un preset salvato (lo stato) si rimette uguale in un altro compressore
            const auto saved = compressor.parameters.copyState().createXml();
            CompressorProcessor other;
            check (EffectPresets::apply (other.parameters, *saved) && std::abs (other.parameters.getParameter ("release")->convertFrom0to1 (
                                                                                    other.parameters.getParameter ("release")->getValue()) - 300.0f) < 1.0f,
                   "un preset salvato si rimette in un altro compressore");

            juce::XmlElement wrong ("Reverb");
            check (! EffectPresets::apply (other.parameters, wrong), "il preset di un altro effetto non si mette");
        }
    }
}
