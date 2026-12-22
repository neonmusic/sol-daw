// Test degli effetti: l'Utility (volume, pan, larghezza, mono, fase, bassi al centro), la catena (aggiungere,
// spostare, togliere, spegnere) nel suono di una traccia, il brano che la ricorda e l'automazione delle sue manopole;
// gli effetti divisi per famiglia nel menu; una traccia duplicata con tutto quello che ha.

#include "../src/Automation.h"
#include "../src/ProjectFile.h"
#include "../src/effects/Effects.h"
#include "../src/effects/UtilityProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;

    void setParameter (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    // Due seni (sinistra e destra) passati nell'Utility, dopo che i valori hanno finito di scorrere
    juce::AudioBuffer<float> run (UtilityProcessor& utility, double hz, float left, float right)
    {
        juce::AudioBuffer<float> buffer (2, 9600);
        juce::MidiBuffer midi;

        for (int block = 0; block < 4; ++block)
        {
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const auto t = (double) (block * buffer.getNumSamples() + i) / rate;
                const auto value = (float) std::sin (juce::MathConstants<double>::twoPi * hz * t);
                buffer.setSample (0, i, left * value);
                buffer.setSample (1, i, right * value);
            }

            utility.processBlock (buffer, midi);
        }

        return buffer;
    }

    float peak (const juce::AudioBuffer<float>& buffer, int channel)
    {
        return buffer.getMagnitude (channel, buffer.getNumSamples() / 2, buffer.getNumSamples() / 2);
    }
}

