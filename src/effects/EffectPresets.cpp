#include "EffectPresets.h"
#include "../ProjectFile.h"
#include "../SynthPresets.h"

namespace EffectPresets
{
    namespace
    {
        constexpr auto nameProperty = "presetName";

        void set (juce::RangedAudioParameter& parameter, float normalised)
        {
            parameter.beginChangeGesture();
            parameter.setValueNotifyingHost (normalised);
            parameter.endChangeGesture();
        }
    }

    juce::File folderFor (const juce::String& effectName)
    {
        return ProjectFile::defaultFolder().getChildFile ("Preset").getChildFile ("Effects").getChildFile (effectName);
    }

    void apply (juce::AudioProcessorValueTreeState& parameters, const Factory& preset, const juce::StringArray& keep)
    {
        for (auto* each : parameters.processor.getParameters())
        {
            auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (each);

            if (parameter == nullptr || keep.contains (parameter->getParameterID()))
                continue;

            auto normalised = parameter->getDefaultValue();

            for (const auto& [id, value] : preset.values)
                if (id == parameter->getParameterID())
                    normalised = parameter->convertTo0to1 (value);

            set (*parameter, normalised);
        }

        setCurrentName (parameters, preset.name);
    }

    bool apply (juce::AudioProcessorValueTreeState& parameters, const juce::XmlElement& savedState, const juce::StringArray& keep)
    {
        if (! savedState.hasTagName (parameters.state.getType().toString()))
            return false;

        for (auto* element : savedState.getChildWithTagNameIterator ("PARAM"))
            if (auto* parameter = parameters.getParameter (element->getStringAttribute ("id")); parameter != nullptr && ! keep.contains (element->getStringAttribute ("id")))
                set (*parameter, parameter->convertTo0to1 ((float) element->getDoubleAttribute ("value")));

        return true;
    }

    juce::String currentName (const juce::AudioProcessorValueTreeState& parameters)
    {
        return parameters.state.getProperty (nameProperty).toString();
    }

    void setCurrentName (juce::AudioProcessorValueTreeState& parameters, const juce::String& name)
    {
        parameters.state.setProperty (nameProperty, name, nullptr);
    }

    void showMenu (juce::Component& button, juce::AudioProcessorValueTreeState& parameters, const juce::String& effectName,
                   const std::vector<Factory>& factory, std::function<void()> changed, const juce::StringArray& keep)
    {
        const auto folder = folderFor (effectName);
        const auto current = currentName (parameters);
        juce::PopupMenu menu;
        menu.addSectionHeader ("Ready-made");

        for (const auto& preset : factory)
            menu.addItem (preset.name + (preset.description.isNotEmpty() ? "  -  " + preset.description : juce::String()), true,
                          preset.name == current, [&parameters, preset, changed, keep]
            {
                apply (parameters, preset, keep);

                if (changed != nullptr)
                    changed();
            });

        const auto mine = SynthPresets::list (folder);
        menu.addSeparator();
        menu.addSectionHeader ("My presets");

        if (mine.isEmpty())
            menu.addItem ("None yet: save one with \"Save preset...\"", false, false, [] {});

        for (const auto& file : mine)
        {
            const auto name = file.getFileNameWithoutExtension();
            menu.addItem (name, true, name == current, [&parameters, file, name, changed, keep]
            {
                if (const auto state = SynthPresets::load (file); state != nullptr && apply (parameters, *state, keep))
                {
                    setCurrentName (parameters, name);

                    if (changed != nullptr)
                        changed();
                }
            });
        }

        menu.addSeparator();
        menu.addItem ("Save preset...", [safeButton = juce::Component::SafePointer<juce::Component> (&button), &parameters, folder, changed]
        {
            if (safeButton == nullptr)
                return;

            SynthPresets::saveWithDialog (*safeButton, folder, [&parameters] { return parameters.copyState().createXml(); },
                                          [&parameters, changed] (const juce::String& name)
            {
                setCurrentName (parameters, name);

                if (changed != nullptr)
                    changed();
            });
        });
        menu.addItem ("Open the presets folder", [folder]
        {
            folder.createDirectory();
            folder.startAsProcess();
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button));
    }
}
