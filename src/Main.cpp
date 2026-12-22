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
    // Il processo a parte che esamina un plugin gira accanto a Sol DAW già aperto
    bool moreThanOneInstanceAllowed() override { return PluginLibrary::isScanCommand (getCommandLineParameterArray()); }

    void initialise (const juce::String&) override
    {
        if (PluginLibrary::isScanCommand (getCommandLineParameterArray()))
        {
            setApplicationReturnValue (PluginLibrary::runScanCommand (getCommandLineParameterArray()));
            quit(); // niente finestra: esamina un plugin, scrive cosa ha trovato e se ne va
            return;
        }

        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); // l'aspetto rosso e nero, per tutte le finestre
        InstalledLibrary::copyPresets(); // i kit messi dall'installer, nella cartella Preset (una volta, poi ci sono)
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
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
    SolLookAndFeel lookAndFeel; // prima della finestra: deve durare più di lei
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (SolDawApplication)
