#include "SynthPresets.h"
#include "FileDialogs.h"
#include "ProjectFile.h"

namespace SynthPresets
{

std::function<void()> onPresetsChanged;

namespace
{
    constexpr auto extension = ".solpreset";
    constexpr auto rootTag = "SolSynthPreset";
}

juce::File defaultFolder()
{
    return ProjectFile::defaultFolder().getChildFile ("Preset").getChildFile ("Sol Synth");
}

juce::File samplerFolder()
{
    return ProjectFile::defaultFolder().getChildFile ("Preset").getChildFile ("Sol Sampler");
}

juce::File drumFolder()
{
    return ProjectFile::defaultFolder().getChildFile ("Preset").getChildFile ("Sol Drum");
}

juce::Array<juce::File> list (const juce::File& folder)
{
    juce::Array<juce::File> presets;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, juce::String ("*") + extension, juce::File::findFiles))
        if (! entry.getFile().getFileName().startsWithChar ('.'))
            presets.add (entry.getFile());

    std::sort (presets.begin(), presets.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });

    return presets;
}

juce::Array<juce::File> collections (const juce::File& folder)
{
    juce::Array<juce::File> found;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
        if (! entry.getFile().getFileName().startsWithChar ('.') && ! list (entry.getFile()).isEmpty())
            found.add (entry.getFile());

    std::sort (found.begin(), found.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });

    return found;
}

juce::File fileFor (const juce::File& folder, const juce::String& name)
{
    auto legalName = juce::File::createLegalFileName (name.trim()).trimCharactersAtStart (".").substring (0, 100);
    return folder.getChildFile ((legalName.isNotEmpty() ? legalName : juce::String ("Preset")) + extension);
}

bool save (const juce::File& file, const juce::XmlElement& synthState)
{
    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;

    juce::XmlElement root (rootTag);
    root.setAttribute ("version", 1);
    root.addChildElement (new juce::XmlElement (synthState));

    juce::TemporaryFile temporary (file);
    return root.writeTo (temporary.getFile()) && temporary.overwriteTargetFileWithTemporary();
}

std::unique_ptr<juce::XmlElement> load (const juce::File& file)
{
    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName (rootTag))
        return nullptr;

    if (auto* state = xml->getFirstChildElement())
        return std::make_unique<juce::XmlElement> (*state);

    return nullptr;
}

bool apply (juce::AudioProcessorValueTreeState& parameters, const juce::XmlElement& synthState)
{
    if (! synthState.hasTagName (parameters.state.getType().toString()))
        return false;

    parameters.replaceState (juce::ValueTree::fromXml (synthState));
    return true;
}

namespace
{
    // Con un nome già usato chiede prima se sostituire il preset
    void saveNamed (juce::Component::SafePointer<juce::Component> parent, const juce::File& folder, const juce::String& name,
                    std::function<std::unique_ptr<juce::XmlElement>()> currentState, bool replaceExisting,
                    std::function<void (const juce::String&)> onSaved)
    {
        if (parent == nullptr)
            return;

        const auto file = fileFor (folder, name);

        if (file.existsAsFile() && ! replaceExisting)
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                              .withTitle ("Preset already exists")
                                              .withMessage ("There is already a preset \"" + file.getFileNameWithoutExtension() + "\". Do you want to replace it?")
                                              .withButton ("Replace", 1)
                                              .withButton ("Cancel", 0)
                                              .withAssociatedComponent (parent),
                                          [parent, folder, name, currentState, onSaved] (int result)
            {
                if (result == 1)
                    saveNamed (parent, folder, name, currentState, true, onSaved);
            });
            return;
        }

        const auto state = currentState();

        if (state == nullptr || ! save (file, *state))
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Preset not saved")
                                              .withMessage ("I can't write to " + file.getParentDirectory().getFullPathName())
                                              .withButton ("OK", 0)
                                              .withAssociatedComponent (parent),
                                          nullptr);
            return;
        }

        if (onSaved != nullptr)
            onSaved (file.getFileNameWithoutExtension());

        if (onPresetsChanged != nullptr)
            onPresetsChanged();
    }
}

void saveWithDialog (juce::Component& parent, const juce::File& folder,
                     std::function<std::unique_ptr<juce::XmlElement>()> currentState,
                     std::function<void (const juce::String& name)> onSaved)
{
    auto window = std::make_shared<std::unique_ptr<juce::AlertWindow>> (
        std::make_unique<juce::AlertWindow> ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, &parent));
    auto& nameWindow = **window;
    nameWindow.addTextEditor ("name", "New preset");
    nameWindow.addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    nameWindow.addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    FileDialogs::placeInside (nameWindow, &parent);

    nameWindow.enterModalState (true, juce::ModalCallbackFunction::create (
        [window, safeParent = juce::Component::SafePointer<juce::Component> (&parent), folder, currentState, onSaved] (int result)
    {
        const auto name = (*window)->getTextEditorContents ("name").trim();
        (*window)->setVisible (false);

        if (result == 1 && name.isNotEmpty())
            saveNamed (safeParent, folder, name, currentState, false, onSaved);

        // La finestra si libera al giro successivo, non dentro il suo stesso pulsante
        juce::MessageManager::callAsync ([window] { window->reset(); });
    }));
}

