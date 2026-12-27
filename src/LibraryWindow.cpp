// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "LibraryWindow.h"

namespace
{
    constexpr int rowHeight = 84;

    juce::String getCategoryName (const juce::String& id)
    {
        for (auto& c : OnlineLibrary::getCategories())
            if (id == c.id)
                return U (c.name);

        return {};
    }

    juce::StringArray getPluginNames (const juce::var& effects)
    {
        juce::StringArray names;

        if (auto list = effects.getArray())
            for (auto& e : *list)
                if (e["type"].toString() == "vst3")
                    names.addIfNotAlreadyThere (e["name"].toString());

        return names;
    }

    void prepareEditor (juce::TextEditor& e, const juce::String& hint, int maxLength)
    {
        e.setFont (juce::FontOptions (16.0f));
        e.setIndents (9, 7);
        e.setTextToShowWhenEmpty (hint, theme::dimText);
        e.setInputRestrictions (maxLength);
    }
}

//==============================================================================
LibraryView::LibraryView (OnlineLibrary& l, Session& s) : library (l), session (s)
{
    prepareEditor (searchBox, U ("Chercher un nom, un pseudo, un plugin…"), 60);
    searchBox.onTextChange = [this] { startTimer (350); };       // on attend la fin de la frappe
    searchBox.onReturnKey = [this] { refresh(); };
    searchBox.onEscapeKey = [this] { searchBox.clear(); };
    searchBox.setTitle (U ("Recherche"));

    categoryBox.addItem (U ("Toutes les catégories"), 1);

    for (auto& c : OnlineLibrary::getCategories())
        categoryBox.addItem (U (c.name), categoryBox.getNumItems() + 1);

    categoryBox.setSelectedId (1, juce::dontSendNotification);
    categoryBox.onChange = [this] { refresh(); };
    categoryBox.setTitle (U ("Catégorie"));

    for (auto [button, text, which] : { std::tuple (&popularButton, "Populaires", Tab::popular), std::tuple (&recentButton, "Récents", Tab::recent),
                                        std::tuple (&mineButton, "Les miens", Tab::mine) })
    {
        button->setButtonText (U (text));
        button->setRadioGroupId (1);
        button->setClickingTogglesState (true);
        button->onClick = [this, button = button, which = which] { if (button->getToggleState() && tab != which) showTab (which); };
    }

    popularButton.setToggleState (true, juce::dontSendNotification);

    tryButton.setButtonText (U ("Essayer"));
    tryButton.setTooltip (U ("Applique ce preset sur la piste choisie. Ctrl+Z pour revenir."));
    tryButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    tryButton.setColour (juce::TextButton::textColourOffId, theme::background);
    tryButton.onClick = [this] { trySelected(); };
    keepButton.setButtonText (U ("Garder"));
    keepButton.setTooltip (U ("Range ce preset dans « Mes presets », pour l'avoir même sans internet."));
    keepButton.onClick = [this] { keepSelected(); };
    reportButton.setButtonText (U ("Signaler…"));
    reportButton.setTooltip (U ("Prévenir que ce preset pose problème : insulte, publicité, copie…"));
    reportButton.onClick = [this] { reportSelected(); };
    removeButton.setButtonText (U ("Supprimer…"));
    removeButton.onClick = [this] { removeSelected(); };
    retryButton.setButtonText (U ("Réessayer"));
    retryButton.onClick = [this] { refresh(); };

    list.setModel (this);
    list.setRowHeight (rowHeight);
    list.setTitle (U ("Presets"));
    message.setMinimumHorizontalScale (0.8f);

    for (auto c : std::initializer_list<juce::Component*> { &searchBox, &categoryBox, &popularButton, &recentButton, &mineButton, &list,
                                                            &tryButton, &keepButton, &reportButton, &message })
        addAndMakeVisible (c);

    addChildComponent (removeButton);
    addChildComponent (retryButton);
    updateButtons();
    setSize (720, 600);
}

