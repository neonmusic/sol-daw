#include "ProjectManager.h"
#include "FileDialogs.h"
#include "AudioClips.h"
#include "RecentProjects.h"

namespace
{
    constexpr auto lastProjectKey = "lastProject";
    constexpr auto runningKey = "running"; // acceso mentre Sol DAW è aperto: se all'avvio è ancora acceso, si era chiuso per un errore
    constexpr auto recentProjectsKey = "recentProjects";

    // Controllo delle modifiche due volte al secondo; il salvataggio automatico ogni quanti minuti dicono le Impostazioni
    constexpr int checksPerSecond = 2;

    juce::String displayName (const juce::File& file)
    {
        return file == juce::File() ? juce::String ("Untitled")
                                    : file.getFileNameWithoutExtension();
    }
}

ProjectManager::ProjectManager (AudioEngine& engineToSave, juce::ApplicationProperties& appSettings, juce::Component& dialogParent)
    : engine (engineToSave), settings (appSettings), parent (dialogParent)
{
    leaveFirstTrackEmpty();
    savedState = currentState(); // un progetto nuovo non ha modifiche da salvare
    startTimerHz (checksPerSecond);
}

ProjectManager::~ProjectManager()
{
    stopTimer();
}

void ProjectManager::timerCallback()
{
    const auto state = currentState();
    const auto unsaved = state != savedState;
    updateTitle (unsaved);

    if (++timerTicks % (checksPerSecond * 60 * autosaveMinutes) == 0)
    {
        if (unsaved)
            autosave (state);
        else
            deleteAutosave();
    }
}

//==============================================================================
// Stato del progetto

juce::String ProjectManager::currentState()
{
    return ProjectFile::toXml (engine.captureProject(), songFolder())->toString();
}

bool ProjectManager::hasUnsavedChanges()
{
    return currentState() != savedState;
}

juce::File ProjectManager::songFolder() const
{
    return projectFile != juce::File() ? projectFile.getParentDirectory() : juce::File();
}

void ProjectManager::applyProject (ProjectData project)
{
    const auto missing = AudioClips::loadSounds (project.tracks);
    engine.applyProject (std::move (project));

    if (! missing.isEmpty())
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Missing audio files")
                                          .withMessage (juce::String ("These audio clip files are no longer there (or can't be read): "
                                                                      "their clips stay, silent.\n\n")
                                                        + missing.joinIntoString ("\n"))
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (&parent),
                                      nullptr);

    if (onProjectLoaded != nullptr)
        onProjectLoaded();
}

//==============================================================================
// Nuovo, apri, salva

void ProjectManager::newProject()
{
    askToSaveChanges ([this]
    {
        applyProject (ProjectData {});
        leaveFirstTrackEmpty();
        projectFile = juce::File();
        savedState = currentState();
        deleteAutosave();
        updateTitle (false);
    });
}

void ProjectManager::newFromTemplate (std::function<ProjectData()> make)
{
    askToSaveChanges ([this, make]
    {
        applyProject (make());
        projectFile = juce::File();
        savedState = {}; // un brano fatto dal template non è ancora salvato: chiudendo, Sol DAW chiede
        deleteAutosave();
        updateTitle (true);
    });
}

// Un brano nuovo: la sua prima traccia, come ogni traccia MIDI nuova, aspetta che tu scelga lo strumento
void ProjectManager::leaveFirstTrackEmpty()
{
    if (engine.getNumTracks() == 1 && ! engine.getTrack (0).isAudio && engine.getTrack (0).midi.getClips().empty())
        engine.getTrack (0).instrumentChosen.store (false);
}

void ProjectManager::openProject()
{
    askToSaveChanges ([this]
    {
        const auto folder = projectFile.existsAsFile() ? projectFile.getParentDirectory()
                                                       : ProjectFile::songsFolder();
        folder.createDirectory();

        fileChooser = FileDialogs::make ("Open project", folder, "*.soldaw", &parent);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();

            if (file.existsAsFile())
                loadProject (file);
        });
    });
}

void ProjectManager::saveProject (std::function<void (bool)> onDone)
{
    if (projectFile == juce::File())
    {
        saveProjectAs (std::move (onDone));
        return;
    }

    const auto saved = writeProject (projectFile);

    if (onDone != nullptr)
        onDone (saved);
}

