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
        return PluginLibrary::isScanCommand (arguments) || arguments[0] == "--screenshot" || arguments[0] == "--record";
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

        if (const auto arguments = getCommandLineParameterArray(); arguments[0] == "--record")
        {
            recorder = std::make_unique<Recorder> (arguments);
            return;
        }

        InstalledLibrary::copyPresets(); // i kit messi dall'installer, nella cartella Preset (una volta, poi ci sono)
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
        recorder = nullptr;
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

    // Sol DAW --record <brano.soldaw> <cartella> <secondi> <giro.txt> [larghezza altezza]: il brano suona senza finestra
    // e ogni fotogramma va in cartella/frame_00001.jpg (2x), con i millisecondi in cartella/times.txt (per montare il
    // video con FFmpeg). Il giro: una riga per cosa, "secondi cosa nome": track Bass, page mixer, play 9 (dalla battuta 9),
    // aether 5 (Aether sul Master, con il preset 5), e
    // "area x y larghezza altezza [scala]" (solo quel pezzo, più veloce; scala 2 se manca)
    class Recorder final : private juce::Timer
    {
    public:
        explicit Recorder (const juce::StringArray& arguments)
            : folder (arguments[2]), seconds (arguments[3].getDoubleValue())
        {
            const auto sized = arguments[5].containsOnly ("0123456789") && arguments[5].isNotEmpty();
            const auto width = sized ? arguments[5].getIntValue() : 1440;
            const auto height = sized ? arguments[6].getIntValue() : 900;

            for (const auto& line : juce::StringArray::fromLines (juce::File (arguments[4]).loadFileAsString()))
                if (auto words = juce::StringArray::fromTokens (line.trim(), " ", "\""); words.size() >= 2)
                    steps.push_back ({ words[0].getDoubleValue(), words[1], words.size() > 2 ? words[2] : juce::String(),
                                       words.size() > 5 ? juce::Rectangle<int> (words[2].getIntValue(), words[3].getIntValue(),
                                                                                words[4].getIntValue(), words[5].getIntValue())
                                                        : juce::Rectangle<int>(),
                                       words.size() > 6 ? (float) words[6].getDoubleValue() : 2.0f });

            folder.createDirectory();
            content.setSize (width, height);
            content.setArrangementHeight (height * 45 / 100);
            content.openSong (juce::File (arguments[1]));

            juce::Timer::callAfterDelay (1500, [this]
            {
                start = juce::Time::getMillisecondCounterHiRes();
                startTimerHz (30);
            });
        }

    private:
        struct Step { double at; juce::String what, name; juce::Rectangle<int> area; float scale; bool done = false; };

        void timerCallback() override
        {
            const auto now = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;

            for (auto& step : steps)
                if (! step.done && step.at <= now)
                {
                    step.done = true;

                    if (step.what == "play")       content.playForRecording (std::max (0, step.name.getIntValue() - 1) * 4.0); // dalla battuta (4/4)
                    else if (step.what == "track") content.chooseTrackNamed (step.name);
                    else if (step.what == "page")  content.showDetailPage (step.name);
                    else if (step.what == "aether") content.putAetherOnMaster (step.name.getIntValue());
                    else if (step.what == "area")  { area = step.area; scale = step.scale; }
                }

            if (now >= seconds)
            {
                stopTimer();
                juce::JUCEApplication::quit();
                return;
            }

            const auto image = content.createComponentSnapshot (area.isEmpty() ? content.getLocalBounds() : area, true, scale);
            const auto file = folder.getChildFile ("frame_" + juce::String (++frames).paddedLeft ('0', 5) + ".jpg");
            juce::FileOutputStream out (file);
            juce::JPEGImageFormat jpeg;
            jpeg.setQuality (0.92f);
            jpeg.writeImageToStream (image, out);
            folder.getChildFile ("times.txt").appendText (juce::String (juce::roundToInt (now * 1000.0)) + "\n");
        }

        MainComponent content { true };
        juce::File folder;
        double seconds = 0.0, start = 0.0;
        std::vector<Step> steps;
        juce::Rectangle<int> area; // vuoto: tutto
        float scale = 2.0f;
        int frames = 0;
    };

    std::unique_ptr<Recorder> recorder;

    SolLookAndFeel lookAndFeel; // prima della finestra: deve durare più di lei
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> screenshotContent;
    std::unique_ptr<SynthEngineView> screenshotEngine; // dopo screenshotContent, così se ne va prima: guarda un suo synth
};

START_JUCE_APPLICATION (SolDawApplication)
