// Disegna l'icona di Sol DAW (il sole di SolLogo) in PNG, nelle misure che servono agli installer:
// SolIcon <cartella>  →  sol-daw-16.png ... sol-daw-512.png
#include <juce_gui_basics/juce_gui_basics.h>
#include "../src/SolLogo.h"

int main (int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cerr << "SolIcon <cartella>\n";
        return 1;
    }

    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File folder (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    folder.createDirectory();

    for (auto size : { 16, 24, 32, 48, 64, 128, 256, 512 })
    {
        const auto file = folder.getChildFile ("sol-daw-" + juce::String (size) + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;

        if (! out.openedOk() || ! png.writeImageToStream (SolLogo::icon (size), out))
            return 1;
    }

    return 0;
}