void LibraryView::resized()
{
    auto r = getLocalBounds().reduced (14);
    auto top = r.removeFromTop (34);
    categoryBox.setBounds (top.removeFromRight (200));
    top.removeFromRight (10);
    searchBox.setBounds (top);
    r.removeFromTop (10);

    auto tabs = r.removeFromTop (30);

    for (auto b : { &popularButton, &recentButton, &mineButton })
    {
        b->setBounds (tabs.removeFromLeft (108));
        tabs.removeFromLeft (8);
    }

    r.removeFromTop (10);
    auto bottom = r.removeFromBottom (34);
    r.removeFromBottom (10);
    list.setBounds (r);
    retryButton.setBounds (r.getCentreX() - 60, r.getCentreY() + 26, 120, 34);

    tryButton.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    keepButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (8);
    reportButton.setBounds (bottom.removeFromRight (110));
    removeButton.setBounds (reportButton.getBounds());
    bottom.removeFromRight (10);
    message.setBounds (bottom);
}

void LibraryView::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());

    if (presets.empty())
    {
        list.setVisible (false);
        theme::drawWell (g, list.getBounds().toFloat());
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (16.0f));

        const auto text = problem.isNotEmpty() ? problem
                        : loading ? U ("Chargement…")
                        : tab == Tab::mine ? U ("Tu n'as encore rien partagé.\nChoisis une piste, puis Presets > Partager en ligne…")
                        : searchBox.isEmpty() && categoryBox.getSelectedId() == 1 ? U ("La bibliothèque est encore vide. Partage le premier preset !")
                        : U ("Aucun preset ne correspond.");
        g.drawFittedText (text, list.getBounds().reduced (30).withTrimmedBottom (retryButton.isVisible() ? 60 : 0), juce::Justification::centred, 3);
    }
}

void LibraryView::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) presets.size()))
        return;

    const auto& p = presets[(size_t) row];
    auto r = juce::Rectangle<int> (width, height).withTrimmedTop (4).withTrimmedBottom (2).reduced (4, 0);

    // Chaque preset est une façade de rack.
    const auto face = r.toFloat();
    const auto base = selected ? theme::raised.brighter (0.08f) : theme::panel;
    g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.06f), face.getY(), base.darker (0.18f), face.getBottom()));
    g.fillRoundedRectangle (face, 3.5f);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRect (face.getX() + 3.0f, face.getY(), face.getWidth() - 6.0f, 1.0f);
    g.setColour (selected ? theme::accent : theme::line);
    g.fillRect (r.withWidth (3).reduced (0, 6));

    if (selected)
        g.drawRoundedRectangle (face.reduced (0.75f), 3.5f, 1.5f);

    r.reduce (14, 8);
    auto first = r.removeFromTop (22);
    g.setFont (juce::FontOptions (14.5f));
    g.setColour (p.hidden ? theme::solo : theme::dimText);
    g.drawText (p.hidden ? U ("Masqué : en attente de vérification")
                         : juce::String (p.downloads) + (p.downloads > 1 ? U (" téléchargements") : U (" téléchargement")),
                first.removeFromRight (p.hidden ? 230 : 130), juce::Justification::centredRight);

    juce::AttributedString title;
    title.setWordWrap (juce::AttributedString::none);
    title.setJustification (juce::Justification::centredLeft);
    title.append (p.name, theme::label (18.0f, true), theme::text);
    title.append (U ("   par ") + p.author + U ("  ·  ") + getCategoryName (p.category), juce::FontOptions (14.5f), theme::dimText);
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (first);
        title.draw (g, first.toFloat());
    }

    g.setColour (theme::text.withAlpha (0.85f));
    g.setFont (juce::FontOptions (15.5f));
    g.drawText (p.description, r.removeFromTop (20), juce::Justification::centredLeft);

    juce::StringArray missing;

    for (auto& plugin : p.plugins)
        if (! installed.contains (plugin, true))
            missing.addIfNotAlreadyThere (plugin);

    g.setFont (juce::FontOptions (14.5f));
    g.setColour (missing.isEmpty() ? theme::accent.withAlpha (0.8f) : theme::solo);
    g.drawText (missing.isEmpty() ? p.effects.joinIntoString (U ("  ›  "))
                                  : U ("Plugin absent de ce PC : ") + missing.joinIntoString (", "), r.removeFromTop (20), juce::Justification::centredLeft);
}

juce::String LibraryView::getNameForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) presets.size()))
        return {};

    const auto& p = presets[(size_t) row];
    return p.name + U (", par ") + p.author + ". " + p.description + ". " + p.effects.joinIntoString (", ");
}

