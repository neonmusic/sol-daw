#include "Automation.h"
#include "effects/Effects.h"
#include "PluginHost.h"

namespace Automation
{
    namespace
    {
        // La scala del fader del volume (0 dB a circa 4/5) e quella delle mandate
        const juce::NormalisableRange<float>& volumeRange()
        {
            static const auto range = []
            {
                juce::NormalisableRange<float> r (MixerChannel::minimumDb, MixerChannel::maximumDb);
                r.setSkewForCentre (-12.0f);
                return r;
            }();

            return range;
        }

        const juce::NormalisableRange<float>& sendRange()
        {
            static const auto range = []
            {
                juce::NormalisableRange<float> r (MixerChannel::minimumDb, 0.0f);
                r.setSkewForCentre (-18.0f);
                return r;
            }();

            return range;
        }

        int sendIndex (const juce::String& id)
        {
            return id.startsWith ("send") && id.length() == 5 ? id.getLastCharacter() - 'A' : -1;
        }

        juce::AudioProcessor* instrumentFor (AudioEngine::Track& track, const juce::String& prefix)
        {
            using Kind = AudioEngine::InstrumentKind;
            return prefix == "synth" ? (juce::AudioProcessor*) &track.instrumentFor (Kind::synth)
                 : prefix == "sampler" ? (juce::AudioProcessor*) &track.instrumentFor (Kind::sampler)
                 : prefix == "drum" ? (juce::AudioProcessor*) &track.instrumentFor (Kind::drum)
                 : prefix == "pad" ? (juce::AudioProcessor*) &track.instrumentFor (Kind::pad) : nullptr;
        }

        // I plugin degli altri hanno tante manopole (Surge XT più di 700): nel menu vanno a gruppi di 40
        constexpr int pluginGroupSize = 40;

        void addPluginParameters (std::vector<Parameter>& parameters, PluginHost& host, const juce::String& prefix, const juce::String& section)
        {
            auto* plugin = host.getPlugin();

            if (plugin == nullptr)
                return;

            std::vector<juce::AudioProcessorParameter*> automatable;

            for (auto* parameter : plugin->getParameters())
                if (parameter->isAutomatable())
                    automatable.push_back (parameter);

            const auto total = (int) automatable.size();

            for (int i = 0; i < total; ++i)
            {
                const auto group = total > pluginGroupSize
                                     ? section + " " + juce::String (i / pluginGroupSize * pluginGroupSize + 1) + "-"
                                           + juce::String (std::min (total, (i / pluginGroupSize + 1) * pluginGroupSize))
                                     : section;
                parameters.push_back ({ prefix + ":" + PluginHost::idOf (*automatable[(size_t) i]), automatable[(size_t) i]->getName (60), group });
            }
        }

        // Il plugin di un'automazione dei plugin: "plugin:..." (il synth della traccia) o "pl<numero>:..." (pagina Plugins)
        PluginHost* pluginHostOf (const Target& target, const juce::String& id)
        {
            if (target.track != nullptr && id.startsWith ("plugin:"))
                return ! target.track->isAudio && target.track->getInstrumentKind() == AudioEngine::InstrumentKind::plugin
                         ? &target.track->pluginInstrument : nullptr;

            if (target.plugins != nullptr && id.startsWith ("pl"))
                if (const auto* slot = target.plugins->find (id.substring (2).upToFirstOccurrenceOf (":", false, false).getIntValue()))
                    return dynamic_cast<PluginHost*> (slot->processor.get());

            return nullptr;
        }

        juce::AudioProcessorParameter* pluginParameter (const Target& target, const juce::String& id)
        {
            auto* host = pluginHostOf (target, id);
            return host != nullptr ? host->findParameter (id.fromFirstOccurrenceOf (":", false, false)) : nullptr;
        }

        juce::String prefixOf (AudioEngine::InstrumentKind kind)
        {
            using Kind = AudioEngine::InstrumentKind;
            return kind == Kind::sampler ? "sampler" : kind == Kind::drum ? "drum" : kind == Kind::pad ? "pad"
                 : kind == Kind::plugin ? "plugin" : "synth";
        }

