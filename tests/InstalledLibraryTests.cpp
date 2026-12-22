// Test della libreria installata (gli installer per la famiglia): i campioni dei kit si ritrovano su un altro computer
#include "../src/InstalledLibrary.h"
#include "TestCheck.h"

void runInstalledLibraryTests()
{
    std::cout << "Installer: i campioni su un altro computer\n";

    // La libreria accanto al programma dei test (nella cartella build): la si crea e la si toglie
    const auto library = InstalledLibrary::folder();
    const auto existed = library.exists();
    const auto sample = library.getChildFile ("Samples/Prova installer/kick.wav");
    sample.getParentDirectory().createDirectory();
    sample.replaceWithText ("finto");

    check (InstalledLibrary::fileFor ("/home/franco/Musica/Sol DAW/Samples/Prova installer/kick.wav") == sample,
           "il percorso di Franco (/home/franco/Musica/Sol DAW/...) diventa quello della libreria installata");
    check (InstalledLibrary::fileFor ("C:\\Users\\Luca\\Music\\Sol DAW\\Samples\\Prova installer\\kick.wav") == sample,
           "anche un percorso di Windows trova lo stesso campione");
    check (InstalledLibrary::fileFor ("/home/franco/Musica/Sol DAW/Samples/Prova installer/manca.wav")
               == juce::File ("/home/franco/Musica/Sol DAW/Samples/Prova installer/manca.wav")
               && InstalledLibrary::fileFor ({}) == juce::File(),
           "un campione che non c'è da nessuna parte resta com'era (Sol DAW lo segna mancante); vuoto resta vuoto");

    if (existed)
        sample.getParentDirectory().deleteRecursively();
    else
        library.deleteRecursively();
}