void ProjectManager::saveProjectAs (std::function<void (bool)> onDone)
{
    ProjectFile::songsFolder().createDirectory();

    const auto initialFile = projectFile != juce::File() ? projectFile
                                                         : ProjectFile::songsFolder().getChildFile ("New song.soldaw");

    fileChooser = FileDialogs::make ("Save project", initialFile, "*.soldaw", &parent);
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, onDone] (const juce::FileChooser& chooser)
    {
        auto file = chooser.getResult();
        auto saved = false;

        if (file != juce::File())
        {
            if (! file.hasFileExtension ("soldaw"))
                file = file.getSiblingFile (file.getFileName() + ProjectFile::extension);

            saved = writeProject (file);
        }

        if (onDone != nullptr)
            onDone (saved);
    });
}

bool ProjectManager::writeProject (const juce::File& file)
{
    // Prima i suoni: nella cartella Audio accanto al brano
    if (const auto failed = AudioClips::collect (engine, file); ! failed.isEmpty())
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Audio files not copied")
                                          .withMessage (juce::String ("I couldn't copy these files into the folder \"")
                                                        + AudioClips::folderFor (file).getFullPathName()
                                                        + "\": the song looks for them where they are now.\n\n"
                                                        + failed.joinIntoString ("\n"))
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (&parent),
                                      nullptr);

    const auto xml = ProjectFile::toXml (engine.captureProject(), file.getParentDirectory());

    if (! ProjectFile::save (*xml, file, true))
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Can't save")
                                          .withMessage ("I can't write the file:\n" + file.getFullPathName())
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (&parent),
                                      nullptr);
        return false;
    }

    projectFile = file;
    savedState = xml->toString();
    deleteAutosave();
    rememberLastProject (file);
    updateTitle (false);
    return true;
}

void ProjectManager::openProjectFile (const juce::File& file)
{
    askToSaveChanges ([this, file] { loadProject (file); });
}

void ProjectManager::loadProject (const juce::File& file)
{
    std::optional<ProjectData> project;

    if (auto xml = ProjectFile::load (file))
        project = ProjectFile::fromXml (*xml, file.getParentDirectory());

    if (! project.has_value())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Can't open the project")
                                          .withMessage ("\"" + file.getFileName() + "\" is not a valid Sol DAW project,\n"
                                                        "or it was made with a newer version of Sol DAW.")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (&parent),
                                      nullptr);
        return;
    }

    applyProject (std::move (*project));
    projectFile = file;
    savedState = currentState();
    deleteAutosave();
    rememberLastProject (file);
    updateTitle (false);
}

void ProjectManager::askToSaveChanges (std::function<void()> thenDo)
{
    if (! hasUnsavedChanges())
    {
        thenDo();
        return;
    }

    if (savePromptOpen)
        return;

    savePromptOpen = true;

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Save the changes?")
                                      .withMessage ("The project \"" + displayName (projectFile) + "\" has unsaved changes.")
                                      .withButton ("Save", 1)
                                      .withButton ("Don't save", 2)
                                      .withButton ("Cancel", 0)
                                      .withAssociatedComponent (&parent),
                                  [weakThis = juce::WeakReference<ProjectManager> (this), thenDo] (int result)
    {
        if (weakThis == nullptr)
            return;

        weakThis->savePromptOpen = false;

        if (result == 1)
            weakThis->saveProject ([thenDo] (bool saved) { if (saved) thenDo(); });
        else if (result == 2)
            thenDo();
    });
}

void ProjectManager::requestQuit (std::function<void()> quit)
{
    askToSaveChanges ([this, quit]
    {
        deleteAutosave(); // chiusura regolare: non c'è niente da recuperare
        settings.getUserSettings()->setValue (runningKey, false);
        settings.saveIfNeeded();
        quit();
    });
}

void ProjectManager::pausedBySystem()
{
    const auto state = currentState();

    if (state != savedState)
        autosave (state); // all'avvio chiede se recuperarle
    else
        deleteAutosave();

    settings.getUserSettings()->setValue (runningKey, false);
    settings.saveIfNeeded();
}

void ProjectManager::resumedBySystem()
{
    settings.getUserSettings()->setValue (runningKey, true);
    settings.saveIfNeeded();
}

void ProjectManager::rememberLastProject (const juce::File& file)
{
    auto* user = settings.getUserSettings();
    user->setValue (lastProjectKey, file.getFullPathName());
    user->setValue (recentProjectsKey, RecentProjects::add (user->getValue (recentProjectsKey), file));
    settings.saveIfNeeded();
}

juce::Array<juce::File> ProjectManager::getRecentProjects() const
{
    return RecentProjects::existing (settings.getUserSettings()->getValue (recentProjectsKey));
}