//==============================================================================
void LibraryView::showTab (Tab t)
{
    tab = t;

    for (auto [button, which] : { std::pair (&popularButton, Tab::popular), std::pair (&recentButton, Tab::recent), std::pair (&mineButton, Tab::mine) })
        button->setToggleState (which == t, juce::dontSendNotification);

    searchBox.setEnabled (t != Tab::mine);
    categoryBox.setEnabled (t != Tab::mine);
    refresh();
}

void LibraryView::timerCallback()
{
    refresh();
}

void LibraryView::refresh()
{
    stopTimer();
    installed.clear();

    for (auto& p : session.plugins.getEffects())
        installed.add (p.name);

    say ({});
    load (0);
}

void LibraryView::load (int wantedPage)
{
    loading = true;
    problem.clear();
    retryButton.setVisible (false);
    repaint();

    // Seule la réponse à la dernière demande compte : une recherche lente ne remplace pas la suivante.
    auto show = [safe = juce::Component::SafePointer<LibraryView> (this), wantedPage, number = ++request] (juce::Result r, OnlineLibrary::Page result)
    {
        if (safe == nullptr || number != safe->request)
            return;

        safe->loading = false;

        if (r.failed())
        {
            if (wantedPage > 0)
                return safe->say (r.getErrorMessage(), true);

            safe->problem = r.getErrorMessage();
            safe->retryButton.setVisible (true);
        }

        const auto selected = wantedPage == 0 ? juce::String() : safe->getSelected() != nullptr ? safe->getSelected()->id : juce::String();

        if (wantedPage == 0)
            safe->presets.clear();

        for (auto& p : result.presets)
            if (std::none_of (safe->presets.begin(), safe->presets.end(), [&p] (auto& known) { return known.id == p.id; }))
                safe->presets.push_back (p);

        safe->page = wantedPage;
        safe->more = result.more;
        safe->list.setVisible (! safe->presets.empty());
        safe->list.updateContent();

        if (wantedPage == 0)
        {
            safe->list.deselectAllRows();
            safe->list.scrollToEnsureRowIsOnscreen (0);
        }

        safe->updateButtons();
        safe->repaint();
        safe->list.repaint();
        safe->listWasScrolled();
    };

    if (tab == Tab::mine)
        return library.getMine (show);

    const auto category = categoryBox.getSelectedId() - 2;
    library.search (searchBox.getText().trim(), category >= 0 ? OnlineLibrary::getCategories()[(size_t) category].id : "", tab == Tab::recent, wantedPage, show);
}

void LibraryView::listWasScrolled()
{
    const auto lastVisible = (list.getViewport()->getViewPositionY() + list.getHeight()) / rowHeight;

    if (more && ! loading && lastVisible >= getNumRows() - 3)
        load (page + 1);
}

//==============================================================================
const OnlinePreset* LibraryView::getSelected() const
{
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, (int) presets.size()) ? &presets[(size_t) row] : nullptr;
}

void LibraryView::updateButtons()
{
    const auto selected = getSelected();

    for (auto b : { &tryButton, &keepButton, &reportButton, &removeButton })
        b->setEnabled (selected != nullptr && ! (selected->hidden && b != &removeButton));      // un preset masqué ne se télécharge plus

    reportButton.setVisible (tab != Tab::mine);
    removeButton.setVisible (tab == Tab::mine);
}

void LibraryView::say (const juce::String& text, bool isError)
{
    message.setColour (juce::Label::textColourId, isError ? theme::record : theme::accent);
    message.setText (text, juce::dontSendNotification);
    message.setTooltip (text);
}

void LibraryView::confirm (const juce::String& title, const juce::String& text, const juce::String& button, std::function<void()> next)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, title, text, button, U ("Annuler"), this),
                                  [next, safe = juce::Component::SafePointer<LibraryView> (this)] (int result) { if (result == 1 && safe != nullptr) next(); });
}

