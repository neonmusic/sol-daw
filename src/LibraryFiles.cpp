#include "LibraryFiles.h"

namespace LibraryFiles
{

namespace
{
    bool isHidden (const juce::File& file)
    {
        return file.getFileName().startsWithChar ('.') || file.isHidden();
    }

    bool hasExtension (const juce::File& file, std::initializer_list<const char*> extensions)
    {
        for (auto* extension : extensions)
            if (file.hasFileExtension (extension))
                return true;

        return false;
    }

    void sortByName (juce::Array<juce::File>& files)
    {
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural (b.getFileName()) < 0;
        });
    }

    // Un plugin è una cartella (o un file) .vst3 / .lv2: non si guarda dentro
    void collectPlugins (const juce::File& folder, int depth, std::vector<Plugin>& found)
    {
        if (depth > 4)
            return;

        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories))
        {
            const auto file = entry.getFile();

            if (file.hasFileExtension ("vst3"))
                found.push_back ({ file.getFileNameWithoutExtension(), "VST3", file });
            else if (file.hasFileExtension ("lv2") && entry.isDirectory())
                found.push_back ({ file.getFileNameWithoutExtension(), "LV2", file });
            else if (entry.isDirectory() && ! isHidden (file))
                collectPlugins (file, depth + 1, found);
        }
    }
}

Kind kindOf (const juce::File& file)
{
    if (file.isDirectory())
        return Kind::folder;

    if (hasExtension (file, { "wav", "aif", "aiff", "flac", "mp3", "ogg" }))
        return Kind::audio;

    if (hasExtension (file, { "mid", "midi" }))
        return Kind::midi;

    if (file.hasFileExtension ("soldaw"))
        return Kind::song;

    return Kind::other;
}

bool isShown (const juce::File& file)
{
    return ! isHidden (file) && kindOf (file) != Kind::other;
}

juce::Array<juce::File> childrenOf (const juce::File& folder)
{
    juce::Array<juce::File> folders, files;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories))
    {
        const auto file = entry.getFile();

        if (isShown (file))
            (entry.isDirectory() ? folders : files).add (file);
    }

    sortByName (folders);
    sortByName (files);
    folders.addArray (files);
    return folders;
}

juce::Array<juce::File> songsIn (const juce::File& folder)
{
    juce::Array<juce::File> songs;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*.soldaw", juce::File::findFiles))
        if (! isHidden (entry.getFile()))
            songs.add (entry.getFile());

    std::sort (songs.begin(), songs.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });

    return songs;
}

juce::Array<juce::File> search (const juce::Array<juce::File>& folders, const juce::String& text,
                                int maxResults, const std::function<bool()>& shouldStop)
{
    juce::Array<juce::File> results;
    const auto wanted = text.trim();

    if (wanted.isEmpty())
        return results;

    for (const auto& folder : folders)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles,
                                                                juce::File::FollowSymlinks::noCycles))
        {
            if (shouldStop != nullptr && shouldStop())
                return results;

            const auto file = entry.getFile();
            const auto relativePath = file.getRelativePathFrom (folder);

            // Niente dentro le cartelle nascoste
            if (relativePath.startsWithChar ('.') || relativePath.contains ("/."))
                continue;

            if (isShown (file) && file.getFileName().containsIgnoreCase (wanted))
                results.add (file);

            if (results.size() >= maxResults)
                break;
        }

        if (results.size() >= maxResults)
            break;
    }

    sortByName (results);
    return results;
}

juce::Array<juce::File> standardPluginFolders()
{
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    return { home.getChildFile (".vst3"), juce::File ("/usr/lib/vst3"), juce::File ("/usr/local/lib/vst3"),
             home.getChildFile (".lv2"), juce::File ("/usr/lib/lv2"), juce::File ("/usr/local/lib/lv2") };
}

std::vector<Plugin> findPlugins (const juce::Array<juce::File>& folders)
{
    std::vector<Plugin> found;

    for (const auto& folder : folders)
        if (folder.isDirectory())
            collectPlugins (folder, 0, found);

    std::sort (found.begin(), found.end(), [] (const Plugin& a, const Plugin& b)
    {
        const auto byName = a.name.compareNatural (b.name);
        return byName != 0 ? byName < 0 : a.format < b.format;
    });

    found.erase (std::unique (found.begin(), found.end(), [] (const Plugin& a, const Plugin& b)
    {
        return a.name == b.name && a.format == b.format;
    }), found.end());

    return found;
}

}
