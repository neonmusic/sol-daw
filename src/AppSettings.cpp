#include "AppSettings.h"
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace AppSettings
{
    namespace
    {
        constexpr auto songsFolderKey = "songsFolder";
        constexpr auto autosaveMinutesKey = "autosaveMinutes";
        constexpr auto openLastProjectKey = "openLastProjectAtStart"; // nuovo nome: prima era acceso per tutti (Franco: "meglio trovare tutto vuoto e pulito")
        constexpr auto showIntroKey = "showIntro";
        constexpr auto introSoundKey = "introSound";
        constexpr auto introVoiceKey = "introVoice";
    }

    General readGeneral (juce::PropertiesFile& settings)
    {
        General general;
        const auto folder = settings.getValue (songsFolderKey);

        if (juce::File::isAbsolutePath (folder))
            general.songsFolder = juce::File (folder);

        const auto minutes = settings.getIntValue (autosaveMinutesKey, 1);

        if (std::find (std::begin (autosaveChoices), std::end (autosaveChoices), minutes) != std::end (autosaveChoices))
            general.autosaveMinutes = minutes;

        general.openLastProject = settings.getBoolValue (openLastProjectKey, false);
        general.showIntro = settings.getBoolValue (showIntroKey, true);
        general.introSound = settings.getBoolValue (introSoundKey, true);
        general.introVoice = settings.getBoolValue (introVoiceKey, true);
        return general;
    }

    void writeGeneral (juce::PropertiesFile& settings, const General& general)
    {
        if (general.songsFolder == juce::File())
            settings.removeValue (songsFolderKey);
        else
            settings.setValue (songsFolderKey, general.songsFolder.getFullPathName());

        settings.setValue (autosaveMinutesKey, general.autosaveMinutes);
        settings.setValue (openLastProjectKey, general.openLastProject);
        settings.setValue (showIntroKey, general.showIntro);
        settings.setValue (introSoundKey, general.introSound);
        settings.setValue (introVoiceKey, general.introVoice);
        settings.saveIfNeeded();
    }

    double bufferMilliseconds (int bufferSize, double sampleRate)
    {
        return sampleRate > 0.0 ? bufferSize * 1000.0 / sampleRate : 0.0;
    }

    juce::String describeBuffer (int bufferSize, double sampleRate)
    {
        return juce::String (bufferSize) + " samples " + juce::String::fromUTF8 ("\xc2\xb7") + " latency "
               + juce::String (bufferMilliseconds (bufferSize, sampleRate), 1) + " ms";
    }

    juce::String savedOutputName (const juce::XmlElement* savedState)
    {
        return savedState != nullptr ? savedState->getStringAttribute ("audioOutputDeviceName") : juce::String();
    }

    bool savedDeviceMissing (const juce::XmlElement* savedState, const juce::String& currentOutputName)
    {
        const auto saved = savedOutputName (savedState);
        return saved.isNotEmpty() && saved != currentOutputName;
    }

    std::unique_ptr<juce::XmlElement> keepSavedDevice (const juce::XmlElement& current, const juce::XmlElement* savedState)
    {
        auto result = std::make_unique<juce::XmlElement> (current);

        if (savedState == nullptr)
            return result;

        for (const auto* name : { "deviceType", "audioOutputDeviceName", "audioInputDeviceName", "audioDeviceRate",
                                  "audioDeviceBufferSize", "audioDeviceInChans", "audioDeviceOutChans" })
        {
            if (savedState->hasAttribute (name))
                result->setAttribute (name, savedState->getStringAttribute (name));
            else
                result->removeAttribute (name);
        }

        return result;
    }

    juce::File keyFile()
    {
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".config/SolDaw/anthropic.key");
    }

    juce::String readKey (const juce::File& file)
    {
        return file.existsAsFile() ? file.loadFileAsString().trim() : juce::String();
    }

    bool writeKey (const juce::File& file, const juce::String& key)
    {
        const auto trimmed = key.trim();

        if (trimmed.isEmpty())
            return ! file.exists() || file.deleteFile();

        // Prima il file vuoto con i permessi giusti, poi la chiave dentro lo stesso file: nessuno la vede nemmeno
        // per un attimo (replaceWithText no: crea un file nuovo, con i permessi normali)
        if (! file.getParentDirectory().createDirectory() || (! file.existsAsFile() && ! file.create()))
            return false;

       #if ! JUCE_WINDOWS
        if (::chmod (file.getFullPathName().toRawUTF8(), S_IRUSR | S_IWUSR) != 0)
            return false;
       #endif // su Windows la cartella dei dati dell'utente è già solo sua

        juce::FileOutputStream out (file);

        if (! out.openedOk() || ! out.setPosition (0) || out.truncate().failed())
            return false;

        out.writeText (trimmed + "\n", false, false, nullptr);
        out.flush();
        return out.getStatus().wasOk();
    }

    juce::String maskKey (const juce::String& key)
    {
        const auto trimmed = key.trim();

        if (trimmed.length() <= 8)
            return juce::String::repeatedString (juce::String::fromUTF8 ("\xe2\x80\xa2"), trimmed.length());

        return trimmed.substring (0, 7) + juce::String::repeatedString (juce::String::fromUTF8 ("\xe2\x80\xa2"), 12)
               + trimmed.getLastCharacters (4);
    }

    juce::String describeKeyCheck (int status)
    {
        switch (status)
        {
            case 200: return "It works";
            case 0:   return "No answer: check the internet connection";
            case 401: return "Invalid key: check that you copied all of it";
            case 403: return "This key doesn't have permission to use Claude";
            case 429: return "Too many requests: try again in a minute";
            case 529: return "Anthropic is overloaded right now: try again shortly";
            default:  break;
        }

        return status >= 500 ? "Anthropic has a problem (error " + juce::String (status) + "): try again shortly"
                             : "Unexpected answer (error " + juce::String (status) + ")";
    }

    namespace
    {
        constexpr auto spendMonthKey = "solSpendMonth";
        constexpr auto spendMonthIdKey = "solSpendMonthId";
        constexpr auto spendTotalKey = "solSpendTotal";

        juce::String thisMonth()
        {
            return juce::Time::getCurrentTime().formatted ("%Y-%m");
        }
    }

    void addSolSpend (juce::PropertySet& settings, double dollars, juce::String month)
    {
        if (month.isEmpty())
            month = thisMonth();

        settings.setValue (spendMonthKey, solSpendThisMonth (settings, month) + dollars);
        settings.setValue (spendMonthIdKey, month);
        settings.setValue (spendTotalKey, solSpendTotal (settings) + dollars);
    }

    double solSpendThisMonth (const juce::PropertySet& settings, juce::String month)
    {
        if (month.isEmpty())
            month = thisMonth();

        // Le prime spese (prima che si segnasse il mese) contano per il mese in cui si leggono
        const auto saved = settings.getValue (spendMonthIdKey);
        return saved.isEmpty() || saved == month ? settings.getDoubleValue (spendMonthKey) : 0.0;
    }

    double solSpendTotal (const juce::PropertySet& settings)
    {
        return settings.getDoubleValue (spendTotalKey);
    }

    juce::String describeSpend (double dollars)
    {
        if (dollars < 1.0)
            return juce::String (dollars * 100.0, 1) + " cent";

        return "$ " + juce::String (dollars, 2);
    }
}
