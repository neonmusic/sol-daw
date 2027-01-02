// Test dell'automazione: la curva fra i punti (dritta o morbida), il volume e le manopole dello strumento che si
// muovono da soli mentre suona (non da fermo, non mentre la corsia scrive), Annulla, il brano che la ricorda. Anche i
// gruppi, i ritorni e il Master hanno le loro corsie: le manopole giuste, il suono che si muove, salvate, Annulla.

#include "../src/Automation.h"
#include "../src/ControllerPages.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

void runAutomationTests()
{
    std::cout << "Automazione: la curva\n";
    {
        AutomationLane lane;
        check (! lane.valueAt (1.0).has_value(), "senza punti la curva non dice niente");

        lane.points = { { 0.0, 0.0f, false }, { 4.0, 1.0f, true }, { 8.0, 0.0f, false } };
        check (std::abs (*lane.valueAt (2.0) - 0.5f) < 1.0e-6f && std::abs (*lane.valueAt (1.0) - 0.25f) < 1.0e-6f,
               "fra due punti la curva dritta va dritta");
        check (std::abs (*lane.valueAt (6.0) - 0.5f) < 1.0e-6f && *lane.valueAt (5.0) > 0.75f,
               "la curva morbida parte piano (un quarto dopo è ancora sopra i tre quarti)");
        check (juce::exactlyEqual (*lane.valueAt (-1.0), 0.0f) && juce::exactlyEqual (*lane.valueAt (20.0), 0.0f),
               "prima del primo punto e dopo l'ultimo resta al loro valore");
    }

    std::cout << "Automazione: il motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        auto& track = engine.getTrack (0);

        check (std::abs (*Automation::read (track, "volume") - 0.8f) < 0.05f, "0 dB sta a circa 4/5 della scala, come il fader");

        Automation::apply (track, "pan", 0.25f);
        check (std::abs (track.channel.getPan() + 0.5f) < 1.0e-6f && Automation::text (track, "pan", 0.25f) == "25L",
               "il pan: un quarto della scala è 25L");

        const auto parameters = Automation::parametersOf (engine, track);
        // Una manopola continua (non un selettore a scatti, come la forma d'onda)
        const auto synthParameter = std::find_if (parameters.begin(), parameters.end(), [&track] (const Automation::Parameter& p)
        {
            if (! p.id.startsWith ("synth:"))
                return false;

            for (auto* parameter : track.synth.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                    if ("synth:" + ranged->getParameterID() == p.id)
                        return ! ranged->isDiscrete() && ranged->getNormalisableRange().interval <= 0.0f;

            return false;
        });
        check (parameters.size() > 4 && synthParameter != parameters.end(), "si possono automatizzare il mixer e le manopole di Sol Synth");

        // Le manopole sul banco del visore: senza strumento solo il mixer; con Sol Synth prima il filtro e gli inviluppi,
        // pagine da 16 al massimo, ogni manopola una volta sola, il mixer in fondo
        {
            const auto empty = ControllerPages::pagesOf (engine, track);
            const auto withSynth = [&engine, &track]
            {
                engine.setInstrument (track.midi.getId(), AudioEngine::InstrumentKind::synth);
                return ControllerPages::pagesOf (engine, track);
            }();
            juce::StringArray seen;
            bool atMostEight = true, once = true;

            for (const auto& page : withSynth)
            {
                atMostEight = atMostEight && ! page.knobs.empty() && page.knobs.size() <= (size_t) ControllerPages::knobsPerPage;

                for (const auto& knob : page.knobs)
                {
                    once = once && ! seen.contains (knob.id);
                    seen.add (knob.id);
                }
            }

            check ((track.hasInstrument() || (empty.size() == 1 && empty[0].name == "Mixer"))
                       && withSynth.size() > 3 && withSynth[0].name == "Filter + Envelope" && withSynth[0].knobs[0].id == "synth:cutoff"
                       && withSynth[0].knobs.size() == 16 && withSynth.back().name == "Mixer" && atMostEight && once,
                   "il controller del visore: Filter + Envelope di Sol Synth per prima, pagine da 16, il Mixer in fondo");
        }

        // Il volume da 0 dB a -inf in quattro battiti (2 secondi)
        const auto zeroDb = *Automation::read (track, "volume");
        AutomationLane volume;
        volume.parameter = "volume";
        volume.points = { { 0.0, zeroDb, false }, { 4.0, 0.0f, false } };
        AutomationLane filter;

        if (synthParameter != parameters.end())
        {
            filter.parameter = synthParameter->id;
            filter.points = { { 0.0, 0.1f, false }, { 4.0, 0.9f, false } };
        }

        track.midi.setAutomation ({ volume, filter });

        juce::AudioBuffer<float> buffer (2, 512);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (std::abs (track.channel.getVolumeDb()) < 0.01f, "da fermo la curva non muove niente");

        engine.transport.play();

        for (int i = 0; i < 94; ++i) // un secondo: due battiti
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        const auto halfWay = Automation::read (track, "volume");
        check (halfWay.has_value() && std::abs (*halfWay - zeroDb * 0.5f) < 0.02f,
               "a metà strada il volume è a metà della curva (" + Automation::text (track, "volume", halfWay.value_or (0.0f)) + ")");

        const auto knob = synthParameter != parameters.end() ? Automation::read (track, synthParameter->id) : std::nullopt;
        check (knob.has_value() && std::abs (*knob - 0.5f) < 0.02f, "anche la manopola di Sol Synth segue la sua curva");

        // In scrittura la curva non comanda: la manopola resta dove l'hai messa
        auto writing = track.midi.getAutomation();
        writing[0].writing = true;
        track.midi.setAutomation (writing);
        Automation::apply (track, "volume", 0.3f);

        for (int i = 0; i < 10; ++i)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        check (std::abs (*Automation::read (track, "volume") - 0.3f) < 1.0e-4f, "mentre la corsia scrive, comanda la manopola");
        engine.transport.stop();

        // Annulla
        engine.history.beginEdit (track.midi);
        track.midi.setAutomation ({});
        engine.history.undo();
        check (track.midi.getAutomation().size() == 2 && track.midi.getAutomation()[0].points.size() == 2, "Annulla rimette la curva");

        // Nel brano
        auto saved = track.midi.getAutomation();
        saved[0].points[0].smooth = true;
        saved[1].visible = false;
        track.midi.setAutomation (saved);
        const auto read = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()));
        const auto& lanes = read.has_value() ? read->tracks[0].automation : AutomationList {};
        check (lanes.size() == 2 && lanes[0].parameter == "volume" && lanes[0].points.size() == 2 && lanes[0].points[0].smooth
                   && ! lanes[0].writing && ! lanes[1].visible && std::abs (lanes[0].points[1].beat - 4.0) < 1.0e-9,
               "il brano ricorda le curve, i punti morbidi e le corsie nascoste");
    }

    std::cout << "Automazione: gruppi, ritorni e Master\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        const auto group = engine.createGroup ({ engine.getTrack (0).midi.getId() }, "Drums");
        auto* onMaster = engine.masterEffects.add ("utility");
        auto* onReturn = engine.getReturn (0).effects.add ("utility");
        const auto ids = [] (const std::vector<Automation::Parameter>& parameters)
        {
            juce::StringArray list;

            for (const auto& parameter : parameters)
                list.add (parameter.id);

            return list;
        };

        const auto master = ids (Automation::parametersOf (Automation::ofMaster (engine)));
        const auto back = ids (Automation::parametersOf (Automation::ofReturn (engine, 0)));
        const auto bus = ids (Automation::parametersOf (Automation::ofGroup (engine, group)));
        const auto masterGain = "fx" + juce::String (onMaster->id) + ":gain", returnGain = "fx" + juce::String (onReturn->id) + ":gain";
        check (master.contains ("volume") && ! master.contains ("pan") && ! master.contains ("sendA") && master.contains (masterGain)
                   && back.contains ("pan") && ! back.contains ("sendA") && back.contains (returnGain)
                   && bus.contains ("pan") && bus.contains ("sendA") && bus.contains ("sendB"),
               "Le manopole giuste: il Master volume ed effetti (niente pan), i ritorni senza mandate, i gruppi con le mandate");

        check (engine.findLanes (AudioEngine::masterLanesId) == engine.masterLanes.get()
                   && engine.findLanes (AudioEngine::groupLanesId (group)) == engine.getGroup (group).lanes.get()
                   && engine.findLanes (AudioEngine::returnLanesId (1)) == engine.getReturn (1).lanes.get()
                   && engine.findLanes (engine.getTrack (0).midi.getId()) == &engine.getTrack (0).midi,
               "Ogni corsia si ritrova dal suo numero (anche per Annulla)");

        // Le curve: il volume del Master scende, il Gain dell'effetto del ritorno sale, il pan del gruppo va a destra
        const auto zeroDb = *Automation::read (Automation::ofMaster (engine), "volume");
        engine.masterLanes->setAutomation ({ AutomationLane { "volume", { { 0.0, zeroDb, false }, { 4.0, 0.0f, false } }, true, false } });
        engine.getReturn (0).lanes->setAutomation ({ AutomationLane { returnGain, { { 0.0, 0.0f, false }, { 4.0, 1.0f, false } }, true, false } });
        engine.getGroup (group).lanes->setAutomation ({ AutomationLane { "pan", { { 0.0, 0.5f, false }, { 4.0, 1.0f, false } }, true, false } });

        juce::AudioBuffer<float> buffer (2, 512);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (std::abs (engine.master.getVolumeDb()) < 0.01f, "Da fermo le curve dei bus non muovono niente");

        engine.transport.play();

        for (int i = 0; i < 94; ++i) // un secondo: due battiti, metà strada
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        const auto masterNow = *Automation::read (Automation::ofMaster (engine), "volume");
        const auto returnNow = *Automation::read (Automation::ofReturn (engine, 0), returnGain);
        const auto panNow = engine.getGroup (group).channel.getPan();
        check (std::abs (masterNow - zeroDb * 0.5f) < 0.02f && std::abs (returnNow - 0.5f) < 0.02f && std::abs (panNow - 0.5f) < 0.03f,
               "Mentre suona: il volume del Master, la manopola dell'effetto del ritorno e il pan del gruppo seguono le loro curve");
        engine.transport.stop();

        // Il brano le ricorda
        const auto saved = engine.captureProject();
        auto read = ProjectFile::fromXml (*ProjectFile::toXml (saved));
        AudioEngine loaded;
        loaded.prepareToPlay (512, 48000.0);

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        const auto loadedGroup = loaded.isGroup (0) ? 0 : -1;
        check (read.has_value() && loaded.masterLanes->getAutomation().size() == 1 && loaded.masterLanes->getAutomation()[0].points.size() == 2
                   && loaded.getReturn (0).lanes->getAutomation().size() == 1 && loaded.getReturn (0).lanes->getAutomation()[0].parameter == returnGain
                   && loadedGroup == 0 && loaded.getGroup (0).lanes->getAutomation()[0].parameter == "pan" && loaded.getReturn (1).lanes->getAutomation().empty(),
               "Il brano ricorda le corsie dei gruppi, dei ritorni e del Master");

        // Annulla, come per le tracce
        engine.history.beginEdit (*engine.masterLanes);
        engine.masterLanes->setAutomation ({});
        engine.history.undo();
        check (engine.masterLanes->getAutomation().size() == 1, "Annulla riporta la curva del Master");

        // Un gruppo nuovo e un ritorno nuovo partono senza corsie
        engine.dissolveGroup (group);
        const auto again = engine.createGroup ({ engine.getTrack (0).midi.getId() }, "Again");
        engine.addReturn();
        check (engine.getGroup (again).lanes->getAutomation().empty() && engine.getReturn (2).lanes->getAutomation().empty(),
               "Un gruppo nuovo e un ritorno nuovo partono puliti");
    }
}
