// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "OnlineLibrary.h"
#include "Session.h"

/** Parcourir la bibliothèque en ligne : chercher, essayer, garder, signaler, supprimer les siens. */
class LibraryView  : public juce::Component,
                     private juce::ListBoxModel,
                     private juce::Timer
{
public:
    LibraryView (OnlineLibrary&, Session&);

    enum class Tab { popular, recent, mine };
    void showTab (Tab);
    void refresh();
    void say (const juce::String&, bool isError = false);

    int getNumPresets() const                       { return (int) presets.size(); }
    const OnlinePreset& getPreset (int row) const   { return presets[(size_t) row]; }
    bool isLoading() const                          { return loading; }
    juce::String getMessage() const                 { return message.getText(); }

    void trySelected();
    void keepSelected();
    void reportSelected();
    void removeSelected();

    juce::TextEditor searchBox;
    juce::ComboBox categoryBox;
    juce::ListBox list;

    /** Applique le preset sur la piste choisie. */
    std::function<void (const Preset&)> onTry;
    /** Demande un texte : titre, question, texte de départ, suite. */
    std::function<void (juce::String, juce::String, juce::String, std::function<void (juce::String)>)> onAskText;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    int getNumRows() override                       { return (int) presets.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    juce::String getNameForRow (int row) override;
    void selectedRowsChanged (int) override         { updateButtons(); }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override   { trySelected(); }
    void returnKeyPressed (int) override            { trySelected(); }
    void listWasScrolled() override;
    void timerCallback() override;

    void load (int page);
    void updateButtons();
    const OnlinePreset* getSelected() const;
    /** Télécharge le preset choisi, prévient s'il règle des plugins VST3, puis appelle la suite. */
    void fetchSelected (std::function<void (Preset)>);
    void confirm (const juce::String& title, const juce::String& text, const juce::String& button, std::function<void()>);

    OnlineLibrary& library;
    Session& session;
    std::vector<OnlinePreset> presets;
    juce::StringArray installed;        // plugins VST3 présents sur ce PC
    Tab tab = Tab::popular;
    int page = 0, request = 0;
    bool more = false, loading = false;
    juce::String problem;               // affiché à la place de la liste
    std::pair<juce::String, Preset> lastFetched;
    int lastRequest = 0;        // deux clics pendant un téléchargement : seul le dernier compte

    juce::TextButton popularButton, recentButton, mineButton, tryButton, keepButton, reportButton, removeButton, retryButton;
    juce::Label message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryView)
};

//==============================================================================
/** La fenêtre de la bibliothèque. Elle reste au-dessus du studio et lui passe lecture et annulation. */
class LibraryWindow  : public juce::DocumentWindow
{
public:
    LibraryWindow (OnlineLibrary&, Session&, juce::Component& main);

    void open();
    LibraryView& getView()      { return *view; }

    void closeButtonPressed() override      { setVisible (false); }
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Component& main;
    LibraryView* view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryWindow)
};

//==============================================================================
/** Partager les effets d'une piste : nom, pseudo, description, catégorie. */
class PublishView  : public juce::Component
{
public:
    PublishView (OnlineLibrary&, const Preset&);

    void publish();
    void paint (juce::Graphics&) override;
    void resized() override;

    juce::TextEditor name, author, description;
    juce::ComboBox category;
    juce::Label note, error;
    std::function<void (juce::String)> onPublished;

private:
    OnlineLibrary& library;
    juce::var effects;
    juce::TextButton publishButton, cancelButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PublishView)
};
