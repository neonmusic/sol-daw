// Test di Sol Pad: le tabelle d'onda, il suono di partenza (suona, non satura, è largo), l'attacco lento e la coda
// lunga, CHORD (un tasto, un accordo) e HOLD (le note restano, un tasto nuovo cambia l'accordo), l'assolo di uno
// strato (D un'ottava sotto, A all'altezza giusta), BLEND (in un angolo suona solo quello strato), Mono (una voce),
// gli LFO che si muovono, lo stato che si salva e si ritrova, tutti i suoni di fabbrica, Sol Pad su una traccia.

#include "../src/pad/SolPadProcessor.h"
#include "../src/pad/PadWavetables.h"
#include "../src/pad/PadEditView.h"
#include "../src/pad/PadDesign.h"
#include "../src/AudioEngine.h"
#include "TestCheck.h"
#include <set>

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 256;

    void set (SolPadProcessor& pad, const char* id, float value)
    {
        auto* parameter = pad.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Note (nota, campione, acceso) e i due canali per totalSamples; after: chiamata dopo ogni blocco
    std::pair<std::vector<float>, std::vector<float>> play (SolPadProcessor& pad, std::vector<std::tuple<int, int, bool>> events, int totalSamples,
                                                            std::function<void (int done)> after = {})
    {
        pad.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> left, right;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer midi;

            for (auto [note, at, on] : events)
                if (at >= done && at < done + blockSize)
                    midi.addEvent (on ? juce::MidiMessage::noteOn (1, note, 1.0f) : juce::MidiMessage::noteOff (1, note), at - done);

            pad.processBlock (buffer, midi);
            left.insert (left.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
            right.insert (right.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + blockSize);

            if (after != nullptr)
                after (done);
        }

        return { left, right };
    }

    float rms (const std::vector<float>& samples, size_t from, size_t to)
    {
        double sum = 0.0;

        for (auto i = from; i < to && i < samples.size(); ++i)
            sum += samples[i] * samples[i];

        return (float) std::sqrt (sum / std::max<size_t> (1, to - from));
    }

    float peak (const std::vector<float>& samples)
    {
        auto loudest = 0.0f;

        for (auto v : samples)
            loudest = std::max (loudest, std::isfinite (v) ? std::abs (v) : 100.0f);

        return loudest;
    }

    double frequency (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto crossings = 0;

        for (auto i = from + 1; i < to; ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                ++crossings;

        return crossings * sampleRate / (double) (to - from);
    }

    // Un suono pulito per misurare: niente effetti, niente filtro, niente LFO né giro di BLEND, una copia
    void plain (SolPadProcessor& pad)
    {
        for (const auto* id : { "chorusOn", "delayOn", "spaceOn", "lfo1Amount", "lfo2Amount", "orbitSize", "aSweep", "bDrift" })
            set (pad, id, 0.0f);

        set (pad, "filterType", 4);
        set (pad, "unison", 1);
        set (pad, "attack", 0.005f);
    }
}

void runPadTests()
{
    std::cout << "Sol Pad: lo strumento per i pad\n";

    {
        PadWavetables::prepare();
        std::vector<float> frame ((size_t) PadWavetables::frameSize);
        auto allGood = PadWavetables::names().size() == PadWavetables::numTables;

        for (int table = 0; table < PadWavetables::numTables; ++table)
            for (const auto position : { 0.0f, 0.5f, 1.0f })
            {
                PadWavetables::frameAt (table, position, frame.data());
                auto loudest = 0.0f;

                for (auto v : frame)
                    loudest = std::max (loudest, std::abs (v));

                allGood = allGood && loudest > 0.5f && loudest <= 1.01f;
            }

        check (allGood, "12 tabelle d'onda, ogni forma piena e senza superare 1");
        check (PadWavetables::levelFor (2000.0, sampleRate) > PadWavetables::levelFor (60.0, sampleRate),
               "le note alte leggono la versione con meno armoniche (niente aliasing)");
    }

    {
        SolPadProcessor pad;
        check (pad.getSoundName() == "Below the Sea of Glass" && pad.isAtDefaults(), "appena creato: il suono di partenza, ai valori di partenza");
        const auto [left, right] = play (pad, { { 48, 0, true }, { 48, (int) (2.5 * sampleRate), false } }, (int) (4.0 * sampleRate));
        const auto early = rms (left, 0, (size_t) (0.1 * sampleRate));
        const auto full = rms (left, (size_t) (1.8 * sampleRate), (size_t) (2.4 * sampleRate));
        const auto tail = rms (left, (size_t) (3.0 * sampleRate), (size_t) (3.5 * sampleRate));
        auto difference = 0.0;

        for (size_t i = (size_t) sampleRate; i < (size_t) (2.0 * sampleRate); ++i)
            difference += std::abs (left[i] - right[i]);

        check (full > 0.02f, "il suono di partenza suona (" + juce::String (full, 3) + ")");
        check (peak (left) < 1.0f && peak (right) < 1.0f, "e non satura (picco " + juce::String (std::max (peak (left), peak (right)), 2) + ")");
        check (early < full * 0.5f, "l'attacco è lento: entra piano");
        check (tail > full * 0.05f, "lasciato il tasto, la coda continua (rilascio lungo e spazio)");
        check (difference > 10.0, "è largo: sinistra e destra diverse (Unison aperto, chorus)");
    }

    {
        SolPadProcessor pad;
        set (pad, "chord", 7); // Min 9
        play (pad, { { 60, 0, true } }, blockSize * 4);
        check (pad.isNoteSounding (60) && pad.isNoteSounding (63) && pad.isNoteSounding (67) && pad.isNoteSounding (70)
                   && pad.isNoteSounding (74) && pad.getActiveVoices() == 5,
               "CHORD Min 9: un tasto suona cinque note");
    }

    {
        SolPadProcessor pad;
        set (pad, "chord", 1); // Major
        set (pad, "hold", 1.0f);
        set (pad, "release", 0.05f);
        play (pad, { { 60, 0, true }, { 60, blockSize * 2, false } }, blockSize * 20);
        const auto kept = pad.isNoteSounding (60) && pad.isNoteSounding (64) && pad.isNoteSounding (67);
        play (pad, { { 62, 0, true }, { 62, blockSize, false } }, (int) (0.6 * sampleRate));
        check (kept, "HOLD: lasciato il tasto, l'accordo resta");
        check (pad.isNoteSounding (62) && pad.isNoteSounding (66) && ! pad.isNoteSounding (60) && ! pad.isNoteSounding (64),
               "un tasto nuovo cambia l'accordo tenuto");
        set (pad, "hold", 0.0f);
        play (pad, {}, (int) (0.6 * sampleRate));
        check (! pad.isNoteSounding (62) && pad.getActiveVoices() == 0, "HOLD spento: le note tenute si chiudono");
    }

    {
        SolPadProcessor pad;
        plain (pad);
        set (pad, "solo", 4);
        set (pad, "dWarmth", 0.0f);
        const auto [left, right] = play (pad, { { 60, 0, true } }, (int) sampleRate);
        const auto hz = frequency (left, (size_t) (0.3 * sampleRate), (size_t) sampleRate);
        check (std::abs (hz - 130.8) < 4.0, "assolo di D: il tappeto suona un'ottava sotto (" + juce::String (hz, 1) + " Hz)");
    }

    {
        SolPadProcessor pad;
        plain (pad);
        set (pad, "solo", 1);
        set (pad, "aTable", 8);
        set (pad, "aPosition", 0.0f);
        const auto [left, right] = play (pad, { { 69, 0, true } }, (int) sampleRate);
        const auto hz = frequency (left, (size_t) (0.3 * sampleRate), (size_t) sampleRate);
        check (std::abs (hz - 440.0) < 6.0, "assolo di A: la tabella suona alla nota giusta (" + juce::String (hz, 1) + " Hz)");
    }

    {
        SolPadProcessor pad;
        plain (pad);
        set (pad, "blendX", 0.0f);
        set (pad, "blendY", 0.0f);
        set (pad, "aOn", 0.0f);
        const auto [silent, unused] = play (pad, { { 60, 0, true } }, (int) (0.5 * sampleRate));
        set (pad, "aOn", 1.0f);
        const auto [sounding, unused2] = play (pad, { { 62, 0, true } }, (int) (0.5 * sampleRate));
        check (peak (silent) < 1.0e-4f && peak (sounding) > 0.01f, "BLEND nell'angolo A: suona solo A (spento A, silenzio)");
    }

    {
        SolPadProcessor pad;
        set (pad, "voiceMode", 1);
        play (pad, { { 60, 0, true }, { 64, blockSize * 2, true }, { 67, blockSize * 4, true } }, blockSize * 8);
        check (pad.getActiveVoices() == 1, "Mono: una voce sola anche con tre tasti");
    }

    {
        SolPadProcessor pad;
        set (pad, "lfo1Sync", 0.0f);
        set (pad, "lfo1Rate", 2.0f);
        std::set<int> seen;
        play (pad, {}, (int) sampleRate, [&pad, &seen] (int) { seen.insert (juce::roundToInt (pad.getLfoValue (0) * 10.0f)); });
        check (seen.size() > 10, "LFO 1 libero a 2 Hz: il suo valore va su e giù");
    }

    {
        SolPadProcessor pad;
        set (pad, "aTable", 3);
        set (pad, "cutoff", 800.0f);
        set (pad, "chord", 5);
        pad.setSoundName ("Mio pad");
        const auto state = pad.getStateXml();
        SolPadProcessor other;
        const auto loaded = state != nullptr && other.setStateXml (*state);
        check (loaded && juce::roundToInt (other.parameters.getRawParameterValue ("aTable")->load()) == 3
                   && std::abs (other.parameters.getRawParameterValue ("cutoff")->load() - 800.0f) < 1.0f
                   && juce::roundToInt (other.parameters.getRawParameterValue ("chord")->load()) == 5 && other.getSoundName() == "Mio pad",
               "lo stato si salva e si ritrova (tabella, filtro, accordo, nome)");
        check (! other.setStateXml (juce::XmlElement ("SolSynth1")), "uno stato di un altro strumento non è di Sol Pad");
    }

    {
        auto allGood = true;
        juce::String worst;

        for (int i = 0; i < (int) SolPadProcessor::factorySounds().size(); ++i)
        {
            SolPadProcessor pad;
            pad.useFactorySound (i);
            set (pad, "attack", std::min (1.0f, pad.parameters.getRawParameterValue ("attack")->load()));
            const auto [left, right] = play (pad, { { 57, 0, true }, { 60, 0, true }, { 64, 0, true } }, (int) (2.5 * sampleRate));
            const auto loud = rms (left, (size_t) (1.5 * sampleRate), (size_t) (2.5 * sampleRate));
            const auto top = std::max (peak (left), peak (right));

            if (loud < 0.03f || loud > 0.3f || top >= 0.95f || pad.getSoundName() != SolPadProcessor::factorySounds()[(size_t) i].name)
            {
                allGood = false;
                worst << SolPadProcessor::factorySounds()[(size_t) i].name << " (" << juce::String (loud, 3) << ", " << juce::String (top, 2) << ") ";
            }
        }

        check (allGood, "i " + juce::String ((int) SolPadProcessor::factorySounds().size())
                            + " suoni di fabbrica suonano un accordo, con volumi simili e senza saturare " + worst);
    }

    {
        SolPadProcessor pad;
        set (pad, "chord", 8); // Min 11: sei note
        set (pad, "unison", 9);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        play (pad, { { 48, 0, true }, { 55, 0, true } }, (int) sampleRate);
        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
        std::cout << "  (12 voci con 9 copie per 1 s di suono: " << juce::String (seconds, 3) << " s di calcolo)\n";
        check (seconds < 1.0, "12 voci con tutte le copie si calcolano più in fretta del tempo reale");
    }

    {
        SolPadProcessor pad;
        auto allStyles = true;

        for (const auto& style : PadDesign::styles())
        {
            pad.setGenerateStyle (style);
            const auto before = pad.getSoundName();
            pad.generate();
            const auto [left, right] = play (pad, { { 57, 0, true }, { 60, 0, true }, { 64, 0, true } }, (int) (2.5 * sampleRate));
            const auto loud = rms (left, (size_t) (2.0 * sampleRate), (size_t) (2.5 * sampleRate));
            allStyles = allStyles && pad.getSoundName() != before && loud > 0.01f && std::max (peak (left), peak (right)) < 0.95f;
        }

        check (allStyles, "GENERATE fa un pad nuovo per ognuno dei 10 stili, con un nome, che suona senza saturare");
        check (pad.getHistory().size() == 8 && pad.getHistory().front().name == "Below the Sea of Glass",
               "gli ultimi 8 suoni si ricordano, il primo è quello di partenza");

        const auto cutoffBefore = pad.parameters.getRawParameterValue ("cutoff")->load();
        const auto nameBefore = pad.getSoundName();
        pad.mutate (0.5f);
        check (pad.getSoundName() == nameBefore + " (2)" && ! juce::exactlyEqual (pad.parameters.getRawParameterValue ("cutoff")->load(), cutoffBefore),
               "MUTATE sposta il suono e lo numera (2)");
        pad.mutate (0.5f);
        check (pad.getSoundName() == nameBefore + " (3)", "una mutazione dopo l'altra: (3)");

        pad.recall (0);
        check (pad.getSoundName() == "Below the Sea of Glass" && pad.isAtDefaults(), "dagli ultimi suoni si torna a quello di partenza");
    }

    {
        // Le macro: Dark scurisce (meno passaggi per lo zero), Depth porta giù, Shimmer e Freeze restano puliti
        auto brightness = [] (const std::vector<float>& samples)
        {
            double edges = 0.0, energy = 0.0;

            for (size_t i = (size_t) sampleRate; i < (size_t) (2.0 * sampleRate); ++i)
            {
                edges += std::abs (samples[i] - samples[i - 1]);
                energy += std::abs (samples[i]);
            }

            return edges / std::max (1.0e-9, energy);
        };

        SolPadProcessor normal, dark, deep;
        for (auto* pad : { &normal, &dark, &deep })
            set (*pad, "attack", 0.05f);

        set (dark, "mDark", 1.0f);
        set (deep, "mDepth", 1.0f);
        const auto chord = std::vector<std::tuple<int, int, bool>> { { 60, 0, true }, { 64, 0, true }, { 67, 0, true } };
        const auto [normalLeft, a] = play (normal, chord, (int) (2.0 * sampleRate));
        const auto [darkLeft, b] = play (dark, chord, (int) (2.0 * sampleRate));
        const auto [deepLeft, c] = play (deep, chord, (int) (2.0 * sampleRate));
        check (brightness (darkLeft) < brightness (normalLeft) * 0.7, "la macro Dark scurisce il pad");
        check (brightness (deepLeft) < brightness (normalLeft), "la macro Depth lo porta più giù");

        SolPadProcessor shimmering;
        set (shimmering, "mShimmer", 1.0f);
        set (shimmering, "attack", 0.05f);
        const auto [shimmerLeft, d] = play (shimmering, { { 60, 0, true }, { 60, (int) (2.0 * sampleRate), false } }, (int) (12.0 * sampleRate));
        const auto lateShimmer = rms (shimmerLeft, (size_t) (10.0 * sampleRate), (size_t) (12.0 * sampleRate));
        check (peak (shimmerLeft) < 0.95f && lateShimmer < rms (shimmerLeft, (size_t) sampleRate, (size_t) (2.0 * sampleRate)),
               "Shimmer al massimo: sale, ma resta pulito e si spegne (non si accumula)");

        SolPadProcessor frozen, free;
        for (auto* pad : { &frozen, &free })
        {
            set (*pad, "attack", 0.05f);
            set (*pad, "release", 0.5f);
        }

        set (frozen, "mFreeze", 1.0f);
        const auto stop = std::vector<std::tuple<int, int, bool>> { { 60, 0, true }, { 60, (int) (1.0 * sampleRate), false } };
        const auto [frozenLeft, e] = play (frozen, stop, (int) (20.0 * sampleRate));
        const auto [freeLeft, f] = play (free, stop, (int) (20.0 * sampleRate));
        const auto frozenLate = rms (frozenLeft, (size_t) (18.0 * sampleRate), (size_t) (20.0 * sampleRate));
        check (frozenLate > 0.002f && frozenLate > rms (freeLeft, (size_t) (18.0 * sampleRate), (size_t) (20.0 * sampleRate)) * 4.0f
                   && peak (frozenLeft) < 0.95f,
               "Freeze al massimo: lasciato il tasto, la nuvola resta (dopo 18 s ancora " + juce::String (frozenLate, 4) + "), pulita");
    }

    {
        // EVOLVE: 4 battute a 120 = 8 secondi; a metà strada il viaggio è a metà, un accordo nuovo lo fa ripartire
        SolPadProcessor pad;
        set (pad, "evolveOn", 1.0f);
        set (pad, "evolveLength", 0);
        play (pad, { { 60, 0, true } }, (int) (4.0 * sampleRate));
        const auto halfWay = pad.getEvolveProgress();
        play (pad, { { 60, 0, false }, { 62, blockSize * 2, true } }, (int) (0.5 * sampleRate));
        check (std::abs (halfWay - 0.5f) < 0.03f && pad.getEvolveProgress() < 0.1f,
               "EVOLVE: a metà del tempo è a metà strada (" + juce::String (halfWay, 2) + "); un accordo nuovo lo fa ripartire");

        SolPadProcessor still, moving;
        for (auto* p : { &still, &moving })
        {
            plain (*p);
            set (*p, "solo", 2); // B, il dente di sega: tutte le armoniche
            set (*p, "filterType", 0);
            set (*p, "cutoff", 300.0f);
        }

        set (moving, "evolveOn", 1.0f);
        set (moving, "evolveLength", 0);
        set (moving, "evolveTarget1", 2); // Cutoff
        set (moving, "evolveAmount1", 1.0f);
        set (moving, "evolveAmount2", 0.0f);
        set (moving, "evolveAmount3", 0.0f);
        set (moving, "evolveAmount4", 0.0f);
        const auto [stillLeft, g] = play (still, { { 48, 0, true } }, (int) (8.0 * sampleRate));
        const auto [movingLeft, h] = play (moving, { { 48, 0, true } }, (int) (8.0 * sampleRate));
        auto lateBrightness = [] (const std::vector<float>& samples)
        {
            double edges = 0.0, energy = 0.0;

            for (size_t i = (size_t) (7.0 * sampleRate); i < (size_t) (8.0 * sampleRate); ++i)
            {
                edges += std::abs (samples[i] - samples[i - 1]);
                energy += std::abs (samples[i]);
            }

            return edges / std::max (1.0e-9, energy);
        };

        SolPadProcessor open;
        plain (open);
        set (open, "solo", 2);
        set (open, "filterType", 0);
        set (open, "cutoff", 4800.0f); // 300 Hz e quattro ottave: dove arriva il viaggio
        const auto [openLeft, o] = play (open, { { 48, 0, true } }, (int) (8.0 * sampleRate));
        check (lateBrightness (movingLeft) > lateBrightness (stillLeft) * 1.1
                   && std::abs (lateBrightness (movingLeft) - lateBrightness (openLeft)) < lateBrightness (openLeft) * 0.03,
               "EVOLVE sul Cutoff: in fondo al viaggio il filtro è aperto quanto a 4,8 kHz");
    }

    {
        AudioEngine::Track track (1, false);
        track.instrumentKind.store ((int) AudioEngine::InstrumentKind::pad);
        const auto state = track.instrumentState();
        check (state != nullptr && state->hasTagName ("SolPad") && track.isInstrumentAtDefaults()
                   && track.instrument().getName() == "Sol Pad",
               "su una traccia: lo stato di Sol Pad, appena creato");
        set (track.pad, "cutoff", 500.0f);
        check (! track.isInstrumentAtDefaults(), "girata una manopola, non è più come appena creato");
    }

    // I suoni di fabbrica fatti con GENERATE (solo se si chiede: SOL_PAD_FACTORY_OUT=file): dieci per stile, con un nome
    // tutto loro, portati allo stesso volume; quelli che restano troppo piani si scartano
    if (const auto out = juce::SystemStats::getEnvironmentVariable ("SOL_PAD_FACTORY_OUT", {}); out.isNotEmpty())
    {
        juce::StringArray names, lines;

        for (const auto& sound : SolPadProcessor::factorySounds())
            names.add (sound.name);

        for (const auto& style : PadDesign::styles())
        {
            juce::Random dice ((juce::int64) style.hashCode64() + 2026);
            auto made = 0;

            while (made < 10)
            {
                auto values = PadDesign::generate (style, dice);
                bool quiet = false;
                const auto volume = PadDesign::levelledVolume (values, &quiet);
                auto name = PadDesign::nameFor (dice);

                if (quiet || names.contains (name))
                    continue;

                names.add (name);
                juce::String line;
                line << "{ \"" << name << "\", \"" << style << "\", { ";

                for (const auto& [id, value] : values)
                    line << "{ \"" << id << "\", " << juce::String (value, 4) << "f }, ";

                line << "{ \"volume\", " << juce::String (volume, 3) << "f } } },";
                lines.add (line);
                ++made;
            }
        }

        juce::File (out).replaceWithText (lines.joinIntoString ("\n") + "\n");
        std::cout << "  " << lines.size() << " suoni scritti in " << out << "\n";
    }

    // Le foto per controllare il disegno (solo se si chiede: SOL_PROBE_DIR=cartella)
    if (const auto folder = juce::SystemStats::getEnvironmentVariable ("SOL_PROBE_DIR", {}); folder.isNotEmpty())
    {
        juce::ScopedJuceInitialiser_GUI gui;
        SolPadProcessor pad;
        set (pad, "chord", 7);
        set (pad, "hold", 1.0f);
        play (pad, { { 48, 0, true }, { 48, blockSize, false } }, (int) (2.0 * sampleRate));

        auto save = [&folder] (juce::Component& component, const juce::String& name)
        {
            const auto image = component.createComponentSnapshot (component.getLocalBounds(), true, 1.0f);
            juce::File file (juce::File (folder).getChildFile (name));
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
        };

        std::unique_ptr<juce::AudioProcessorEditor> editor (pad.createEditor());
        save (*editor, "sol-pad-panel.png");

        PadEditView view (pad);
        view.setSize (1000, 680);

        for (int layer = 0; layer < 4; ++layer)
        {
            view.selectLayer (layer);
            save (view, "sol-pad-edit-" + juce::String (layer) + ".png");
        }

        set (pad, "evolveOn", 1.0f);
        set (pad, "mDark", 0.4f);
        set (pad, "mShimmer", 0.5f);
        view.showSimple (true);
        save (view, "sol-pad-simple.png");
        view.showSimple (false);
    }
}
