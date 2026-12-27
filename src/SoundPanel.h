// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "EffectsPanel.h"
#include "Preview.h"
#include "SoundLibrary.h"

//==============================================================================
/** Le panneau « Sons » : chercher un bruitage, l'écouter d'un clic, puis le poser sur le morceau. */
class SoundPanel  : public juce::Component,
                    private juce::ListBoxModel,
                    private juce::Timer
{
public:
    SoundPanel (Session&, PreviewPlayer&, juce::PropertiesFile&);

    void setSearch (const juce::String&);
    /** « » : tous, « favoris », ou l'identifiant d'une catégorie. */
    void setCategory (const juce::String&);
    const std::vector<const Sound*>& getShown() const       { return shown; }
    void select (int row, bool andListen);
    const Sound* getSelected() const;
    void listen (const Sound&);
    void toggleFavourite (const Sound&);
    bool isFavourite (const Sound& s) const                 { return favourites.contains (s.id); }
    void focusSearch()                                      { search.grabKeyboardFocus(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Pose le son choisi au curseur. */
    std::function<void (const Sound&)> onAdd;
    std::function<void()> onClose;
    std::function<void (juce::String)> onMessage;

    juce::TextButton addButton, listenButton;
    CrossButton closeButton;

    static constexpr int preferredWidth = 326;

private:
    /** La liste laisse passer toutes les touches du studio, sauf les flèches et Entrée. */
    struct List  : public juce::ListBox
    {
        bool keyPressed (const juce::KeyPress&) override;
        std::function<void()> onArrow;
    };

    struct Row;
    struct Wave  : public juce::Component
    {
        explicit Wave (SoundPanel& p) : panel (p) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        SoundPanel& panel;
    };

    int getNumRows() override                               { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override                 { refreshSelection(); }
    void returnKeyPressed (int) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getTooltipForRow (int) override;
    juce::String getNameForRow (int) override;

    void timerCallback() override;
    void refresh();
    void refreshSelection();

    Session& session;
    PreviewPlayer& player;
    juce::PropertiesFile& settings;
    std::vector<const Sound*> shown;
    juce::StringArray favourites;
    juce::String category, playingId;
    double shownPosition = -1.0;

    juce::TextEditor search;
    juce::OwnedArray<juce::TextButton> chips;
    juce::StringArray chipCategories;
    List list;
    Wave wave { *this };
    juce::Label name, details, volumeTitle;
    juce::Slider volume;
    juce::Rectangle<int> footer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundPanel)
};
