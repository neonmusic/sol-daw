#include "RecentProjects.h"

namespace RecentProjects
{
    juce::String add (const juce::String& saved, const juce::File& file)
    {
        auto paths = juce::StringArray::fromLines (saved);
        paths.removeEmptyStrings();
        paths.removeString (file.getFullPathName());
        paths.insert (0, file.getFullPathName());
        paths.removeRange (maxProjects, paths.size());
        return paths.joinIntoString ("\n");
    }

    juce::Array<juce::File> existing (const juce::String& saved)
    {
        juce::Array<juce::File> files;

        for (const auto& path : juce::StringArray::fromLines (saved))
            if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
                files.add (juce::File (path));

        return files;
    }
}
