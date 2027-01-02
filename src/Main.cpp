#include "MainComponent.h"
#include "SolLookAndFeel.h"
#include "SolLogo.h"
#include "InstalledLibrary.h"
#include "PluginLibrary.h"
#include "synth/SynthEngine.h"
#include "drum/DrumEngine.h"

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
    // e ogni fotogramma va in cartella/frame_00001.jpg (2x), con i millisecondi in cartella/times.txt, il suono in
    // cartella/audio.wav e i clic (dove andrà il puntatore nel video) in cartella/clicks.txt. Il giro: una riga per cosa,
    // "secondi cosa ...":
    //   track Bass [click] · page mixer · play 9 (dalla battuta 9) · aether 5 (Aether sul Master, con il preset 5)
    //   area x y larghezza altezza [scala]   solo quel pezzo, più veloce (scala 2 se manca)
    //   click GENERATE [2]                   preme il pulsante con quella scritta (il secondo, se ce ne sono due)
    //   knob Dark 0.8 3                      gira la manopola Dark fino all'80 % in 3 secondi
    //   mute Bass                            clic sulla M della traccia (muta o riaccende)
    //   drumengine Drums 0 · synthengine Bass   la finestra ENGINE, disegnata dentro la foto · close: la chiude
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
                {
                    words.trim();
                    words.removeEmptyStrings();
                    for (auto& word : words)
                        word = word.unquoted();
                    steps.push_back ({ words[0].getDoubleValue(), words });
                }

            folder.createDirectory();
            folder.getChildFile ("times.txt").deleteFile();
            folder.getChildFile ("clicks.txt").deleteFile();
            content.setSize (width, height);
            content.setArrangementHeight (height * 45 / 100);
            content.openSong (juce::File (arguments[1]));

            juce::Timer::callAfterDelay (1500, [this]
            {
                content.recordOutputTo (folder.getChildFile ("audio.wav"));
                start = juce::Time::getMillisecondCounterHiRes();
                startTimerHz (30);
            });
        }

        ~Recorder() override
        {
            while (savers.getNumJobs() > 0) // gli ultimi fotogrammi finiscono di salvarsi
                juce::Thread::sleep (20);

            window = nullptr; // l'ENGINE guarda uno strumento della traccia: se ne va prima del brano
        }

    private:
        struct Step { double at; juce::StringArray words; bool done = false; };
        struct Turn { juce::Component::SafePointer<juce::Slider> slider; double from, to, at, length; };

        // La finestra ENGINE dentro la foto: la barra del titolo, il bordo rosso e l'alone viola, come sullo schermo
        class FakeWindow final : public juce::Component
        {
        public:
            FakeWindow (const juce::String& titleToShow, std::unique_ptr<juce::Component> panel)
                : title (titleToShow), view (std::move (panel))
            {
                addAndMakeVisible (*view);
                setSize (view->getWidth() + glow * 2, view->getHeight() + titleHeight + glow * 2);
            }

            juce::Point<int> closeButton() const { return { getWidth() - glow - 18, glow + titleHeight / 2 }; }

            void resized() override { view->setBounds (glow, glow + titleHeight, getWidth() - glow * 2, getHeight() - titleHeight - glow * 2); }

            void paint (juce::Graphics& g) override
            {
                const auto frame = getLocalBounds().reduced (glow);
                juce::DropShadow (juce::Colour (0xffb07cff).withAlpha (0.55f), glow, {}).drawForRectangle (g, frame);
                g.setColour (juce::Colour (0xff1b1d22));
                g.fillRect (frame.withHeight (titleHeight));
                g.setColour (juce::Colour (0xffd8dbe0));
                g.setFont (juce::FontOptions (15.0f));
                g.drawText (title, frame.withHeight (titleHeight).reduced (12, 0), juce::Justification::centred, false);
                g.drawText (juce::String::fromUTF8 ("\xc3\x97"), juce::Rectangle<int> (34, titleHeight).withCentre (closeButton()),
                            juce::Justification::centred, false);
            }

            void paintOverChildren (juce::Graphics& g) override
            {
                g.setColour (juce::Colour (0xffff3b45));
                g.drawRect (getLocalBounds().reduced (glow), 1);
            }

        private:
            static constexpr int glow = 16, titleHeight = 30;
            juce::String title;
            std::unique_ptr<juce::Component> view;
        };

        void timerCallback() override
        {
            const auto now = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;

            for (auto& step : steps)
                if (! step.done && step.at <= now)
                {
                    step.done = true;
                    perform (step.words, now);
                }

            for (auto& turn : turns)
                if (turn.slider != nullptr)
                {
                    const auto progress = juce::jlimit (0.0, 1.0, (now - turn.at) / turn.length);
                    const auto eased = progress * progress * (3.0 - 2.0 * progress);
                    turn.slider->setValue (turn.slider->proportionOfLengthToValue (turn.from + (turn.to - turn.from) * eased));
                }

            if (now >= seconds)
            {
                stopTimer();
                juce::JUCEApplication::quit();
                return;
            }

            // Come createComponentSnapshot, che però non ingrandisce se la foto viene grande quanto la finestra
            const auto grab = area.isEmpty() ? content.getLocalBounds() : area;
            juce::Image image (juce::Image::RGB, juce::roundToInt ((float) grab.getWidth() * scale),
                               juce::roundToInt ((float) grab.getHeight() * scale), true);
            {
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (scale));
                g.setOrigin (-grab.getPosition());
                content.paintEntireComponent (g, true);
            }

            const auto file = folder.getChildFile ("frame_" + juce::String (++frames).paddedLeft ('0', 5) + ".jpg");

            // Il JPEG lo fanno gli altri core: qui si disegna soltanto, così i fotogrammi sono di più
            savers.addJob ([image, file]
            {
                juce::FileOutputStream out (file);
                juce::JPEGImageFormat jpeg;
                jpeg.setQuality (0.92f);
                jpeg.writeImageToStream (image, out);
            });

            folder.getChildFile ("times.txt").appendText (juce::String (juce::roundToInt (now * 1000.0)) + "\n");
        }

        void perform (const juce::StringArray& words, double now)
        {
            const auto& what = words[1];
            const auto& name = words[2];

            if (what == "play")             content.playForRecording (std::max (0, name.getIntValue() - 1) * 4.0); // dalla battuta (4/4)
            else if (what == "track")
            {
                if (words[3] == "click") // "track Bass click": il puntatore la sceglie con un clic sul nome
                    logClick (now, "click", content.trackNameArea (name).getCentre());

                content.chooseTrackNamed (name);
            }
            else if (what == "page")        content.showDetailPage (name);
            else if (what == "aether")      content.putAetherOnMaster (name.getIntValue());
            else if (what == "area")        { area = { words[2].getIntValue(), words[3].getIntValue(), words[4].getIntValue(), words[5].getIntValue() };
                                              scale = words.size() > 6 ? (float) words[6].getDoubleValue() : 2.0f; }
            else if (what == "mute")        logClick (now, "click", content.toggleMuteForRecording (name).getCentre());
            else if (what == "click")
            {
                if (auto* button = findButton (content, name, std::max (1, words[3].getIntValue())))
                {
                    logClick (now, "click", content.getLocalArea (button, button->getLocalBounds()).getCentre());
                    button->triggerClick();
                }
            }
            else if (what == "knob")
            {
                if (auto* slider = findKnob (name))
                {
                    const auto from = slider->valueToProportionOfLength (slider->getValue());
                    const auto length = std::max (0.1, words[4].getDoubleValue());
                    turns.push_back ({ slider, from, juce::jlimit (0.0, 1.0, words[3].getDoubleValue()), now, length });
                    const auto centre = content.getLocalArea (slider, slider->getLocalBounds()).getCentre();
                    logClick (now, "knob", centre, juce::String (length) + " " + juce::String (words[3].getDoubleValue() - from));
                }
            }
            else if (what == "drumengine" || what == "synthengine")
            {
                if (auto* track = content.trackNamed (name))
                {
                    std::unique_ptr<juce::Component> view;

                    if (what == "drumengine")
                    {
                        view = std::make_unique<DrumEngineView> (track->drum, words[3].getIntValue());
                        view->setSize (920, 690);
                    }
                    else
                    {
                        view = std::make_unique<SynthEngineView> (track->synth);
                        view->setSize (920, 680); // come si aprono le loro finestre
                    }

                    if (auto* button = findButton (content, "ENGINE", 1))
                        logClick (now, "click", content.getLocalArea (button, button->getLocalBounds()).getCentre());

                    window = std::make_unique<FakeWindow> (what == "drumengine" ? "Sol Drum ENGINE" : "Sol Synth ENGINE", std::move (view));
                    window->setTopRightPosition (content.getWidth() - 40, 60);
                    content.addAndMakeVisible (*window);
                }
            }
            else if (what == "close" && window != nullptr)
            {
                logClick (now, "click", window->getPosition() + window->closeButton());
                window = nullptr;
            }
        }

        // Il pulsante con quella scritta (prima la finestra ENGINE, se c'è): il primo, o l'n-esimo
        juce::Button* findButton (juce::Component& parent, const juce::String& text, int which)
        {
            std::vector<juce::Button*> found;
            collect (window != nullptr ? (juce::Component&) *window : parent, found, text);

            if (found.empty() && window != nullptr)
                collect (parent, found, text);

            return (int) found.size() >= which ? found[(size_t) which - 1] : nullptr;
        }

        static void collect (juce::Component& parent, std::vector<juce::Button*>& found, const juce::String& text)
        {
            for (auto* child : parent.getChildren())
                if (child->isVisible())
                {
                    if (auto* button = dynamic_cast<juce::Button*> (child))
                        if (button->getButtonText().trim().equalsIgnoreCase (text) || button->getName().trim().equalsIgnoreCase (text))
                            found.push_back (button);

                    collect (*child, found, text);
                }
        }

        // La manopola con quel nome: la scritta, e la manopola più vicina a lei
        juce::Slider* findKnob (const juce::String& text)
        {
            juce::Slider* best = nullptr;
            std::function<void (juce::Component&)> search = [&] (juce::Component& parent)
            {
                for (auto* child : parent.getChildren())
                    if (child->isVisible())
                    {
                        if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->getText().trim().equalsIgnoreCase (text))
                        {
                            auto nearest = std::numeric_limits<float>::max();

                            for (auto* sibling : parent.getChildren())
                                if (auto* slider = dynamic_cast<juce::Slider*> (sibling); slider != nullptr && slider->isVisible())
                                    if (const auto distance = slider->getBounds().getCentre().toFloat().getDistanceFrom (label->getBounds().getCentre().toFloat());
                                        distance < nearest)
                                    {
                                        nearest = distance;
                                        best = slider;
                                    }
                        }

                        if (best == nullptr)
                            search (*child);
                    }
            };

            if (window != nullptr)
                search (*window);

            if (best == nullptr)
                search (content);

            return best;
        }

        void logClick (double now, const juce::String& kind, juce::Point<int> where, const juce::String& extra = {})
        {
            folder.getChildFile ("clicks.txt").appendText (juce::String (juce::roundToInt (now * 1000.0)) + " " + kind + " "
                                                           + juce::String (where.x) + " " + juce::String (where.y)
                                                           + (extra.isNotEmpty() ? " " + extra : juce::String()) + "\n");
        }

        MainComponent content { true };
        juce::File folder;
        double seconds = 0.0, start = 0.0;
        std::vector<Step> steps;
        std::vector<Turn> turns;
        std::unique_ptr<FakeWindow> window;
        juce::Rectangle<int> area; // vuoto: tutto
        float scale = 2.0f;
        int frames = 0;
        juce::ThreadPool savers { juce::ThreadPoolOptions().withNumberOfThreads (6) };
    };

    std::unique_ptr<Recorder> recorder;

    SolLookAndFeel lookAndFeel; // prima della finestra: deve durare più di lei
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> screenshotContent;
    std::unique_ptr<SynthEngineView> screenshotEngine; // dopo screenshotContent, così se ne va prima: guarda un suo synth
};

START_JUCE_APPLICATION (SolDawApplication)
