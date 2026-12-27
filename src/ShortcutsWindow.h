// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"

/** Un raccourci : ce qu'on lit dans la liste et, pour le clavier, les touches et ce qu'elles font. */
struct Shortcut
{
    juce::String group, keys, action;
    std::vector<juce::KeyPress> presses {};
    std::function<void()> run {};
};

/** Les gestes à la souris, dans l'ordre de la liste. */
std::vector<Shortcut> getMouseShortcuts();

//==============================================================================
/** La liste : clavier à gauche, souris à droite, ou l'un sous l'autre si la fenêtre est étroite. */
class ShortcutsView  : public juce::Component
{
public:
    ShortcutsView (const std::vector<Shortcut>& keyboard, const std::vector<Shortcut>& mouse);

    /** Range tout dans cette largeur et prend la hauteur qu'il faut. */
    void fitTo (int width);
    void paint (juce::Graphics&) override;

    static constexpr int twoColumnsFrom = 860;

private:
    struct Row
    {
        std::unique_ptr<juce::Label> keys, action;      // sans touches : le titre d'un groupe
    };

    /** Des touches de clavier dessinées, comme « Ctrl + Z ». */
    struct Keycaps  : public juce::Label
    {
        using juce::Label::Label;
        void paint (juce::Graphics&) override;
    };

    std::vector<Row> makeRows (const std::vector<Shortcut>&, bool areKeys);
    std::unique_ptr<juce::Label> makeLabel (std::unique_ptr<juce::Label>, const juce::String&, juce::Font, juce::Colour);
    static int layOut (std::vector<Row>&, juce::Rectangle<int>);

    std::vector<Row> keyboardRows, mouseRows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShortcutsView)
};

//==============================================================================
/** La fenêtre des raccourcis. Elle reste au-dessus du studio, et les touches y marchent aussi : on peut lire et essayer. */
class ShortcutsWindow  : public juce::DocumentWindow
{
public:
    ShortcutsWindow (const std::vector<Shortcut>& keyboard, juce::Component& main);

    void open();
    ShortcutsView& getView()                { return *view; }

    void closeButtonPressed() override      { setVisible (false); }
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Component& main;
    ShortcutsView* view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShortcutsWindow)
};
