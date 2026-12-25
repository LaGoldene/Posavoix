// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "ArrangeView.h"
#include "EffectsPanel.h"
#include "LibraryWindow.h"
#include "ShortcutsWindow.h"
#include "Tutorial.h"

//==============================================================================
class StudioLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle, float endAngle,
                           juce::Slider&) override;
};

//==============================================================================
/** Bouton rond ou carré avec une icône dessinée. */
class IconButton  : public juce::Button
{
public:
    enum class Icon { toStart, play, stop, record };

    IconButton (Icon, const juce::String& tooltip);
    void setIcon (Icon);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Icon icon;
};

//==============================================================================
class MainComponent  : public juce::Component,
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
    /** Propose d'enregistrer si besoin, puis appelle la suite (sauf si l'utilisateur annule). */
    void confirmThen (std::function<void()> next);

    void importFiles (juce::Array<juce::File>, te::AudioTrack*, te::TimePosition);
    void exportTo (const juce::File& destination, bool revealWhenDone);
    Session& getSession()       { return session; }
    ArrangeView& getArrange()   { return arrange; }
    EffectsPanel& getEffects()  { return effects; }
    void showEffects (bool);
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

    void newProject();
    void openProject();
    void saveProject();
    void saveProjectAs();
    void chooseImport();
    void exportSong();
    void showAudioSettings();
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

    StudioLookAndFeel lookAndFeel;
    Session session;
    ArrangeView arrange { session };
    EffectsPanel effects { session };
    OnlineLibrary online;
    std::unique_ptr<LibraryWindow> libraryWindow;
    std::unique_ptr<ShortcutsWindow> shortcutsWindow;
    const std::vector<Shortcut> shortcuts { makeShortcuts() };

    juce::TextButton projectButton, importButton, exportButton, undoButton, redoButton, splitButton, audioButton, clickButton, monitorButton, helpButton;
    IconButton toStart, play, record;
    juce::Label time, bpm, bpmTitle, inputTitle, message, masterTitle, latency;
    juce::ComboBox inputList;
    LevelMeter inputMeter;
    juce::Slider master;
    TutorialPanel tutorial { { session, arrange, effects, inputMeter, online.address, projectsFolder, inputList, audioButton, importButton,
                               toStart, play, record, undoButton, exportButton } };

    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::AlertWindow> nameWindow;
    juce::ThreadPool importPool { 1 };
    int importsRunning = 0;
    bool exportCancelled = false;
    juce::uint32 messageTime = 0;
    juce::String lastTitle;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
