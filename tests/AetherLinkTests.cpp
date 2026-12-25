// Aether sul Master (Aether, fase 6): si trova da solo, va per ultimo dopo gli effetti del Master, spegne il Limiter
// di Sol e lo riaccende togliendolo, mostra i suoi preset, si salva col brano. Con il plugin vero, se c'è.

#include "../src/AetherLink.h"
#include "../src/PluginHost.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    // Aether mette i preset scelti dalla DAW dal suo thread della finestra: si aspetta un poco
    bool waitFor (const std::function<bool()>& condition)
    {
        for (int i = 0; i < 100 && ! condition(); ++i)
            juce::Thread::sleep (20);

        return condition();
    }
}

void runAetherLinkTests()
{
    std::cout << "\nAether sul Master\n";

    // Senza Aether nella catena il Master è come prima
    {
        AudioEngine engine;
        check (AetherLink::slotOf (engine) == nullptr && AetherLink::hostOf (engine) == nullptr, "un brano nuovo: niente Aether sul Master");
    }

    // Il file del brano tiene i plugin del Master a parte dagli effetti
    {
        ProjectData project;
        project.masterEffects.push_back ({ "limiter", 3, true, {} });
        project.masterPlugins.push_back ({ PluginHost::type, 4, false, {} });
        const auto xml = ProjectFile::toXml (project);
        const auto loaded = ProjectFile::fromXml (*xml);
        check (loaded.has_value() && loaded->masterEffects.size() == 1 && loaded->masterPlugins.size() == 1
                   && loaded->masterPlugins[0].id == 4 && ! loaded->masterPlugins[0].on && loaded->masterEffects[0].type == "limiter",
               "il Master nel file: <Effect> e <Plugin> separati, con il Bypass");
    }

    const auto description = AetherLink::findPlugin();

    if (! description.has_value())
    {
        std::cout << "  (Aether non installato: prove con il plugin vero saltate)\n";
        return;
    }

    check (AetherLink::isAether (*description) && description->pluginFormatName == "VST3", "Aether si trova da solo (VST3, di Neon)");

    const auto app = AetherLink::findApp();
    check (app.existsAsFile(), "anche l'app Aether si trova (per \"Master in the Aether app\"): " + app.getFullPathName());

    AudioEngine engine;
    engine.prepareToPlay (512, 48000.0);
    auto* limiter = engine.masterEffects.add ("limiter");
    juce::String why;
    const auto added = AetherLink::addToMaster (engine, why);
    auto* host = AetherLink::hostOf (engine);
    check (added && host != nullptr && ! host->isMissing() && limiter != nullptr && ! limiter->on.load(),
           "Master with Aether: entra fra i plugin del Master e il Limiter di Sol si spegne " + why);

    if (host == nullptr || host->getPlugin() == nullptr)
        return;

    AetherLink::addToMaster (engine, why);
    check (engine.masterPlugins.getSlots().size() == 1, "chiesto due volte, Aether c'è una volta sola");

    auto* plugin = host->getPlugin();
    check (plugin->getNumPrograms() > 200 && plugin->getProgramName (0) == "Own settings"
               && plugin->getProgramName (1).contains (juce::String::fromUTF8 (" \xc2\xb7 ")),
           "i preset di Aether si vedono da Sol DAW: " + juce::String (plugin->getNumPrograms() - 1) + ", per stile (\""
               + plugin->getProgramName (1) + "\")");

    plugin->setCurrentProgram (5);
    check (waitFor ([&] { return AetherLink::presetOf (*host) == plugin->getProgramName (5); }),
           "scelto da Sol DAW, il preset suona in Aether e il riquadro lo dice: \"" + AetherLink::presetOf (*host) + "\"");

    auto hasAssistantSwitch = false;

    for (auto* parameter : plugin->getParameters())
        hasAssistantSwitch = hasAssistantSwitch || (parameter->getName (60) == "Open Assistant" && ! parameter->isAutomatable());

    check (hasAssistantSwitch, "\"Ask the Assistant\": l'interruttore nascosto c'è, e non finisce fra le automazioni");

    // Il ritardo di Aether entra nella compensazione del Master; il suono passa e non scoppia
    engine.measureLatency();
    check (engine.getLatencySamples() >= plugin->getLatencySamples() && plugin->getLatencySamples() > 0,
           "il ritardo di Aether (" + juce::String (plugin->getLatencySamples()) + " campioni) è compensato");

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    auto loudest = 0.0f;

    for (int block = 0; block < 200; ++block)
    {
        for (int i = 0; i < 512; ++i)
            for (int c = 0; c < 2; ++c)
                buffer.setSample (c, i, 0.3f * std::sin ((float) (block * 512 + i) * 0.03f));

        engine.masterPlugins.process (buffer, midi);
        loudest = std::max (loudest, buffer.getMagnitude (0, 512));
    }

    check (loudest > 0.05f && loudest < 1.2f, "il suono passa per Aether (punta " + juce::String (loudest, 2) + ")");

    // Nel brano: si salva e si riapre con lo stesso preset
    const auto project = engine.captureProject();
    check (project.masterPlugins.size() == 1 && project.masterPlugins[0].type == PluginHost::type, "il brano salva Aether sul Master");

    {
        AudioEngine reopened;
        reopened.prepareToPlay (512, 48000.0);
        auto copy = ProjectFile::fromXml (*ProjectFile::toXml (project));
        reopened.applyProject (std::move (*copy));
        auto* again = AetherLink::hostOf (reopened);
        check (again != nullptr && ! again->isMissing()
                   && waitFor ([&] { return AetherLink::presetOf (*again) == plugin->getProgramName (5); }),
               "riaperto il brano, Aether è ancora sul Master con il suo preset");
        reopened.releaseResources();
    }

    AetherLink::removeFromMaster (engine);
    check (AetherLink::slotOf (engine) == nullptr && limiter->on.load(), "Remove Aether: via dal Master, e il Limiter di Sol si riaccende");
    engine.releaseResources();
}
