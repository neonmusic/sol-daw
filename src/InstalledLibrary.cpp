#include "InstalledLibrary.h"
#include "ProjectFile.h"

namespace InstalledLibrary
{
    juce::File folder()
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("library");
    }

    juce::File fileFor (const juce::String& savedPath)
    {
        if (savedPath.isEmpty())
            return {};

        const auto absolute = juce::File::isAbsolutePath (savedPath);

        if (absolute && juce::File (savedPath).existsAsFile())
            return juce::File (savedPath);

        // Il pezzo dopo "Sol DAW/" (anche con le barre di Windows)
        const auto unified = savedPath.replaceCharacter ('\\', '/');
        const auto marker = unified.lastIndexOf ("/Sol DAW/");

        if (marker >= 0)
        {
            const auto relative = unified.substring (marker + 9);

            for (const auto& root : { ProjectFile::defaultFolder(), folder() })
                if (const auto candidate = root.getChildFile (relative); candidate.existsAsFile())
                    return candidate;
        }

        return absolute ? juce::File (savedPath) : juce::File();
    }

    int copyPresets()
    {
        const auto source = folder().getChildFile ("Preset");

        if (! source.isDirectory())
            return 0;

        const auto target = ProjectFile::defaultFolder().getChildFile ("Preset");
        auto copied = 0;

        for (const auto& entry : juce::RangedDirectoryIterator (source, true, "*", juce::File::findFiles))
        {
            const auto destination = target.getChildFile (entry.getFile().getRelativePathFrom (source));

            if (! destination.exists() && destination.getParentDirectory().createDirectory() && entry.getFile().copyFileTo (destination))
                ++copied;
        }

        return copied;
    }
}