void LibraryView::fetchSelected (std::function<void (Preset)> next)
{
    const auto selected = getSelected();

    if (selected == nullptr || selected->hidden)
        return;

    if (lastFetched.first == selected->id)
        return next (lastFetched.second);

    say (U ("Téléchargement…"));
    library.download (selected->id, [safe = juce::Component::SafePointer<LibraryView> (this), next, id = selected->id, request = ++lastRequest] (juce::Result r, Preset preset)
    {
        if (safe == nullptr || request != safe->lastRequest)
            return;

        if (r.failed())
            return safe->say (r.getErrorMessage(), true);

        safe->say ({});
        auto accept = [safe, next, id, preset]
        {
            safe->lastFetched = { id, preset };
            next (preset);
        };

        // Les réglages d'un effet du studio sont de simples nombres. Ceux d'un plugin sont lus par le plugin lui-même.
        const auto plugins = getPluginNames (preset.effects);

        if (plugins.isEmpty())
            return accept();

        safe->confirm (U ("Réglages pour un plugin"),
                       U ("Ce preset contient des réglages pour : ") + plugins.joinIntoString (", ")
                         + U (".\n\nIls viennent d'une personne que tu ne connais pas, et le studio ne peut pas les vérifier : seul le plugin sait les lire."
                              " Continue si tu fais confiance à l'auteur."), U ("Continuer"), accept);
    });
}

void LibraryView::trySelected()
{
    fetchSelected ([this] (Preset p) { if (onTry) onTry (p); });
}

void LibraryView::keepSelected()
{
    fetchSelected ([this] (Preset p)
    {
        const auto r = session.presets.add (p);
        say (r.failed() ? r.getErrorMessage() : U ("Rangé dans Mes presets : ") + p.name, r.failed());
    });
}

void LibraryView::reportSelected()
{
    const auto selected = getSelected();

    if (selected == nullptr || ! onAskText)
        return;

    onAskText (U ("Signaler « ") + selected->name + U (" »"), U ("Qu'est-ce qui ne va pas ? (insulte, publicité, copie…)"), {},
               [safe = juce::Component::SafePointer<LibraryView> (this), id = selected->id] (juce::String reason)
    {
        if (safe != nullptr)
            safe->library.report (id, reason, [safe] (juce::Result r)
            {
                if (safe != nullptr)
                    safe->say (r.failed() ? r.getErrorMessage() : U ("Merci, c'est signalé."), r.failed());
            });
    });
}

void LibraryView::removeSelected()
{
    const auto selected = getSelected();

    if (selected == nullptr)
        return;

    confirm (U ("Supprimer de la bibliothèque"), U ("Supprimer « ") + selected->name + U (" » de la bibliothèque en ligne ? Les personnes qui l'ont déjà gardé le gardent."),
             U ("Supprimer"), [this, id = selected->id]
    {
        library.remove (id, [safe = juce::Component::SafePointer<LibraryView> (this)] (juce::Result r)
        {
            if (safe == nullptr)
                return;

            if (r.wasOk())
                safe->refresh();

            safe->say (r.failed() ? r.getErrorMessage() : U ("Preset supprimé de la bibliothèque."), r.failed());
        });
    });
}

//==============================================================================
LibraryWindow::LibraryWindow (OnlineLibrary& library, Session& session, juce::Component& m)
    : juce::DocumentWindow (U ("Bibliothèque de presets"), theme::panel, juce::DocumentWindow::closeButton), main (m), view (new LibraryView (library, session))
{
    setUsingNativeTitleBar (true);
    setContentOwned (view, true);
    setResizable (true, false);
    setResizeLimits (560, 400, 2000, 2000);
    centreAroundComponent (&main, getWidth(), getHeight());
}

void LibraryWindow::open()
{
    if (! isVisible())
    {
        setVisible (true);
        keepAboveStudio (*this, &main);
        view->refresh();
    }

    toFront (true);
    view->searchBox.grabKeyboardFocus();
}

bool LibraryWindow::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        return setVisible (false), true;

    // Écouter, puis annuler un essai, sans quitter la bibliothèque.
    for (auto& k : { juce::KeyPress (juce::KeyPress::spaceKey), juce::KeyPress (juce::KeyPress::homeKey),
                     juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0), juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0) })
        if (key == k)
            return main.keyPressed (key);

    return false;
}

