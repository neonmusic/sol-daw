#include "Effects.h"
#include "AmpProcessor.h"
#include "AutoFilterProcessor.h"
#include "AutopanProcessor.h"
#include "ChannelEqProcessor.h"
#include "ChorusProcessor.h"
#include "CompressorProcessor.h"
#include "DelayProcessor.h"
#include "DrillProcessor.h"
#include "DrumBusProcessor.h"
#include "EqProcessor.h"
#include "FlangerProcessor.h"
#include "GateProcessor.h"
#include "LimiterProcessor.h"
#include "LofiProcessor.h"
#include "MorphProcessor.h"
#include "PhaserProcessor.h"
#include "PitchProcessor.h"
#include "ResonatorProcessor.h"
#include "ReverbProcessor.h"
#include "SaturationProcessor.h"
#include "TremoloProcessor.h"
#include "UtilityProcessor.h"
#include "VocoderProcessor.h"
#include "../PluginHost.h"

namespace Effects
{
    const std::vector<Kind>& all()
    {
        // Per famiglia, come nel menu "+ effect"
        static const std::vector<Kind> kinds {
            { "eq", "EQ", "EQ", "EQ & Filter" }, { "channelEq", "Channel EQ", "Ch EQ", "EQ & Filter" }, { "autoFilter", "Auto Filter", "AFlt", "EQ & Filter" },
            { "compressor", "Compressor", "Comp", "Dynamics" }, { "limiter", "Limiter", "Lim", "Dynamics" }, { "gate", "Gate", "Gate", "Dynamics" },
            { "drumBus", "Drum Bus", "DBus", "Dynamics" },
            { "saturation", "Saturation", "Sat", "Distortion & Amp" }, { "amp", "Amp", "Amp", "Distortion & Amp" }, { "lofi", "Lo-fi", "LoFi", "Distortion & Amp" },
            { "chorus", "Chorus", "Chor", "Modulation" }, { "phaser", "Phaser", "Phsr", "Modulation" }, { "flanger", "Flanger", "Flng", "Modulation" },
            { "autopan", "Autopan", "Pan", "Modulation" }, { "tremolo", "Tremolo", "Trem", "Modulation" },
            { "reverb", "Reverb", "Verb", "Reverb & Delay" }, { "delay", "Delay", "Dly", "Reverb & Delay" },
            { "pitch", "Pitch", "Ptch", "Pitch & Voice" }, { "vocoder", "Vocoder", "Voc", "Pitch & Voice" }, { "resonator", "Resonator", "Reso", "Pitch & Voice" },
            { "drill", "Drill", "Drll", "Rhythm & Glitch" },
            { "morph", "Morph", "Mrph", "Transform" },
            { "utility", "Utility", "Util", "Utility" } };
        return kinds;
    }

    juce::StringArray categories()
    {
        juce::StringArray names;

        for (const auto& kind : all())
            names.addIfNotAlreadyThere (kind.category);

        return names;
    }

    std::unique_ptr<juce::AudioProcessor> create (const juce::String& type)
    {
        if (type == "autoFilter")
            return std::make_unique<AutoFilterProcessor>();

        if (type == "autopan")
            return std::make_unique<AutopanProcessor>();

        if (type == "channelEq")
            return std::make_unique<ChannelEqProcessor>();

        if (type == "chorus")
            return std::make_unique<ChorusProcessor>();

        if (type == "compressor")
            return std::make_unique<CompressorProcessor>();

        if (type == "delay")
            return std::make_unique<DelayProcessor>();

        if (type == "drill")
            return std::make_unique<DrillProcessor>();

        if (type == "drumBus")
            return std::make_unique<DrumBusProcessor>();

        if (type == "eq")
            return std::make_unique<EqProcessor>();

        if (type == "flanger")
            return std::make_unique<FlangerProcessor>();

        if (type == "gate")
            return std::make_unique<GateProcessor>();

        if (type == "limiter")
            return std::make_unique<LimiterProcessor>();

        if (type == "lofi")
            return std::make_unique<LofiProcessor>();

        if (type == "phaser")
            return std::make_unique<PhaserProcessor>();

        if (type == "pitch")
            return std::make_unique<PitchProcessor>();

        if (type == "reverb")
            return std::make_unique<ReverbProcessor>();

        if (type == "saturation")
            return std::make_unique<SaturationProcessor>();

        if (type == "tremolo")
            return std::make_unique<TremoloProcessor>();

        if (type == "utility")
            return std::make_unique<UtilityProcessor>();

        if (type == "vocoder")
            return std::make_unique<VocoderProcessor>();

        if (type == "resonator")
            return std::make_unique<ResonatorProcessor>();

        if (type == "amp")
            return std::make_unique<AmpProcessor>();

        if (type == "morph")
            return std::make_unique<MorphProcessor>();

        // Un plugin degli altri: vuoto, poi PluginHost::load o setStateInformation gli mette dentro quello vero
        if (type == PluginHost::type)
            return std::make_unique<PluginHost>();

        return nullptr;
    }

    juce::String nameOf (const juce::String& type)
    {
        for (const auto& kind : all())
            if (kind.type == type)
                return kind.name;

        return type;
    }

    juce::String shortNameOf (const juce::String& type)
    {
        for (const auto& kind : all())
            if (kind.type == type)
                return kind.shortName;

        return type;
    }
}
