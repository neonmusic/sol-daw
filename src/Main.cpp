#include "MainComponent.h"
#include "SolLookAndFeel.h"
#include "SolLogo.h"
#include "InstalledLibrary.h"
#include "PluginLibrary.h"
#include "synth/SynthEngine.h"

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
        screenshotEngine = nullptr;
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
    // Sol DAW --screenshot <brano.soldaw> <foto.png> [larghezza altezza] [--track <nome>] [--engine <nome> <foto.png>]:
    // apre il brano senza finestra, aspetta che tutto sia disegnato e salva la foto (per il sito e il manuale), poi se
    // ne va. --track sceglie la traccia mostrata in basso; --engine fotografa anche l'ENGINE del Sol Synth di una traccia
    void takeScreenshot (const juce::StringArray& arguments)
    {
        const juce::File song (arguments[1]), picture (arguments[2]);
        const auto sized = arguments[3].containsOnly ("0123456789") && arguments[3].isNotEmpty();
        const auto width = sized ? arguments[3].getIntValue() : 1280;
        const auto height = sized ? arguments[4].getIntValue() : 800;
        const auto trackIndex = arguments.indexOf ("--track"), engineIndex = arguments.indexOf ("--engine");

        screenshotContent = std::make_unique<MainComponent> (true);
        screenshotContent->setSize (width, height);
        screenshotContent->setArrangementHeight (height * 45 / 100); // più tracce del solito (di solito 35 %)

        if (song.existsAsFile())
            screenshotContent->openSong (song);

        juce::Timer::callAfterDelay (1500, [this, arguments, trackIndex, engineIndex]
        {
            if (trackIndex > 0)
                screenshotContent->chooseTrackNamed (arguments[trackIndex + 1]);

            if (engineIndex > 0)
                if (auto* synth = screenshotContent->chooseTrackNamed (arguments[engineIndex + 1]))
                {
                    screenshotEngine = std::make_unique<SynthEngineView> (*synth);
                    screenshotEngine->setSize (920, 680); // come si apre la sua finestra

                    if (trackIndex > 0)
                        screenshotContent->chooseTrackNamed (arguments[trackIndex + 1]); // in basso resta quella scelta
                }
        });

        juce::Timer::callAfterDelay (4000, [this, picture, arguments, engineIndex]
        {
            auto ok = savePicture (*screenshotContent, picture);

            if (screenshotEngine != nullptr)
                ok = savePicture (*screenshotEngine, juce::File (arguments[engineIndex + 2])) && ok;

            setApplicationReturnValue (ok ? 0 : 1);
            quit();
        });
    }

    static bool savePicture (juce::Component& component, const juce::File& picture)
    {
        const auto image = component.createComponentSnapshot (component.getLocalBounds(), true, 2.0f);
        picture.deleteFile();
        juce::FileOutputStream out (picture);
        juce::PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (image, out);
    }

    SolLookAndFeel lookAndFeel; // prima della finestra: deve durare più di lei
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> screenshotContent;
    std::unique_ptr<SynthEngineView> screenshotEngine; // dopo screenshotContent, così se ne va prima: guarda un suo synth
};

START_JUCE_APPLICATION (SolDawApplication)
