#include "SynthLibrary.h"
#include "../SynthPresets.h"
#include "../LibraryPanel.h"

namespace SynthLibrary
{
    namespace
    {
        juce::File factoryFavouritesFile() { return SynthPresets::defaultFolder().getChildFile (".factory favourites"); }

        void changed()
        {
            if (SynthPresets::onPresetsChanged != nullptr)
                SynthPresets::onPresetsChanged();
        }
    }

    juce::Array<juce::File> mine()
    {
        return SynthPresets::list (SynthPresets::defaultFolder());
    }

    bool isFavourite (const juce::File& file)
    {
        const auto xml = juce::parseXML (file);
        return xml != nullptr && xml->getBoolAttribute ("favourite");
    }

    bool setFavourite (const juce::File& file, bool favourite)
    {
        auto xml = juce::parseXML (file);

        if (xml == nullptr)
            return false;

        if (favourite)
            xml->setAttribute ("favourite", true);
        else
            xml->removeAttribute ("favourite");

        juce::TemporaryFile temporary (file);
        return xml->writeTo (temporary.getFile()) && temporary.overwriteTargetFileWithTemporary();
    }

    bool isFavourite (const juce::String& factoryName)
    {
        juce::StringArray names;
        names.addLines (factoryFavouritesFile().loadFileAsString());
        return names.contains (factoryName);
    }

    bool setFavourite (const juce::String& factoryName, bool favourite)
    {
        const auto file = factoryFavouritesFile();
        juce::StringArray names;
        names.addLines (file.loadFileAsString());
        names.removeEmptyStrings();
        names.removeString (factoryName);

        if (favourite)
            names.add (factoryName);

        return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText (names.joinIntoString ("\n"));
    }

    bool rename (juce::File& file, const juce::String& newName)
    {
        return SynthPresets::rename (file, newName);
    }

    juce::File duplicate (const juce::File& file)
    {
        auto target = SynthPresets::fileFor (file.getParentDirectory(), file.getFileNameWithoutExtension() + " 2");

        for (int i = 3; target.exists(); ++i)
            target = SynthPresets::fileFor (file.getParentDirectory(), file.getFileNameWithoutExtension() + " " + juce::String (i));

        if (! file.copyFileTo (target))
            return {};

        changed();
        return target;
    }

    bool remove (const juce::File& file)
    {
        return SynthPresets::remove (file);
    }

    bool loadMine (SolSynthProcessor& synth, const juce::File& file)
    {
        const auto state = SynthPresets::load (file);

        if (state == nullptr || ! synth.setStateXml (*state))
            return false;

        synth.parameters.state.setProperty ("presetName", file.getFileNameWithoutExtension(), nullptr);
        return true;
    }

    const SynthDesign::Preset* factoryPreset (const juce::String& name)
    {
        for (const auto& preset : SynthDesign::factory())
            if (preset.name == name)
                return &preset;

        return nullptr;
    }

    juce::var dragDescription (const juce::String& factoryName)
    {
        return LibraryPanel::Drag::describeSound (factoryName);
    }
}