namespace
{
    void changed()
    {
        if (onPresetsChanged != nullptr)
            onPresetsChanged();
    }

    void warn (juce::Component* near, const juce::String& title, const juce::String& message)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle (title)
                                          .withMessage (message)
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (near),
                                      nullptr);
    }

    void askNewName (juce::Component::SafePointer<juce::Component> near, const juce::File& file,
                     std::function<void (const juce::String&, const juce::String&)> renamed)
    {
        auto window = std::make_shared<std::unique_ptr<juce::AlertWindow>> (
            std::make_unique<juce::AlertWindow> ("Rename preset", "The new name:", juce::MessageBoxIconType::NoIcon, near));
        auto& nameWindow = **window;
        nameWindow.addTextEditor ("name", file.getFileNameWithoutExtension());
        nameWindow.addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        nameWindow.addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        FileDialogs::placeInside (nameWindow, near);

        nameWindow.enterModalState (true, juce::ModalCallbackFunction::create ([window, near, file, renamed] (int result)
        {
            const auto name = (*window)->getTextEditorContents ("name").trim();
            (*window)->setVisible (false);
            juce::MessageManager::callAsync ([window] { window->reset(); });

            if (result != 1 || name.isEmpty() || near == nullptr)
                return;

            const auto oldName = file.getFileNameWithoutExtension();
            auto renamedFile = file;

            if (fileFor (file.getParentDirectory(), name) == file)
                return;

            if (! rename (renamedFile, name))
            {
                warn (near, "Preset not renamed", fileFor (file.getParentDirectory(), name).exists()
                                                       ? "There is already a preset \"" + fileFor (file.getParentDirectory(), name).getFileNameWithoutExtension() + "\"."
                                                       : "I can't rename \"" + oldName + "\".");
                return;
            }

            if (renamed != nullptr)
                renamed (oldName, renamedFile.getFileNameWithoutExtension());
        }));
    }

    void askToDelete (juce::Component::SafePointer<juce::Component> near, const juce::File& file)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Delete preset")
                                          .withMessage ("Move \"" + file.getFileNameWithoutExtension() + "\" to the trash?")
                                          .withButton ("Delete", 1)
                                          .withButton ("Cancel", 0)
                                          .withAssociatedComponent (near),
                                      [near, file] (int result)
        {
            if (result == 1 && ! remove (file) && near != nullptr)
                warn (near, "Preset not deleted", "I can't move \"" + file.getFileNameWithoutExtension() + "\" to the trash.");
        });
    }
}

bool rename (juce::File& preset, const juce::String& newName)
{
    const auto target = fileFor (preset.getParentDirectory(), newName);

    if (target == preset || target.exists() || ! preset.moveFileTo (target))
        return false;

    preset = target;
    changed();
    return true;
}

bool remove (const juce::File& preset)
{
    if (! preset.moveToTrash())
        return false;

    changed();
    return true;
}

void showLoadMenu (juce::Component& button, const juce::File& folder, const juce::String& currentName,
                   std::unique_ptr<juce::FileChooser>& chooser,
                   std::function<void (const juce::File&)> load,
                   std::function<void (const juce::String& oldName, const juce::String& newName)> renamed)
{
    juce::PopupMenu menu, manage;
    const auto safeButton = juce::Component::SafePointer<juce::Component> (&button);
    const auto presets = list (folder);

    menu.addSectionHeader ("Your sounds");

    for (const auto& preset : presets)
    {
        const auto name = preset.getFileNameWithoutExtension();
        menu.addItem (name, true, name == currentName, [safeButton, preset, load] { if (safeButton != nullptr) load (preset); });

        juce::PopupMenu ofPreset;
        ofPreset.addItem ("Rename...", [safeButton, preset, renamed] { if (safeButton != nullptr) askNewName (safeButton, preset, renamed); });
        ofPreset.addItem ("Delete...", [safeButton, preset] { if (safeButton != nullptr) askToDelete (safeButton, preset); });
        manage.addSubMenu (name, ofPreset);
    }

    if (presets.isEmpty())
        menu.addItem ("None yet: make one and press Save preset", false, false, nullptr);

    menu.addSeparator();
    menu.addItem ("Load a preset file...", [safeButton, folder, chooserPointer = &chooser, load]
    {
        if (safeButton == nullptr)
            return;

        // chooser vive nel pannello che possiede il pulsante: finché il pulsante c'è, c'è anche lui
        *chooserPointer = FileDialogs::make ("Load a preset", folder.isDirectory() ? folder : folder.getParentDirectory(),
                                             juce::String ("*") + extension, safeButton.getComponent());
        (*chooserPointer)->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                        [safeButton, load] (const juce::FileChooser& fileChooser)
        {
            if (safeButton != nullptr && fileChooser.getResult().existsAsFile())
                load (fileChooser.getResult());
        });
    });
    menu.addItem ("Open the presets folder", [folder]
    {
        folder.createDirectory();
        folder.startAsProcess();
    });

    if (! presets.isEmpty())
    {
        menu.addSeparator();
        menu.addSubMenu ("Rename or delete", manage);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button));
}

}
