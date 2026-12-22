#include "MainComponent.h"
#include "SolLookAndFeel.h"
#include "SolLogo.h"
#include "InstalledLibrary.h"
#include "PluginLibrary.h"

class SolDawApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // Il processo a parte che esamina un plugin (e quello che fa una foto) gira accanto a Sol DAW già aperto
    bool moreThanOneInstanceAllowed() override
    {
        const auto arguments = getCommandLineParameterArray();
        return PluginLibrary::isScanCommand (arguments) || arguments[0] == "--screenshot";
    }

    void initialise (const juce::String&) override
    {
        if (PluginLibrary::isScanCommand (getCommandLineParameterArray()))
        {
            setApplicationReturnValue (PluginLibrary::runScanCommand (getCommandLineParameterArray()));
            quit(); // niente finestra: esamina un plugin, scrive cosa ha trovato e se ne va
            return;
        }

        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); // l'aspetto rosso e nero, per tutte le finestre

        if (const auto arguments = getCommandLineParameterArray(); arguments[0] == "--screenshot")
        {
            takeScreenshot (arguments);
            return;
        }

        InstalledLibrary::copyPresets(); // i kit messi dall'installer, nella cartella Preset (una volta, poi ci sono)
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
        screenshotContent = nullptr;
        mainWindow = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    // Prima di chiudere, il progetto chiede se salvare le modifiche
    void systemRequestedQuit() override
    {
        auto* content = mainWindow != nullptr ? dynamic_cast<MainComponent*> (mainWindow->getContentComponent())
                                              : nullptr;

        if (content != nullptr)
            content->requestQuit ([] { juce::JUCEApplication::quit(); });
        else
            quit();
    }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name,
                              juce::Desktop::getInstance().getDefaultLookAndFeel()
                                                          .findColour (backgroundColourId),
                              allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            centreWithSize (getWidth(), getHeight());
            setIcon (SolLogo::icon (128)); // il sole di barre nella barra delle applicazioni
            setVisible (true);

            // La barra spaziatrice deve funzionare subito, senza cliccare nella finestra
            if (auto* content = getContentComponent())
                content->grabKeyboardFocus();
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    // Sol DAW --screenshot <brano.soldaw> <foto.png> [larghezza altezza]: apre il brano senza finestra, aspetta che
    // tutto sia disegnato e salva la foto (per il sito e il manuale), poi se ne va
    void takeScreenshot (const juce::StringArray& arguments)
    {
        const juce::File song (arguments[1]), picture (arguments[2]);
        const auto width = arguments.size() > 4 ? arguments[3].getIntValue() : 1280;
        const auto height = arguments.size() > 4 ? arguments[4].getIntValue() : 800;

        screenshotContent = std::make_unique<MainComponent> (true);
        screenshotContent->setSize (width, height);
        screenshotContent->setArrangementHeight (height * 45 / 100); // più tracce del solito (di solito 35 %)

        if (song.existsAsFile())
            screenshotContent->openSong (song);

        juce::Timer::callAfterDelay (4000, [this, picture]
        {
            const auto image = screenshotContent->createComponentSnapshot (screenshotContent->getLocalBounds(), true, 2.0f);
            picture.deleteFile();
            juce::FileOutputStream out (picture);
            juce::PNGImageFormat png;
            setApplicationReturnValue (out.openedOk() && png.writeImageToStream (image, out) ? 0 : 1);
            quit();
        });
    }

    SolLookAndFeel lookAndFeel; // prima della finestra: deve durare più di lei
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> screenshotContent;
};

START_JUCE_APPLICATION (SolDawApplication)