void ProjectManager::clearRecentProjects()
{
    settings.getUserSettings()->removeValue (recentProjectsKey);
    settings.saveIfNeeded();
}

void ProjectManager::updateTitle (bool unsavedChanges)
{
    if (onTitleChanged != nullptr)
        onTitleChanged ((unsavedChanges ? "* " : "") + displayName (projectFile) + " - Sol DAW");
}

//==============================================================================
// Salvataggio automatico e recupero dopo un crash

// Scrive in un file a parte: il file del progetto cambia solo quando premi Salva
void ProjectManager::autosave (const juce::String& state)
{
    if (state == autosavedState)
        return;

    auto xml = ProjectFile::toXml (engine.captureProject());
    xml->setAttribute ("originalFile", projectFile.getFullPathName());

    if (ProjectFile::save (*xml, ProjectFile::autosaveFile(), false))
        autosavedState = state;
}

void ProjectManager::deleteAutosave()
{
    const auto file = ProjectFile::autosaveFile();

    if (file.existsAsFile())
        file.deleteFile();

    autosavedState = {};
}

// All'avvio si parte da un brano vuoto (Franco: "meglio trovare tutto vuoto e pulito"). Solo se l'ultima volta Sol DAW
// si è chiuso per un errore chiede: con il salvataggio automatico, se recuperare le modifiche; senza, se continuare
// dall'ultimo brano. Con "Reopen the last song at startup" (Impostazioni) riapre l'ultimo brano come prima
void ProjectManager::restoreAtStartup()
{
    auto* user = settings.getUserSettings();
    const auto crashed = user->getBoolValue (runningKey, false);
    user->setValue (runningKey, true);
    settings.saveIfNeeded();

    const auto autosaveFile = ProjectFile::autosaveFile();
    auto xml = autosaveFile.existsAsFile() ? ProjectFile::load (autosaveFile) : nullptr;
    auto recovered = xml != nullptr ? ProjectFile::fromXml (*xml) : std::optional<ProjectData>();

    if (! recovered.has_value())
    {
        deleteAutosave(); // assente o illeggibile

        const juce::String lastPath = user->getValue (lastProjectKey);
        const auto last = juce::File::isAbsolutePath (lastPath) ? juce::File (lastPath) : juce::File();

        if (! last.existsAsFile())
            return;

        if (openLastProject)
        {
            loadProject (last);
            return;
        }

        if (crashed)
            askToContinue (last);

        return;
    }

    const juce::String originalPath = xml->getStringAttribute ("originalFile");
    const auto originalFile = juce::File::isAbsolutePath (originalPath) ? juce::File (originalPath) : juce::File();

    auto project = std::make_shared<ProjectData> (std::move (*recovered));

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Recover your work?")
                                      .withMessage (juce::String (crashed ? "Sol DAW didn't close properly.\n"
                                                                          : "Sol DAW was closed with unsaved changes.\n")
                                                    + "There is an auto-save of the project \"" + displayName (originalFile) + "\"\n"
                                                    "made on " + autosaveFile.getLastModificationTime().formatted ("%d/%m/%Y at %H:%M") + ".\n\n"
                                                    "Do you want to recover it?")
                                      .withButton ("Recover", 1)
                                      .withButton ("Discard", 0)
                                      .withAssociatedComponent (&parent),
                                  [weakThis = juce::WeakReference<ProjectManager> (this), project, originalFile] (int result)
    {
        if (weakThis == nullptr)
            return;

        if (result == 1)
        {
            weakThis->applyProject (std::move (*project));
            weakThis->projectFile = originalFile;
            weakThis->savedState = {}; // recuperato ma non ancora salvato: il titolo avrà l'asterisco
            weakThis->autosavedState = weakThis->currentState();
            weakThis->updateTitle (true);
        }
        else
        {
            weakThis->deleteAutosave(); // le modifiche no: si parte da un brano vuoto
        }
    });
}

void ProjectManager::askToContinue (const juce::File& last)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Continue where you left off?")
                                      .withMessage ("Sol DAW didn't close properly last time.\n"
                                                    "You were working on \"" + last.getFileNameWithoutExtension() + "\".\n\n"
                                                    "Do you want to continue where you left off?")
                                      .withButton ("Continue", 1)
                                      .withButton ("Start empty", 0)
                                      .withAssociatedComponent (&parent),
                                  [weakThis = juce::WeakReference<ProjectManager> (this), last] (int result)
    {
        if (weakThis != nullptr && result == 1 && last.existsAsFile())
            weakThis->loadProject (last);
    });
}
