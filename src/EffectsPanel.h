// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Session.h"

class EffectCard;

/** Petite croix pour fermer ou enlever. */
class CrossButton  : public juce::Button
{
public:
    explicit CrossButton (const juce::String& tooltip);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

//==============================================================================
/** Le panneau du bas : les effets de la piste choisie, de gauche à droite dans l'ordre où le son les traverse. */
class EffectsPanel  : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer,
                      private te::ValueTreeAllEventListener,
                      private juce::AsyncUpdater
{
public:
    explicit EffectsPanel (Session&);
    ~EffectsPanel() override;

    /** Change de piste. nullptr quand aucune piste n'est choisie ou que le projet se ferme. */
    void setTrack (te::AudioTrack*);
    int getNumCards() const                 { return cards.size(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

    // Un preset reçu peut être déposé ici depuis l'explorateur.
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override    { setDropping (true); }
    void fileDragExit (const juce::StringArray&) override               { setDropping (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

    void applyPreset (const Preset&);
    void saveAsPreset (const juce::String& name);
    void importPreset (const juce::File&);
    void scanPlugins (const juce::FileSearchPath&);
    juce::PopupMenu makeAddMenu();
    juce::PopupMenu makePresetMenu();
    juce::Component& getAddButton()         { return addButton; }
    juce::Component& getPresetButton()      { return presetButton; }

    std::function<void()> onClose;
    std::function<void (juce::String text, bool isError)> onMessage;
    std::function<void()> onShowLibrary;
    /** Partage en ligne : le nom proposé et les effets de la piste. */
    std::function<void (const Preset&)> onPublish;
    /** Demande un nom : titre, question, texte de départ, suite. */
    std::function<void (juce::String, juce::String, juce::String, std::function<void (juce::String)>)> onAskName;

    static constexpr int preferredHeight = 238;

private:
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;

    void rebuild();
    void layoutCards();
    void addAndShow (std::function<te::Plugin* (te::AudioTrack&)>);
    void timerCallback() override;
    void setDropping (bool);
    void say (const juce::String& text, bool isError = false)   { if (onMessage) onMessage (text, isError); }

    Session& session;
    te::AudioTrack::Ptr track;
    juce::ValueTree trackState;
    juce::TextButton addButton, presetButton;
    CrossButton closeButton;
    juce::Viewport viewport;
    juce::Component row;
    juce::OwnedArray<EffectCard> cards;
    bool needsRebuild = false, dropping = false;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsPanel)
};
