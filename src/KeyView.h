// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Preview.h"
#include "Session.h"
#include "Tutorial.h"

/** Ce que Posavoix dit de la tonalité du projet, en mots simples. */
struct KeyStatus
{
    juce::String name;          // « La mineur », ou ce qui en tient lieu
    juce::String certainty;     // « Sûr », « Probable », « À vérifier »…
    juce::String explanation;
    juce::Colour colour;
    bool isKnown = false;       // l'autotune peut s'en servir
    bool operator== (const KeyStatus& o) const  { return name == o.name && certainty == o.certainty && explanation == o.explanation; }

    /** À cet instant du projet. */
    static KeyStatus get (const Session&, double time);
};

//==============================================================================
/** La tonalité dans l'afficheur du haut. Un clic ouvre les détails. */
class KeyDisplay  : public juce::Button
{
public:
    KeyDisplay();
    void show (const KeyStatus&);
    const KeyStatus& getShown() const       { return shown; }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    KeyStatus shown;
};

//==============================================================================
/** Une octave de piano : les notes de la tonalité y sont allumées. Un clic choisit la note principale. */
class KeyPiano  : public juce::Component
{
public:
    void show (std::optional<MusicalKey>, bool isCertain);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override       { setHovered (-1); }
    juce::Rectangle<float> getNoteArea (int note) const;
    std::function<void (int note)> onNote;

private:
    int getNoteAt (juce::Point<float>) const;
    void setHovered (int);
    std::optional<MusicalKey> key;
    bool certain = true;
    int hovered = -1;
};

//==============================================================================
/** La bulle de la tonalité : le résultat, les autres possibilités, le choix à la main et les changements en cours de morceau. */
class KeyView  : public juce::Component,
                 private juce::Timer
{
public:
    KeyView (Session&, PreviewPlayer&);
    ~KeyView() override;

    void refresh();
    /** Choisit la tonalité du passage affiché. */
    void choose (MusicalKey);
    /** Prépare un changement de tonalité au curseur : la prochaine tonalité choisie commencera là. */
    void addChangeAtPlayhead();
    void selectStep (int);
    void removeStep();
    void listen (MusicalKey);
    void analyse();

    /** Les sons du projet assez longs pour être analysés : le nom à montrer et le fichier. */
    static std::vector<std::pair<juce::String, juce::File>> getSources (const Session&);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<bool (const juce::KeyPress&)> onKey;      // les raccourcis du studio marchent aussi ici
    juce::TextButton majorButton, minorButton, listenButton, addButton, removeButton, analyseButton, backButton, applyButton;
    KeyPiano piano;

    static constexpr int preferredWidth = 420;

private:
    struct Proposal  : public juce::Component
    {
        Proposal();
        void paint (juce::Graphics&) override;
        void resized() override;
        MusicalKey key;
        float chance = 0.0f;
        bool chosen = false;
        juce::TextButton listen, choose;
    };

    void timerCallback() override;
    void layOut();
    juce::String describeState() const;
    double getShownTime() const;

    Session& session;
    PreviewPlayer& player;
    KeyStatus status;
    double editTime = -1.0;             // début du passage choisi, -1 : celui du curseur
    double pendingTime = -1.0;          // début d'un changement pas encore choisi
    bool minorMode = true;
    juce::String lastState;
    GuideText explanation;
    juce::OwnedArray<Proposal> proposals;
    juce::OwnedArray<juce::TextButton> steps;
    std::vector<std::pair<juce::String, juce::File>> sources;
    juce::ComboBox sourceList;
    juce::Label autotuneText;
    juce::Rectangle<int> screen, stepsTitle, sourceTitle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyView)
};
