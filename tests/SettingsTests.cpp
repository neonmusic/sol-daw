// Test delle Impostazioni: il ritardo del buffer, la chiave Anthropic (file leggibile solo dall'utente, senza spazi,
// cancellata se vuota, coperta da pallini), le risposte alla prova della chiave, la scheda di ripiego quando quella
// scelta manca, le impostazioni generali (lettura, scrittura, valori sbagliati) e la cartella dei brani.
// I file vanno in una cartella temporanea, cancellata alla fine.

#include <sys/stat.h>
#include "../src/AppSettings.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

void runSettingsTests()
{
    std::cout << "Impostazioni: audio\n";
    {
        check (std::abs (AppSettings::bufferMilliseconds (256, 48000.0) - 5.333) < 0.01
                   && AppSettings::describeBuffer (256, 48000.0) == juce::String::fromUTF8 ("256 samples \xc2\xb7 latency 5.3 ms"),
               "256 campioni a 48 kHz: 5,3 ms di ritardo");
        check (juce::exactlyEqual (AppSettings::bufferMilliseconds (512, 0.0), 0.0), "senza frequenza il ritardo non si calcola (niente divisione per zero)");

        juce::XmlElement saved ("DEVICESETUP");
        saved.setAttribute ("deviceType", "ALSA");
        saved.setAttribute ("audioOutputDeviceName", "UMC404HD 192k");
        saved.setAttribute ("audioDeviceBufferSize", 128);

        check (AppSettings::savedDeviceMissing (&saved, "Default ALSA Output")
                   && ! AppSettings::savedDeviceMissing (&saved, "UMC404HD 192k")
                   && ! AppSettings::savedDeviceMissing (nullptr, "Default ALSA Output"),
               "si accorge quando la scheda scelta (la UMC) non c'è e se ne usa un'altra");

        juce::XmlElement current ("DEVICESETUP");
        current.setAttribute ("deviceType", "ALSA");
        current.setAttribute ("audioOutputDeviceName", "Default ALSA Output");
        current.setAttribute ("audioDeviceBufferSize", 512);
        current.createNewChildElement ("MIDIINPUT")->setAttribute ("identifier", "V25");

        const auto kept = AppSettings::keepSavedDevice (current, &saved);
        check (kept->getStringAttribute ("audioOutputDeviceName") == "UMC404HD 192k" && kept->getIntAttribute ("audioDeviceBufferSize") == 128
                   && kept->getChildByName ("MIDIINPUT") != nullptr,
               "con la scheda di ripiego si salva la tastiera nuova ma resta la UMC (ricollegata, torna lei)");
    }

    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("SolDawImpostazioni", "", false);
    folder.createDirectory();

    std::cout << "Impostazioni: chiave Anthropic\n";
    {
        const auto keyFile = folder.getChildFile ("config/anthropic.key");
        check (AppSettings::readKey (keyFile).isEmpty(), "senza file non c'è chiave");

        check (AppSettings::writeKey (keyFile, "  sk-ant-prova-1234567890abcd \n") && AppSettings::readKey (keyFile) == "sk-ant-prova-1234567890abcd",
               "la chiave si salva e si rilegge senza spazi intorno");

        struct stat info {};
        const auto statOk = ::stat (keyFile.getFullPathName().toRawUTF8(), &info) == 0;
        check (statOk && (info.st_mode & 0777) == 0600, "il file della chiave lo può leggere solo l'utente (permessi 600)");

        check (AppSettings::writeKey (keyFile, "   ") && ! keyFile.exists(), "una chiave vuota cancella il file");
        check (AppSettings::keyFile().getFullPathName().endsWith (".config/SolDaw/anthropic.key"), "la chiave sta in ~/.config/SolDaw, fuori dal progetto");

        const auto masked = AppSettings::maskKey ("sk-ant-api03-abcdefghijklmnop-WXYZ");
        check (masked.startsWith ("sk-ant-") && masked.endsWith ("WXYZ") && ! masked.contains ("abcdef"), "coperta da pallini si vedono solo l'inizio e le ultime 4 lettere");

        check (AppSettings::describeKeyCheck (200) == "It works" && AppSettings::describeKeyCheck (401).startsWith ("Invalid key")
                   && AppSettings::describeKeyCheck (0).contains ("internet") && AppSettings::describeKeyCheck (503).contains ("503"),
               "la risposta alla prova della chiave si spiega a parole");
    }

    std::cout << "Impostazioni: generale\n";
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "prova";
        options.filenameSuffix = ".settings";
        juce::PropertiesFile settings (folder.getChildFile ("prova.settings"), options);

        const auto initial = AppSettings::readGeneral (settings);
        check (initial.songsFolder == juce::File() && initial.autosaveMinutes == 1 && ! initial.openLastProject,
               "all'inizio: cartella predefinita, salvataggio ogni minuto, si parte da un brano vuoto");

        settings.setValue ("openLastProject", true); // il nome di prima: era acceso per tutti, non conta più
        check (! AppSettings::readGeneral (settings).openLastProject, "il vecchio \"riapri l'ultimo brano\" acceso non conta più");

        AppSettings::General changed { folder.getChildFile ("Brani"), 5, true };
        AppSettings::writeGeneral (settings, changed);
        const auto reread = AppSettings::readGeneral (settings);
        check (reread.songsFolder == changed.songsFolder && reread.autosaveMinutes == 5 && reread.openLastProject,
               "le impostazioni generali si salvano e si rileggono");

        settings.setValue ("autosaveMinutes", 7);
        settings.setValue ("songsFolder", "non/assoluto");
        const auto wrong = AppSettings::readGeneral (settings);
        check (wrong.autosaveMinutes == 1 && wrong.songsFolder == juce::File(), "valori sbagliati nel file: si torna a quelli normali");

        ProjectFile::setSongsFolder (folder.getChildFile ("Brani"));
        const auto chosen = ProjectFile::songsFolder();
        ProjectFile::setSongsFolder ({});
        check (chosen == folder.getChildFile ("Brani") && ProjectFile::songsFolder() == ProjectFile::defaultFolder(),
               "la cartella dei brani scelta vale per Apri, Salva e la Libreria; vuota torna a Musica/Sol DAW");
    }

    folder.deleteRecursively();
}