        // La manopola di un effetto della catena: "fx<numero dell'effetto>:<parametro>"
        juce::RangedAudioParameter* effectParameter (EffectChain& effects, const juce::String& id)
        {
            if (! id.startsWith ("fx"))
                return nullptr;

            const auto* slot = effects.find (id.substring (2).upToFirstOccurrenceOf (":", false, false).getIntValue());

            if (slot == nullptr)
                return nullptr;

            const auto paramId = id.fromFirstOccurrenceOf (":", false, false);

            for (auto* parameter : slot->processor->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == paramId)
                    return ranged;

            return nullptr;
        }

        // Una manopola di un effetto, di un plugin o dello strumento: solo se la traccia usa proprio quello strumento
        juce::AudioProcessorParameter* knobParameter (const Target& target, const juce::String& id)
        {
            if (auto* effect = effectParameter (target.effects, id))
                return effect;

            if (id.startsWith ("pl"))
                return pluginParameter (target, id);

            if (target.track == nullptr)
                return nullptr;

            auto& track = *target.track;
            const auto prefix = id.upToFirstOccurrenceOf (":", false, false);

            if (track.isAudio || prefix != prefixOf (track.getInstrumentKind()))
                return nullptr;

            const auto paramId = id.fromFirstOccurrenceOf (":", false, false);

            if (auto* processor = instrumentFor (track, prefix))
                for (auto* parameter : processor->getParameters())
                    if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == paramId)
                        return ranged;

