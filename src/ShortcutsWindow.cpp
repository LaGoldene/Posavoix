// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "ShortcutsWindow.h"
#include "Plugins.h"

std::vector<Shortcut> getMouseShortcuts()
{
    const auto move = U ("Se déplacer"), clips = U ("Clips"), tracks = U ("Pistes et effets"), sounds = U ("Panneau « Sons »"), files = U ("Fichiers de Windows");

    return { { move,   U ("Molette"),                          U ("Monter ou descendre dans les pistes") },
             { move,   U ("Maj + molette"),                    U ("Avancer ou reculer dans le morceau") },
             { move,   U ("Ctrl + molette"),                   U ("Zoomer ou dézoomer") },
             { clips,  U ("Tirer un clip"),                    U ("Le déplacer, même vers une autre piste") },
             { clips,  U ("Tirer un bord"),                    U ("Le raccourcir ou le rallonger") },
             { clips,  U ("Tirer un point du haut"),           U ("Faire un fondu") },
             { clips,  U ("Alt en tirant"),                    U ("Couper l'aimant, pour placer librement") },
             { clips,  U ("Clic droit sur un clip"),           U ("Toutes ses actions") },
             { clips,  U ("Clic droit dans le vide"),          U ("Coller ici") },
             { tracks, U ("Double-clic sur un nom"),           U ("Renommer la piste") },
             { tracks, U ("Clic droit près du nom"),           U ("Renommer, changer la couleur, supprimer") },
             { tracks, U ("Double-clic sur un réglage"),       U ("Le remettre comme au départ") },
             { tracks, U ("Molette sur l'égaliseur"),          U ("Sur les points 3 et 4 : élargir ou resserrer la zone") },
             { sounds, U ("Clic sur un son"),                  U ("L'écouter") },
             { sounds, U ("Double-clic sur un son"),           U ("Le poser au curseur") },
             { sounds, U ("Tirer un son"),                     U ("Le poser où tu veux sur les pistes") },
             { files,  U ("Déposer un son"),                   U ("Sur les pistes : l'importer") },
             { files,  U ("Déposer un preset"),                U ("Sur le panneau d'effets : l'importer") } };
}

//==============================================================================
ShortcutsView::ShortcutsView (const std::vector<Shortcut>& keyboard, const std::vector<Shortcut>& mouse)
    : keyboardRows (makeRows (keyboard, true)), mouseRows (makeRows (mouse, false))
{
    fitTo (twoColumnsFrom);
}

void ShortcutsView::Keycaps::paint (juce::Graphics& g)
{
    g.setFont (getFont());
    auto rest = getText();
    auto r = getLocalBounds();

    while (rest.isNotEmpty())
    {
        // « + » et « ou » séparent les touches, et restent de simples mots.
        const auto plus = rest.indexOf (" + "), other = rest.indexOf (U (" ou "));
        const bool isOr = other >= 0 && (plus < 0 || other < plus);
        const auto end = isOr ? other : plus;
        const auto key = end < 0 ? rest : rest.substring (0, end);
        const auto width = juce::jmax (24, juce::GlyphArrangement::getStringWidthInt (getFont(), key) + 14);
        const auto cap = r.removeFromLeft (width).withSizeKeepingCentre (width, 23);
        theme::drawKey (g, cap.toFloat(), theme::raised, false, false, false);
        g.setColour (theme::text);
        g.drawText (key, cap.translated (0, -1), juce::Justification::centred);

        if (end < 0)
            break;

        const juce::String between (isOr ? "ou" : "+");
        g.setColour (theme::dimText);
        g.drawText (between, r.removeFromLeft (isOr ? 28 : 16), juce::Justification::centred);
        rest = rest.substring (end + between.length() + 2);
    }
}

std::unique_ptr<juce::Label> ShortcutsView::makeLabel (std::unique_ptr<juce::Label> label, const juce::String& text, juce::Font font, juce::Colour colour)
{
    label->setText (text, juce::dontSendNotification);
    label->setFont (font);
    label->setColour (juce::Label::textColourId, colour);
    label->setBorderSize ({ 3, 0, 3, 0 });
    label->setMinimumHorizontalScale (1.0f);
    label->setJustificationType (juce::Justification::topLeft);
    label->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*label);
    return label;
}

