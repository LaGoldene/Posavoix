// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "ProjectTempo.h"
#include "Session.h"
#include "Tutorial.h"

/** Ce que Posavoix dit du BPM du projet, en mots simples. */
struct TempoStatus
{
    juce::String bpm;           // « 142 »
    juce::String certainty;     // « Sûr », « À vérifier », « Choisi par toi »…
    juce::String explanation;
    juce::Colour colour;
    bool operator== (const TempoStatus& o) const    { return bpm == o.bpm && certainty == o.certainty && explanation == o.explanation; }

    static TempoStatus get (const Session&);
};

//==============================================================================
/** Le BPM dans l'afficheur du haut. Un clic ouvre les détails. */
class TempoDisplay  : public juce::Button
{
public:
    TempoDisplay();
    void show (const TempoStatus&);
    const TempoStatus& getShown() const     { return shown; }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    TempoStatus shown;
};

//==============================================================================
/** La bulle du BPM : le corriger à la main, le doubler, taper le rythme, ou le chercher dans le beat. */
class TempoView  : public juce::Component,
                   private juce::Timer
{
public:
    explicit TempoView (Session&);
    ~TempoView() override;

    void refresh();
    void choose (double bpm);
    /** Un coup donné en rythme. Le BPM est appliqué quand les coups s'arrêtent. */
    void tap (double seconds);
    /** Écoute le plus long son importé. */
    void search();

    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<bool (const juce::KeyPress&)> onKey;      // les raccourcis du studio marchent aussi ici
    juce::Label number;
    juce::TextButton halfButton, doubleButton, tapButton, searchButton, backButton;

    static constexpr int preferredWidth = 340;

private:
    void timerCallback() override;
    void finishTapping();
    void layOut();

    Session& session;
    TempoStatus status;
    juce::String lastState;
    GuideText explanation;
    std::vector<double> taps;
    juce::Rectangle<int> screen;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoView)
};