            return nullptr;
        }
    }

    Target of (AudioEngine& engine, AudioEngine::Track& track)
    {
        return { track.channel, track.effects, &track, true, engine.getNumReturns(), &track.plugins };
    }

    Target ofGroup (AudioEngine& engine, int group)
    {
        auto& bus = engine.getGroup (group);
        return { bus.channel, bus.effects, nullptr, true, engine.getNumReturns() };
    }

    Target ofReturn (AudioEngine& engine, int index)
    {
        auto& bus = engine.getReturn (index);
        return { bus.channel, bus.effects, nullptr, true, 0 };
    }

    Target ofMaster (AudioEngine& engine)
    {
        return { engine.master, engine.masterEffects, nullptr, false, 0, &engine.masterPlugins };
    }

    std::vector<Parameter> parametersOf (const Target& target)
    {
        std::vector<Parameter> parameters { { "volume", "Volume", "Mixer" } };

        if (target.hasPan)
            parameters.push_back ({ "pan", "Pan", "Mixer" });

        for (int r = 0; r < target.sends; ++r)
            parameters.push_back ({ "send" + AudioEngine::returnLetter (r), "Send " + AudioEngine::returnLetter (r), "Mixer" });

        if (target.track != nullptr && ! target.track->isAudio && target.track->getInstrumentKind() == AudioEngine::InstrumentKind::plugin)
        {
            addPluginParameters (parameters, target.track->pluginInstrument, "plugin", target.track->pluginInstrument.getName());
        }
        else if (target.track != nullptr && ! target.track->isAudio)
        {
            const auto prefix = prefixOf (target.track->getInstrumentKind());
            auto& processor = target.track->instrument();

            for (auto* parameter : processor.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->isAutomatable())
                    parameters.push_back ({ prefix + ":" + ranged->getParameterID(), ranged->getName (60), processor.getName() });
        }

        // I plugin della pagina Plugins (il suono passa prima lì), ognuno nel suo sottomenu
        if (target.plugins != nullptr)
            for (const auto& slot : target.plugins->getSlots())
                if (auto* host = dynamic_cast<PluginHost*> (slot->processor.get()))
                    addPluginParameters (parameters, *host, "pl" + juce::String (slot->id), host->getName() + " (plugin)");

        // Gli effetti, ognuno nel suo sottomenu
        for (const auto& slot : target.effects.getSlots())
            for (auto* parameter : slot->processor->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->isAutomatable())
                    parameters.push_back ({ "fx" + juce::String (slot->id) + ":" + ranged->getParameterID(), ranged->getName (60),
                                            Effects::nameOf (slot->type) + " (effect)" });

        return parameters;
    }

    juce::String nameOf (const Target& target, const juce::String& id)
    {
        if (id == "volume")
            return "Volume";

        if (id == "pan")
            return "Pan";

        if (const auto send = sendIndex (id); send >= 0)
            return "Send " + AudioEngine::returnLetter (send);

        if (auto* parameter = knobParameter (target, id))
            return parameter->getName (60);

        // Lo strumento o l'effetto non c'è più: il nome com'era scritto
        return id.fromFirstOccurrenceOf (":", false, false);
    }

    std::optional<float> read (const Target& target, const juce::String& id)
    {
        if (id == "volume")
            return volumeRange().convertTo0to1 (target.channel.getVolumeDb());

        if (id == "pan")
            return (target.channel.getPan() + 1.0f) * 0.5f;

        if (const auto send = sendIndex (id); send >= 0)
            return sendRange().convertTo0to1 (target.channel.getSendDb (send));

        if (auto* parameter = knobParameter (target, id))
            return parameter->getValue();

        return std::nullopt;
    }

    void apply (const Target& target, const juce::String& id, float value)
    {
        value = juce::jlimit (0.0f, 1.0f, value);

        if (id == "volume")
            target.channel.setVolumeDb (volumeRange().convertFrom0to1 (value));
        else if (id == "pan")
            target.channel.setPan (value * 2.0f - 1.0f);
        else if (const auto send = sendIndex (id); send >= 0)
            target.channel.setSendDb (send, sendRange().convertFrom0to1 (value));
        else if (auto* host = pluginHostOf (target, id))
            host->setParameterValue (id.fromFirstOccurrenceOf (":", false, false), value); // anche dal thread audio: non mentre lo si cambia
        else if (auto* parameter = knobParameter (target, id); parameter != nullptr && std::abs (parameter->getValue() - value) > 1.0e-5f)
            parameter->setValueNotifyingHost (value);
    }

    juce::String text (const Target& target, const juce::String& id, float value)
    {
        if (id == "volume" || sendIndex (id) >= 0)
        {
            const auto db = (id == "volume" ? volumeRange() : sendRange()).convertFrom0to1 (value);
            return db <= MixerChannel::minimumDb + 0.05f ? juce::String ("-inf") : juce::String (db, 1) + " dB";
        }

        if (id == "pan")
        {
            const auto amount = juce::roundToInt (std::abs (value * 2.0f - 1.0f) * 50.0f);
            return amount == 0 ? juce::String ("C") : juce::String (amount) + (value < 0.5f ? "L" : "R");
        }

        if (auto* parameter = knobParameter (target, id))
            return parameter->getText (value, 12) + (parameter->getLabel().isNotEmpty() ? " " + parameter->getLabel() : juce::String());

        return juce::String (juce::roundToInt (value * 100.0f)) + "%";
    }

    void applyAll (const Target& target, const AutomationList& lanes, double beat)
    {
        for (const auto& lane : lanes)
            if (! lane.writing)
                if (const auto value = lane.valueAt (beat))
                    apply (target, lane.parameter, *value);
    }

    // --- Le tracce: gli stessi, con il loro canale, i loro effetti e lo strumento ---
    namespace
    {
        Target ofTrack (AudioEngine::Track& track) { return { track.channel, track.effects, &track, true, 4, &track.plugins }; }
    }

    std::vector<Parameter> parametersOf (AudioEngine& engine, AudioEngine::Track& track) { return parametersOf (of (engine, track)); }
    juce::String nameOf (AudioEngine::Track& track, const juce::String& id)                 { return nameOf (ofTrack (track), id); }
    std::optional<float> read (AudioEngine::Track& track, const juce::String& id)           { return read (ofTrack (track), id); }
    void apply (AudioEngine::Track& track, const juce::String& id, float value)             { apply (ofTrack (track), id, value); }
    juce::String text (AudioEngine::Track& track, const juce::String& id, float value)      { return text (ofTrack (track), id, value); }

    float shifted (const juce::String& id, float value, int direction)
    {
        if (id == "volume" || sendIndex (id) >= 0)
        {
            const auto& range = id == "volume" ? volumeRange() : sendRange();
            return range.convertTo0to1 (juce::jlimit (range.start, range.end, range.convertFrom0to1 (value) + (float) direction));
        }

        return juce::jlimit (0.0f, 1.0f, value + (float) direction * (id == "pan" ? 0.05f : 0.02f));
    }

    void applyAll (AudioEngine::Track& track, const AutomationList& lanes, double beat) { applyAll (ofTrack (track), lanes, beat); }
}
