#include "AetherLink.h"
#include "PluginHost.h"
#include "PluginLibrary.h"
#include "PluginWindow.h"

namespace AetherLink
{
namespace
{
    // I Limiter di Sol che Aether ha spento sul Master (si riaccendono togliendolo)
    std::vector<int>& limitersTurnedOff()
    {
        static std::vector<int> ids;
        return ids;
    }

    juce::File firstExisting (const juce::Array<juce::File>& candidates)
    {
        for (const auto& file : candidates)
            if (file.existsAsFile())
                return file;

        return {};
    }
}

bool isAether (const juce::PluginDescription& description)
{
    return description.name == "Aether" && description.manufacturerName == "Neon";
}

std::optional<juce::PluginDescription> findPlugin()
{
    juce::SharedResourcePointer<PluginLibrary> library;

    for (const auto& description : library->known().getTypes())
        if (isAether (description) && description.pluginFormatName == "VST3")
            return description;

    // Appena installato la lista dei plugin non lo conosce ancora: si guarda nelle cartelle solite dei VST3. È un
    // plugin nostro, si può esaminare qui senza il processo a parte
    for (auto* format : library->formats().getFormats())
    {
        if (format->getName() != "VST3")
            continue;

        const auto path = format->getDefaultLocationsToSearch();

        for (int i = 0; i < path.getNumPaths(); ++i)
        {
            const auto bundle = path[i].getChildFile ("Aether.vst3");

            if (! bundle.exists())
                continue;

            juce::OwnedArray<juce::PluginDescription> found;
            format->findAllTypesForFile (found, bundle.getFullPathName());

            for (const auto* description : found)
            {
                if (isAether (*description))
                {
                    library->known().addType (*description);
                    library->save();
                    return *description;
                }
            }
        }
    }

    return std::nullopt;
}

juce::File findApp()
{
    juce::Array<juce::File> candidates;

   #if JUCE_WINDOWS
    candidates.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Aether").getChildFile ("Aether.exe"));
    const juce::StringArray names { "Aether.exe" };
    const auto separator = ";";
   #else
    for (const auto* path : { "/usr/bin/aether", "/usr/local/bin/aether", "/opt/aether/Aether", "/opt/aether/aether" })
        candidates.add (juce::File (path));

    const juce::StringArray names { "aether", "Aether" };
    const auto separator = ":";
   #endif

    for (const auto& folder : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), separator, {}))
        if (juce::File::isAbsolutePath (folder))
            for (const auto& name : names)
                candidates.add (juce::File (folder).getChildFile (name));

    // Costruita dai sorgenti: l'app sta accanto al plugin (Aether_artefacts/Release/VST3 e .../Standalone)
    if (const auto plugin = findPlugin(); plugin.has_value() && juce::File::isAbsolutePath (plugin->fileOrIdentifier))
    {
        const auto bundle = juce::File (plugin->fileOrIdentifier).getLinkedTarget();

        for (const auto& name : names)
            candidates.add (bundle.getParentDirectory().getSiblingFile ("Standalone").getChildFile (name));
    }

    return firstExisting (candidates);
}

std::shared_ptr<EffectChain::Slot> slotOf (AudioEngine& engine)
{
    for (const auto& slot : engine.masterPlugins.getSlots())
        if (const auto* host = dynamic_cast<PluginHost*> (slot->processor.get()); host != nullptr && isAether (host->getDescription()))
            return slot;

    return nullptr;
}

PluginHost* hostOf (AudioEngine& engine)
{
    const auto slot = slotOf (engine);
    return slot != nullptr ? dynamic_cast<PluginHost*> (slot->processor.get()) : nullptr;
}

bool addToMaster (AudioEngine& engine, juce::String& why)
{
    why = {};

    if (slotOf (engine) != nullptr)
        return true;

    const auto description = findPlugin();

    if (! description.has_value())
        return false;

    auto* slot = engine.masterPlugins.add (PluginHost::type);
    auto* host = slot != nullptr ? dynamic_cast<PluginHost*> (slot->processor.get()) : nullptr;

    if (host == nullptr || ! host->load (*description, why))
    {
        if (slot != nullptr)
            engine.masterPlugins.remove (slot->id);

        if (why.isEmpty())
            why = "Aether could not be loaded.";

        return false;
    }

    // Il Maximizer di Aether fa già il lavoro del Limiter: quello di Sol si spegne (non si toglie)
    limitersTurnedOff().clear();

    for (const auto& effect : engine.masterEffects.getSlots())
    {
        if (effect->type == "limiter" && effect->on.load())
        {
            effect->on.store (false);
            limitersTurnedOff().push_back (effect->id);
        }
    }

    return true;
}