//==============================================================================
PublishView::PublishView (OnlineLibrary& l, const Preset& preset) : library (l), effects (preset.effects)
{
    prepareEditor (name, U ("Nom du preset"), 60);
    prepareEditor (author, U ("Ton pseudo (pas ton vrai nom)"), 30);
    prepareEditor (description, U ("Pour quelle voix, quel style ?"), 160);
    name.setText (preset.name, false);
    author.setText (library.getAuthor(), false);
    name.setTitle (U ("Nom"));
    author.setTitle (U ("Pseudo"));
    description.setTitle (U ("Description"));
    category.setTitle (U ("Catégorie"));
    category.setTextWhenNothingSelected (U ("Choisis une catégorie"));

    for (auto& c : OnlineLibrary::getCategories())
        category.addItem (U (c.name), category.getNumItems() + 1);

    const auto plugins = getPluginNames (effects);
    note.setText (plugins.isEmpty() ? U ("Tout le monde pourra voir et utiliser ce preset. Seuls les réglages des effets partent en ligne, jamais ta voix ni ton projet.")
                                    : U ("Tout le monde pourra voir et utiliser ce preset. Les réglages de ") + plugins.joinIntoString (", ")
                                        + U (" partent tels quels : certains plugins y écrivent le nom de tes fichiers."), juce::dontSendNotification);
    note.setColour (juce::Label::textColourId, plugins.isEmpty() ? theme::dimText : theme::solo);
    note.setFont (juce::FontOptions (15.5f));
    note.setJustificationType (juce::Justification::topLeft);
    note.setMinimumHorizontalScale (1.0f);
    error.setColour (juce::Label::textColourId, theme::record);
    error.setFont (juce::FontOptions (15.5f));

    publishButton.setButtonText (U ("Partager"));
    publishButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    publishButton.setColour (juce::TextButton::textColourOffId, theme::background);
    publishButton.onClick = [this] { publish(); };
    cancelButton.setButtonText (U ("Annuler"));
    cancelButton.onClick = [this]
    {
        if (auto w = findParentComponentOfClass<juce::DialogWindow>())
            w->exitModalState (0);
    };

    for (auto c : std::initializer_list<juce::Component*> { &name, &author, &description, &category, &note, &error, &publishButton, &cancelButton })
        addAndMakeVisible (c);

    setSize (460, 356);
}

void PublishView::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (15.5f));

    for (auto [component, text] : { std::pair<juce::Component*, const char*> (&name, "Nom"), { &author, "Pseudo" }, { &description, "Description" }, { &category, "Catégorie" } })
        g.drawText (U (text), component->getBounds().withX (18).withWidth (100), juce::Justification::centredLeft);
}

void PublishView::resized()
{
    auto r = getLocalBounds().reduced (18);

    for (auto c : std::initializer_list<juce::Component*> { &name, &author, &description, &category })
    {
        c->setBounds (r.removeFromTop (34).withTrimmedLeft (100));
        r.removeFromTop (8);
    }

    auto buttons = r.removeFromBottom (34);
    publishButton.setBounds (buttons.removeFromRight (110));
    buttons.removeFromRight (8);
    cancelButton.setBounds (buttons.removeFromRight (100));
    r.removeFromBottom (8);
    error.setBounds (r.removeFromBottom (40));
    note.setBounds (r);
}

void PublishView::publish()
{
    const auto chosen = category.getSelectedId() - 1;
    const auto problem = name.getText().trim().isEmpty() ? U ("Donne un nom au preset.")
                       : author.getText().trim().length() < 2 ? U ("Choisis un pseudo d'au moins deux lettres.")
                       : chosen < 0 ? U ("Choisis une catégorie.") : juce::String();
    error.setText (problem, juce::dontSendNotification);

    if (problem.isNotEmpty())
        return;

    publishButton.setEnabled (false);
    library.publish ({ name.getText(), description.getText(), effects, {} }, author.getText(), OnlineLibrary::getCategories()[(size_t) chosen].id,
                     [safe = juce::Component::SafePointer<PublishView> (this)] (juce::Result r, juce::String text)
    {
        if (safe == nullptr)
            return;

        safe->publishButton.setEnabled (true);

        if (r.failed())
            return safe->error.setText (r.getErrorMessage(), juce::dontSendNotification);

        const auto published = safe->onPublished;

        if (auto w = safe->findParentComponentOfClass<juce::DialogWindow>())
            w->exitModalState (1);

        if (published)
            published (text);
    });
}
