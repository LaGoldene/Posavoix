// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "TempoView.h"
#include "ArrangeView.h"
#include "EffectsPanel.h"
#include "KeyView.h"
#include "LibraryWindow.h"
#include "ShortcutsWindow.h"
#include "SoundPanel.h"
#include "Theme.h"
#include "Tutorial.h"

//==============================================================================
/** Touche du transport, avec une icône dessinée. */
class IconButton  : public juce::Button
{
public:
    enum class Icon { toStart, play, stop, record, loop, metronome };

    IconButton (Icon, const juce::String& tooltip);
    void setIcon (Icon);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Icon icon;
};

//==============================================================================
class MainComponent  : public juce::Component,
                       public juce::DragAndDropContainer,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    explicit MainComponent (te::Engine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Rouvre le dernier projet, ou en crée un premier. */
    void openInitialProject (const juce::File& requested);
    /** Ouvre un projet. Si Posavoix s'était arrêté d'un coup, ou si le fichier est abîmé, propose d'abord ce qui peut être récupéré.
        done reçoit faux si aucun projet n'a été ouvert. */
    void openProjectFile (const juce::File&, std::function<void (bool)> done = {});
    /** Propose d'enregistrer si besoin, puis appelle la suite (sauf si l'utilisateur annule). */
    void confirmThen (std::function<void()> next);

    void importFiles (juce::Array<juce::File>, te::AudioTrack*, te::TimePosition);
    void exportTo (const juce::File& destination, bool revealWhenDone);
    /** Cherche dans ce dossier les sons qui manquent au projet, et les remet à leur place. */
    void searchSounds (const juce::File& folder);
    Session& getSession()       { return session; }
    ArrangeView& getArrange()   { return arrange; }
    EffectsPanel& getEffects()  { return effects; }
    void showEffects (bool);
    void showSounds (bool);
    void goToStart();
    SoundPanel& getSounds()     { return sounds; }
    /** Pose un son du panneau « Sons ». Sans piste, il va sur une piste « Sons » qui a de la place. */
    void addSound (const Sound&, te::AudioTrack*, te::TimePosition);
    /** Ouvre la bulle de la tonalité, ou la ferme si elle est déjà là. */
    void toggleKey();
    void toggleTempo();
    KeyView* getKeyView()       { return keyView; }
    KeyDisplay& getKeyDisplay() { return keyDisplay; }
    PreviewPlayer& getPlayer()  { return player; }
    LibraryWindow& showLibrary();
    void sharePreset (const Preset&);
    OnlineLibrary& getOnlineLibrary()   { return online; }
    TutorialPanel& getTutorial()        { return tutorial; }

    juce::PopupMenu makeProjectMenu();
    juce::PopupMenu makeHelpMenu();

    /** Toutes les touches du studio. La liste affichée et ce que font les touches viennent d'ici. */
    const std::vector<Shortcut>& getShortcuts() const   { return shortcuts; }
    /** Montre la liste des raccourcis, ou la cache si elle est déjà là. */
    void toggleShortcuts();
    ShortcutsWindow* getShortcutsWindow()               { return shortcutsWindow.get(); }

    juce::File projectsFolder { Session::getProjectsFolder() };     // là où naissent les nouveaux projets

    std::function<void (juce::String)> onTitleChanged;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void createFirstProject();
    void recoverProject (const juce::File& projectFile, const juce::File& copy, std::function<void (bool)> done);
    void goBackTo (const rescue::Version&);
    void newProject();
    void openProject();
    void saveProject();
    void saveProjectAs();
    void chooseImport();
    void exportSong();
    juce::PopupMenu makeExportMenu();
    juce::PopupMenu makeMetronomeMenu();
    void toggleMetronome();
    void toggleCountIn();
    void toggleLoop();
    /** Ce qu'il faut dire du BPM après un import. */
    juce::String describeNewTempo (const TempoAnalysis& found, double oldBpm) const;
    /** Prévient de ce qui manquerait dans le fichier, puis demande où le mettre. */
    void checkThenExport (const juce::String& extension, bool skipMissing = false);
    void chooseExportFile (const juce::String& extension);
    void askAboutLevel (const Session::ExportLevel&, std::function<void (Session::ExportChoice)>);
    void showAudioSettings();
    void showDialog (std::unique_ptr<juce::Component>, const juce::String& title, bool escapeCloses = true);
    void refreshKey();
    void keyFound (const KeyAnalysis&);
    void findMissingKey();

    // Les sons et les projets déplacés. Voir MissingSounds.h.
    void watchSounds();
    void askForMissingSounds();
    void chooseFolderOfSounds();
    void bringBack (std::vector<std::pair<MissingSound, juce::File>> found, juce::String notFound);
    void chooseSoundFor (const juce::File& missing);
    void askForMovedProject (const juce::File& project, const juce::File& found);
    void chooseMovedProject (const juce::File& project, const juce::File& found);
    bool hasRoomForBoth() const;
    void toggleRecord();
    void pasteAtPlayhead();
    void rememberProject();
    void refreshInputList();
    std::vector<Shortcut> makeShortcuts();
    void refreshTransport();
    void askForName (const juce::String& title, const juce::String& message, const juce::String& initial,
                     std::function<void (juce::String)>);
    void show (const juce::Result&);
    void showMessage (const juce::String&, bool isError = false);
    /** Une fenêtre avec un bouton OK, pour ce qui ne doit pas passer inaperçu. */
    void explain (const juce::String&);

    StudioLookAndFeel lookAndFeel;
    Session session;
    ArrangeView arrange { session };
    EffectsPanel effects { session };
    PreviewPlayer player;
    SoundPanel sounds;
    OnlineLibrary online;
    std::unique_ptr<LibraryWindow> libraryWindow;
    std::unique_ptr<ShortcutsWindow> shortcutsWindow;
    const std::vector<Shortcut> shortcuts { makeShortcuts() };

    juce::TextButton projectButton, importButton, soundsButton, exportButton, undoButton, redoButton, splitButton, audioButton, monitorButton, helpButton;
    IconButton toStart, play, record, loop, clickButton;
    TempoDisplay tempoDisplay;
    KeyDisplay keyDisplay;
    juce::Component::SafePointer<KeyView> keyView;
    juce::Component::SafePointer<TempoView> tempoView;
    juce::Rectangle<int> screen;                // l'afficheur central
    juce::Label time, timeTitle, inputTitle, message, masterTitle, latency;
    juce::ComboBox inputList;
    LevelMeter inputMeter, masterMeter;
    juce::Slider master;
    TutorialPanel tutorial { { session, arrange, effects, inputMeter, online.address, projectsFolder, inputList, audioButton, importButton,
                               toStart, play, record, undoButton, exportButton } };

    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::AlertWindow> nameWindow;
    juce::ThreadPool importPool { 1 };
    int importsRunning = 0;
    bool isSearchingSounds = false;
    int ticksUntilWatch = 0;
    std::vector<juce::File> soundsAway;                     // les sons qui manquaient au dernier passage
    std::shared_ptr<std::atomic<bool>> importsStopped = std::make_shared<std::atomic<bool>> (false);
    std::vector<std::function<void()>> arrivedSounds;       // prêts à être posés, dès qu'aucune prise n'est en cours
    std::function<void()> whenImported;                     // ce qu'on a demandé pendant un import, comme fermer le projet
    void placeArrivedSounds();
    void stopImports();
    juce::uint32 messageTime = 0;
    bool microphoneIsSilent = false;
    juce::String lastTitle;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