void runEffectsTests()
{
    std::cout << "Effetti: Utility\n";
    {
        UtilityProcessor utility;
        utility.prepareToPlay (rate, 9600);

        auto plain = run (utility, 440.0, 0.5f, 0.5f);
        check (std::abs (peak (plain, 0) - 0.5f) < 0.01f && std::abs (peak (plain, 1) - 0.5f) < 0.01f, "ai valori iniziali il suono passa com'è");

        setParameter (utility, "gain", 6.0206f);
        auto louder = run (utility, 440.0, 0.25f, 0.25f);
        check (std::abs (peak (louder, 0) - 0.5f) < 0.01f, "+6 dB raddoppia");
        setParameter (utility, "gain", 0.0f);

        setParameter (utility, "pan", 1.0f);
        auto right = run (utility, 440.0, 0.5f, 0.5f);
        check (peak (right, 0) < 0.01f && std::abs (peak (right, 1) - 0.5f) < 0.01f, "pan tutto a destra: tace la sinistra");
        setParameter (utility, "pan", 0.0f);

        setParameter (utility, "width", 0.0f);
        auto narrow = run (utility, 440.0, 0.5f, 0.0f);
        check (std::abs (peak (narrow, 0) - 0.25f) < 0.01f && std::abs (peak (narrow, 1) - 0.25f) < 0.01f, "larghezza zero: mono, uguale ai due lati");
        setParameter (utility, "width", 1.0f);

        setParameter (utility, "phaseL", 1.0f);
        auto flipped = run (utility, 440.0, 0.5f, 0.5f);
        check (flipped.getSample (0, 5000) * flipped.getSample (1, 5000) < 0.0f, "la fase girata a sinistra: i due lati opposti");
        setParameter (utility, "phaseL", 0.0f);

        // Bassi al centro: un basso solo "di lato" (sinistra e destra opposti) sparisce, uno acuto resta
        setParameter (utility, "bassMono", 150.0f);
        auto lowSide = run (utility, 50.0, 0.5f, -0.5f);
        auto highSide = run (utility, 2000.0, 0.5f, -0.5f);
        check (peak (lowSide, 0) < 0.06f && peak (highSide, 0) > 0.45f,
               "bassi al centro: sotto 150 Hz la differenza fra i lati sparisce (" + juce::String (peak (lowSide, 0), 3) + "), sopra resta");
    }

    std::cout << "Effetti: la catena nel suono\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, rate);
        engine.metronome.setEnabled (false);
        auto& track = engine.getTrack (0);

        auto* first = track.effects.add ("utility");
        auto* second = track.effects.add ("utility");
        check (first != nullptr && second != nullptr && track.effects.getSlots().size() == 2 && first->id != second->id,
               "due effetti in fila, ognuno con il suo numero");

        track.effects.move (second->id, 0);
        check (track.effects.getSlots().front()->id == second->id, "spostare un effetto");

        check (track.effects.add ("niente") == nullptr, "un effetto che non esiste non si aggiunge");

        // L'automazione arriva anche alle manopole degli effetti
        const auto gainId = "fx" + juce::String (first->id) + ":gain";
        const auto parameters = Automation::parametersOf (engine, track);
        check (std::any_of (parameters.begin(), parameters.end(), [&gainId] (const Automation::Parameter& p) { return p.id == gainId && p.section.contains ("Utility"); }),
               "le manopole degli effetti si possono automatizzare");

        Automation::apply (track, gainId, 1.0f);
        check (Automation::text (track, gainId, 1.0f).contains ("24"), "e si muovono (volume al massimo: +24 dB)");

        first->on.store (false);
        const auto saved = engine.captureProject();
        check (saved.tracks[0].effects.size() == 2 && saved.tracks[0].effects[1].type == "utility" && ! saved.tracks[0].effects[1].on,
               "il brano ricorda la catena e quale effetto è spento");

        auto read = ProjectFile::fromXml (*ProjectFile::toXml (saved));
        AudioEngine loaded;

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        const auto& slots = loaded.getTrack (0).effects.getSlots();
        auto loadedGain = std::optional<float>();

        if (slots.size() == 2)
            loadedGain = Automation::read (loaded.getTrack (0), "fx" + juce::String (slots[1]->id) + ":gain");

        check (slots.size() == 2 && ! slots[1]->on.load() && slots[1]->id == first->id && loadedGain.has_value() && *loadedGain > 0.99f,
               "riaprendo il brano: stessi effetti, stesso numero, stesse manopole");

        track.effects.remove (second->id);
        check (track.effects.getSlots().size() == 1, "togliere un effetto");
    }

    std::cout << "Effetti: le famiglie del menu\n";
    {
        const auto families = Effects::categories();
        auto allMade = true, allPlaced = true;

        for (const auto& kind : Effects::all())
        {
            allMade = allMade && Effects::create (kind.type) != nullptr;
            allPlaced = allPlaced && families.contains (kind.category);
        }

        check (allMade && allPlaced && families.size() == 9 && families[0] == "EQ & Filter" && families[1] == "Dynamics",
               "ogni effetto si crea e sta in una delle " + juce::String (families.size()) + " famiglie (" + families.joinIntoString (", ") + ")");
    }

    std::cout << "Tracce: Duplicate\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, rate);
        auto& track = engine.getTrack (0);
        engine.addTrack (true); // un'altra traccia sotto: la copia va in mezzo
        Clip clip;
        clip.id = newClipId();
        clip.length = 8.0;
        clip.notes = { { 64, 0.0, 2.0, 100 } };
        track.midi.setClips ({ clip });
        track.midi.name = "Lead";
        track.channel.setVolumeDb (-6.0f);
        track.channel.setSendDb (0, -12.0f);
        auto* utility = track.effects.add ("utility");
        setParameter (*utility->processor, "gain", 3.0f);
        const auto gainId = "fx" + juce::String (utility->id) + ":gain";
        track.midi.setAutomation ({ AutomationLane { gainId, { { 0.0, 0.2f, false }, { 4.0, 0.8f, false } }, true, false } });
        setParameter (track.synth, "sustain", 0.25f);

        auto* copy = engine.duplicateTrack (track.midi.getId());
        const auto copyClips = copy != nullptr ? copy->midi.getClips() : ClipList {};
        const auto& slots = copy != nullptr ? copy->effects.getSlots() : track.effects.getSlots();
        const auto copiedGain = copy != nullptr && slots.size() == 1 ? Automation::read (*copy, "fx" + juce::String (slots[0]->id) + ":gain") : std::optional<float>();
        const auto originalGain = Automation::read (track, gainId);

        check (copy != nullptr && engine.getNumTracks() == 3 && engine.indexOfTrack (copy->midi.getId()) == 1 && copy->midi.name == "Lead copy"
                   && ! copy->isAudio, "la copia va subito sotto, con il nome \"Lead copy\"");
        check (copyClips.size() == 1 && copyClips[0].id != clip.id && copyClips[0].notes.size() == 1 && copyClips[0].notes[0].pitch == 64,
               "le note sono copiate (in un clip nuovo, suo)");
        check (copy != nullptr && slots.size() == 1 && slots[0]->type == "utility" && slots[0]->processor.get() != utility->processor.get()
                   && copiedGain.has_value() && originalGain.has_value() && std::abs (*copiedGain - *originalGain) < 1.0e-4f,
               "gli effetti sono copiati con le loro manopole (effetti suoi, non gli stessi)");
        check (copy != nullptr && std::abs (copy->channel.getVolumeDb() + 6.0f) < 0.01f && std::abs (copy->channel.getSendDb (0) + 12.0f) < 0.01f
                   && copy->midi.getAutomation().size() == 1 && copy->midi.getAutomation()[0].parameter == "fx" + juce::String (slots[0]->id) + ":gain",
               "il volume, le mandate e l'automazione (che ritrova il suo effetto)");
        check (copy != nullptr && std::abs (copy->synth.parameters.getRawParameterValue ("sustain")->load() - 0.25f) < 0.001f,
               "lo strumento con il suo suono");

        // La copia è indipendente: cambiare l'originale non la tocca
        track.midi.setClips ({});
        check (copy != nullptr && copy->midi.getClips().size() == 1, "cambiare l'originale non cambia la copia");
    }
}