void removeFromMaster (AudioEngine& engine)
{
    const auto slot = slotOf (engine);

    if (slot == nullptr)
        return;

    if (auto* host = dynamic_cast<PluginHost*> (slot->processor.get()))
        PluginWindow::closeFor (*host);

    engine.masterPlugins.remove (slot->id);

    for (const auto id : limitersTurnedOff())
        if (auto* effect = engine.masterEffects.find (id))
            effect->on.store (true);

    limitersTurnedOff().clear();
}

void open (AudioEngine& engine)
{
    if (const auto slot = slotOf (engine))
        PluginWindow::show (slot, "Master");
}

void askAssistant (AudioEngine& engine)
{
    auto* host = hostOf (engine);
    auto* plugin = host != nullptr ? host->getPlugin() : nullptr;

    if (plugin == nullptr)
        return;

    open (engine);

    // L'interruttore nascosto di Aether: la sua finestra lo vede, lo spegne e mostra l'Assistant
    for (auto* parameter : plugin->getParameters())
        if (parameter->getName (60) == "Open Assistant")
            parameter->setValueNotifyingHost (1.0f);
}

juce::String presetOf (PluginHost& host)
{
    auto* plugin = host.getPlugin();

    if (plugin == nullptr)
        return {};

    const auto current = plugin->getCurrentProgram();
    return current > 0 ? plugin->getProgramName (current) : juce::String();
}

void addMasterItems (juce::PopupMenu& menu, AudioEngine& engine, juce::Component* near)
{
    const auto safeNear = juce::Component::SafePointer<juce::Component> (near);
    const auto slot = slotOf (engine);

    if (slot == nullptr)
    {
        menu.addItem (juce::String::fromUTF8 ("\xe2\x9c\xa6 Master with Aether"), [&engine, safeNear]
        {
            juce::String why;

            if (addToMaster (engine, why))
                open (engine);
            else if (why.isEmpty())
                showNotInstalled (safeNear.getComponent());
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Aether", why);
        });
        return;
    }

    auto* host = dynamic_cast<PluginHost*> (slot->processor.get());
    auto* plugin = host != nullptr ? host->getPlugin() : nullptr;

    if (plugin == nullptr)
    {
        menu.addItem ("Aether is missing on this computer: get it from the website", [safeNear] { showNotInstalled (safeNear.getComponent()); });
        menu.addItem ("Remove Aether", [&engine] { removeFromMaster (engine); });
        return;
    }

    menu.addItem ("Open Aether", [&engine] { open (engine); });
    menu.addItem (slot->on.load() ? juce::String ("Bypass Aether (the sound passes through unchanged)") : juce::String ("Turn Aether on"),
                  [slot] { slot->on.store (! slot->on.load()); });

    // I preset di Aether, per stile ("Synthwave · Neon Nights": lo stile è il sottomenu)
    std::vector<std::pair<juce::String, juce::PopupMenu>> styles;
    const auto current = plugin->getCurrentProgram();
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");

    for (int i = 1; i < plugin->getNumPrograms(); ++i)
    {
        const auto name = plugin->getProgramName (i);
        const auto style = name.upToFirstOccurrenceOf (dot, false, false);
        auto found = std::find_if (styles.begin(), styles.end(), [&style] (const auto& entry) { return entry.first == style; });

        if (found == styles.end())
        {
            styles.emplace_back (style, juce::PopupMenu());
            found = styles.end() - 1;
        }

        found->second.addItem (name.fromFirstOccurrenceOf (dot, false, false), true, i == current, [slot, i]
        {
            if (auto* h = dynamic_cast<PluginHost*> (slot->processor.get()); h != nullptr && h->getPlugin() != nullptr)
                h->getPlugin()->setCurrentProgram (i);
        });
    }

    juce::PopupMenu presets;

    for (auto& [style, list] : styles)
        presets.addSubMenu (style, list);

    menu.addSubMenu ("Aether preset", presets, ! styles.empty());
    menu.addItem (juce::String::fromUTF8 ("\xe2\x9c\xa6 Ask the Assistant"), [&engine] { askAssistant (engine); });
    menu.addItem ("Remove Aether", [&engine] { removeFromMaster (engine); });
}

void showNotInstalled (juce::Component* near)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::InfoIcon)
                                      .withTitle ("Aether is not installed")
                                      .withMessage ("Aether is the free mastering app by Neon, made to work with Sol DAW. "
                                                    "Get it from the website, install it, then come back here.")
                                      .withButton ("Open the website", 1)
                                      .withButton ("Not now", 0)
                                      .withAssociatedComponent (near),
                                  [] (int result)
                                  {
                                      if (result == 1)
                                          juce::URL (website).launchInDefaultBrowser();
                                  });
}
}
