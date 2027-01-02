#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include "AudioEngine.h"

// I brani: nuovo, apri, salva, salvataggio automatico e recupero dopo un crash.
// Lavora sullo stato del motore audio; la finestra presta solo il posto per le
// domande a schermo e si aggiorna tramite onProjectLoaded e onTitleChanged.
class ProjectManager final : private juce::Timer
{
public:
    ProjectManager (AudioEngine& engineToSave, juce::ApplicationProperties& appSettings, juce::Component& dialogParent);
    ~ProjectManager() override;

    void newProject();
    void openProject();
    void openProjectFile (const juce::File& file); // dalla Libreria: prima chiede se salvare
    void saveProject (std::function<void (bool saved)> onDone = {});
    void saveProjectAs (std::function<void (bool saved)> onDone = {});

    // Chiesta dalla finestra in chiusura: domanda se salvare, poi chiama quit
    void requestQuit (std::function<void()> quit);

    // Sol DAW VR: il Quest chiude l'app senza chiedere (dal suo menu). In pausa le modifiche non salvate vanno nel
    // salvataggio automatico e Sol DAW risulta chiusa bene; tornando dalla pausa è di nuovo aperta
    void pausedBySystem();
    void resumedBySystem();

    // All'avvio: recupero dopo un crash, oppure l'ultimo progetto aperto
    void restoreAtStartup();

    // Dalle Impostazioni → Generale
    void setAutosaveMinutes (int minutes)        { autosaveMinutes = juce::jmax (1, minutes); timerTicks = 0; }
    // File → New from template: chiede se salvare quello di prima, poi un brano nuovo fatto da make (mai salvato)
    void newFromTemplate (std::function<ProjectData()> make);

    void setOpenLastProject (bool shouldOpen)    { openLastProject = shouldOpen; }

    juce::File getProjectFile() const { return projectFile; } // vuoto se il brano non è mai stato salvato

    // File → Apri recenti: i brani aperti o salvati per ultimi che esistono ancora
    juce::Array<juce::File> getRecentProjects() const;
    void clearRecentProjects();

    std::function<void()> onProjectLoaded;                       // il motore ha un brano nuovo
    std::function<void (const juce::String& title)> onTitleChanged; // "* nome - Sol DAW"

private:
    void timerCallback() override;

    juce::String currentState();
    bool hasUnsavedChanges();
    juce::File songFolder() const; // la cartella del brano (vuota se non è ancora salvato)
    void applyProject (ProjectData project);

    bool writeProject (const juce::File& file);
    void loadProject (const juce::File& file);
    void askToContinue (const juce::File& last);
    void leaveFirstTrackEmpty(); // brano nuovo: la prima traccia senza strumento // dopo un errore: riaprire l'ultimo brano?
    void askToSaveChanges (std::function<void()> thenDo);
    void rememberLastProject (const juce::File& file);

    void updateTitle (bool unsavedChanges);
    void autosave (const juce::String& state);
    void deleteAutosave();

    AudioEngine& engine;
    juce::ApplicationProperties& settings;
    juce::Component& parent;

    juce::File projectFile;           // vuoto finché il brano non è mai stato salvato
    juce::String savedState;          // il progetto com'era all'ultimo salvataggio
    juce::String autosavedState;      // il progetto com'era all'ultimo salvataggio automatico
    std::unique_ptr<juce::FileChooser> fileChooser;
    bool savePromptOpen = false;
    int timerTicks = 0;
    int autosaveMinutes = 1;
    bool openLastProject = true;

    JUCE_DECLARE_WEAK_REFERENCEABLE (ProjectManager)
    JUCE_DECLARE_NON_COPYABLE (ProjectManager)
};
