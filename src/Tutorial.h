// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "ArrangeView.h"
#include "EffectsPanel.h"

//==============================================================================
/** Un texte sur plusieurs lignes. Ce qui est entre « guillemets » (le nom d'un bouton) ressort en clair. */
class GuideText  : public juce::Component
{
public:
    void setText (const juce::String&, float size, bool bold, juce::Colour);
    int getHeightFor (int width) const;
    void paint (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::AttributedString text;
};

//==============================================================================
/** Le tutoriel : un panneau à droite du studio, qui montre une étape à la fois.

    Il entoure le vrai bouton à cliquer et coche lui-même ce qui est fait. Il ne clique jamais à la place
    de la personne et ne touche à aucun projet : la seule chose qu'il sait faire est d'en demander un neuf.
    Il ne prend ni la souris ni le clavier, donc le studio marche pareil quand il est ouvert.
*/
class TutorialPanel  : public juce::Component
{
public:
    /** Ce que le tutoriel regarde et montre dans le studio. */
    struct Studio
    {
        Session& session;
        ArrangeView& arrange;
        EffectsPanel& effects;
        LevelMeter& inputMeter;
        const juce::String& libraryAddress;
        const juce::File& projectsFolder;
        juce::Component &inputList, &audioButton, &importButton, &toStart, &play, &record, &undo, &exportButton;
    };

    struct Action
    {
        juce::String text;
        bool done = false;
        bool operator== (const Action& o) const     { return text == o.text && done == o.done; }
    };

    /** Tout ce qui est affiché à un instant donné. */
    struct Content
    {
        juce::String heading, title, intro, note, back, next;
        std::vector<Action> actions;
        bool warning = false;       // la remarque signale un problème
        bool plainList = false;     // une simple liste, sans rien à cocher
        juce::Component* target = nullptr;

        bool isComplete() const;
        bool operator== (const Content&) const;
    };

    enum class Page { closed, offer, resume, steps, end };
    enum Step { micStep, musicStep, recordStep, listenStep, presetStep, effectStep, undoStep, exportStep, numSteps };

    explicit TutorialPanel (Studio);

    /** Au lancement : se propose la première fois, ou reprend un tutoriel laissé en plein milieu. */
    void offer();
    void open();
    void close();
    bool isOpen() const                     { return page != Page::closed; }
    /** À appeler régulièrement : regarde ce qui vient d'être fait. */
    void update();
    void songExported (const juce::File&);
    /** Le projet que le studio vient de créer tout seul au premier lancement : on peut s'en servir tant qu'il est vide. */
    void setFreshProject (const juce::File& f)      { freshProject = f; }

    void goToStep (int);
    Page getPage() const                    { return page; }
    int getStep() const                     { return step; }
    const Content& getContent() const       { return shown; }
    juce::Component& getMarker()            { return marker; }
    /** Vrai si tout le texte tient sans faire défiler. */
    bool fits() const                       { return body.getHeight() <= viewport.getHeight(); }

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onOpenOrClose;
    /** Crée un projet neuf puis appelle la suite. Rien ne se passe si la personne annule. */
    std::function<void (std::function<void()>)> onNewProject;
    std::function<void (juce::File, std::function<void()>)> onOpenProject;
    std::function<void (juce::String)> onMessage;

    juce::TextButton backButton, nextButton;
    CrossButton closeButton;

    static constexpr int preferredWidth = 304;
    /** « Mon premier morceau », ou « Mon premier morceau 2 » si le premier existe déjà. */
    static juce::String getFreeProjectName (const juce::File& projectsFolder);

private:
    struct Marker  : public juce::Component
    {
        Marker()    { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics&) override;
    };

    struct ActionRow  : public juce::Component
    {
        ActionRow()                         { addAndMakeVisible (text); }
        void paint (juce::Graphics&) override;
        void resized() override             { text.setBounds (getLocalBounds().withTrimmedLeft (textLeft).withTrimmedRight (10).reduced (0, 8)); }
        int getHeightFor (int width) const  { return juce::jmax (38, text.getHeightFor (width - textLeft - 10) + 16); }

        static constexpr int textLeft = 40;
        GuideText text;
        int number = 1;
        bool done = false, current = false, plain = false;
    };

    void begin();
    void setPage (Page);
    void back();
    void next();
    void watch();
    Content makeContent() const;
    Content makeStepContent() const;
    void show (const Content&);
    void layoutBody();
    void moveMarker();

    bool isElsewhere() const;       // un autre projet que celui du tutoriel est ouvert
    bool isProjectBlank() const;
    te::AudioTrack* findTrack (te::EditItemID) const;
    te::AudioTrack* getVoiceTrack() const;
    bool hasTake() const;
    juce::PropertiesFile& settings() const;

    Studio studio;
    Session& session;
    Page page = Page::closed;
    int step = 0;
    juce::File tutorialProject, freshProject, song;

    // Ce qui a été vu depuis le début de l'étape.
    juce::uint32 stepStarted = 0;
    int loudTicks = 0, chainAtStart = 0;
    bool wentToStart = false, played = false, undone = false;
    juce::Array<te::EditItemID> busyAtStart;

    // La prise de voix.
    te::EditItemID takeTrack;
    bool wasRecording = false, quietTake = false;
    float takeLevel = -100.0f;

    Content shown;
    GuideText title, intro, note;
    juce::OwnedArray<ActionRow> rows;
    juce::Component body;
    juce::Viewport viewport;
    Marker marker;
    juce::Component* lastTarget = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TutorialPanel)
};