std::vector<ShortcutsView::Row> ShortcutsView::makeRows (const std::vector<Shortcut>& shortcuts, bool areKeys)
{
    std::vector<Row> rows;
    juce::String group;

    for (auto& s : shortcuts)
    {
        if (s.group != group)
            rows.push_back ({ nullptr, makeLabel (std::make_unique<juce::Label>(), group = s.group, theme::label (17.0f, true), theme::accent) });

        rows.push_back ({ makeLabel (areKeys ? std::unique_ptr<juce::Label> (new Keycaps()) : std::make_unique<juce::Label>(), s.keys, theme::label (15.0f, true), theme::text),
                          makeLabel (std::make_unique<juce::Label>(), s.action, juce::Font (juce::FontOptions (15.5f)), theme::text.darker (0.2f)) });
    }

    return rows;
}

int ShortcutsView::layOut (std::vector<Row>& rows, juce::Rectangle<int> area)
{
    const int keysWidth = 204, top = area.getY();
    int y = top;

    auto heightOf = [] (const juce::Label& label, int width)
    {
        juce::AttributedString text (label.getText());
        text.setFont (label.getFont());
        juce::TextLayout layout;
        layout.createLayout (text, (float) width);
        return juce::roundToInt (std::ceil (layout.getHeight())) + label.getBorderSize().getTopAndBottom();
    };

    for (auto& row : rows)
    {
        if (row.keys == nullptr)
        {
            y += y == top ? 0 : 14;
            row.action->setBounds (area.getX(), y, area.getWidth(), 28);
            y += 28;
            continue;
        }

        const int actionWidth = area.getWidth() - keysWidth;
        const int height = juce::jmax (27, heightOf (*row.keys, keysWidth - 12), heightOf (*row.action, actionWidth));
        row.keys->setBounds (area.getX(), y, keysWidth - 12, height);
        row.action->setBounds (area.getX() + keysWidth, y, actionWidth, height);
        y += height;
    }

    return y;
}

void ShortcutsView::fitTo (int width)
{
    const auto area = juce::Rectangle<int> (width, 0).reduced (24, 0).withY (18).withHeight (1);
    int bottom = 0;

    if (width >= twoColumnsFrom)
    {
        const int column = (area.getWidth() - 32) / 2;
        bottom = juce::jmax (layOut (keyboardRows, area.withWidth (column)), layOut (mouseRows, area.withLeft (area.getRight() - column)));
    }
    else
    {
        bottom = layOut (mouseRows, area.withY (layOut (keyboardRows, area) + 14));
    }

    setSize (width, bottom + 18);
}

void ShortcutsView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);

    // Un trait sous chaque titre, pour séparer les groupes d'un coup d'œil.
    g.setColour (theme::line);

    for (auto rows : { &keyboardRows, &mouseRows })
        for (auto& row : *rows)
            if (row.keys == nullptr)
                g.fillRect (row.action->getBounds().removeFromBottom (1).translated (0, -2));
}

//==============================================================================
namespace
{
    /** Fait défiler la liste quand la fenêtre est trop petite pour elle. */
    class ShortcutsViewport  : public juce::Viewport
    {
    public:
        explicit ShortcutsViewport (ShortcutsView* v) : view (v)
        {
            setViewedComponent (v, true);
            setScrollBarsShown (true, false);
            setScrollBarThickness (10);
        }

        void resized() override
        {
            view->fitTo (getWidth() - getScrollBarThickness());
            juce::Viewport::resized();
        }

    private:
        ShortcutsView* view;
    };
}

ShortcutsWindow::ShortcutsWindow (const std::vector<Shortcut>& keyboard, juce::Component& m)
    : juce::DocumentWindow (U ("Raccourcis"), theme::panel, juce::DocumentWindow::closeButton), main (m), view (new ShortcutsView (keyboard, getMouseShortcuts()))
{
    auto content = std::make_unique<ShortcutsViewport> (view);
    const auto screen = juce::Desktop::getInstance().getDisplays().getDisplayForRect (main.getScreenBounds());
    const auto room = screen != nullptr ? screen->userArea.reduced (20, 40) : juce::Rectangle<int> (1000, 640);
    const int width = juce::jmin (920, room.getWidth());
    content->setSize (width, 100);
    content->setSize (width, juce::jmin (view->getHeight(), room.getHeight()));

    setUsingNativeTitleBar (true);
    setContentOwned (content.release(), true);
    setResizable (true, false);
    setResizeLimits (480, 300, 1400, 2000);
    centreAroundComponent (&main, getWidth(), getHeight());
}

void ShortcutsWindow::open()
{
    if (! isVisible())
    {
        setVisible (true);
        keepAboveStudio (*this, &main);
    }

    toFront (true);
}

bool ShortcutsWindow::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        return setVisible (false), true;

    return main.keyPressed (key);
}
