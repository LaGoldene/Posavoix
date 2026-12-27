// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "SoundPanel.h"

namespace
{
    const juce::Identifier favouritesProp ("studioSonsFavoris"), volumeProp ("studioSonsVolume");
    constexpr int starWidth = 30, headerHeight = 40;

    juce::String formatLength (double seconds)
    {
        return (seconds < 10.0 ? juce::String (seconds, 1).replaceCharacter ('.', ',') : juce::String (juce::roundToInt (seconds))) + " s";
    }

    void drawShape (juce::Graphics& g, const std::vector<float>& shape, juce::Rectangle<float> area, float played, juce::Colour colour, juce::Colour playedColour)
    {
        const auto step = area.getWidth() / (float) shape.size();

        for (size_t i = 0; i < shape.size(); ++i)
        {
            const auto h = juce::jmax (1.0f, shape[i] * area.getHeight());
            g.setColour (((float) i + 0.5f) / (float) shape.size() < played ? playedColour : colour);
            g.fillRect (area.getX() + (float) i * step, area.getCentreY() - h * 0.5f, juce::jmax (1.0f, step - 1.0f), h);
        }
    }

    juce::Path makeStar (juce::Point<float> centre, float radius)
    {
        juce::Path p;
        p.addStar (centre, 5, radius * 0.45f, radius);
        return p;
    }
}

//==============================================================================
bool SoundPanel::List::keyPressed (const juce::KeyPress& key)
{
    using K = juce::KeyPress;

    if (! key.isKeyCode (K::upKey) && ! key.isKeyCode (K::downKey) && ! key.isKeyCode (K::pageUpKey) && ! key.isKeyCode (K::pageDownKey) && ! key.isKeyCode (K::returnKey))
        return false;

    const bool used = juce::ListBox::keyPressed (key);

    if (! key.isKeyCode (K::returnKey) && onArrow)
        onArrow();

    return used;
}

//==============================================================================
SoundPanel::SoundPanel (Session& s, PreviewPlayer& p, juce::PropertiesFile& f)
    : closeButton (U ("Fermer les sons (B)")), session (s), player (p), settings (f)
{
    favourites = juce::StringArray::fromTokens (settings.getValue (favouritesProp), ",", {});
    favourites.removeEmptyStrings();

    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    search.setTextToShowWhenEmpty (U ("Chercher : montée, clap, pluie…"), theme::dimText);
    search.setFont (juce::FontOptions (16.0f));
    search.setIndents (8, 5);
    search.setTitle (U ("Chercher un son"));
    search.onTextChange = [this] { refresh(); };
    search.onEscapeKey = [this] { if (search.isEmpty()) list.grabKeyboardFocus(); else search.clear(); };
    search.onReturnKey = [this] { if (! shown.empty()) { select (0, true); list.grabKeyboardFocus(); } };
    addAndMakeVisible (search);

    auto addChip = [this] (const juce::String& id, const juce::String& text)
    {
        auto& b = *chips.add (new juce::TextButton (text));
        chipCategories.add (id);
        b.setWantsKeyboardFocus (false);
        b.setMouseClickGrabsKeyboardFocus (false);
        b.onClick = [this, id] { setCategory (id); };
        addAndMakeVisible (b);
    };

    addChip ({}, U ("Tous"));
    addChip ("favoris", U ("Favoris"));

    for (auto& c : SoundLibrary::getCategories())
        addChip (c.id, c.name);

    list.setModel (this);
    list.setRowHeight (34);
    list.setTitle (U ("Sons"));
    list.onArrow = [this] { if (auto sound = getSelected()) listen (*sound); };
    addAndMakeVisible (list);

    name.setFont (theme::label (17.0f, true));
    name.setBorderSize ({});
    name.setMinimumHorizontalScale (0.8f);
    details.setFont (juce::FontOptions (14.5f));
    details.setColour (juce::Label::textColourId, theme::dimText);
    details.setBorderSize ({});
    volumeTitle.setText (U ("Volume d'écoute"), juce::dontSendNotification);
    volumeTitle.setFont (juce::FontOptions (14.5f));
    volumeTitle.setColour (juce::Label::textColourId, theme::dimText);
    volumeTitle.setBorderSize ({});

    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    volume.setRange (-40.0, 0.0, 0.5);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setPopupDisplayEnabled (true, true, nullptr);
    volume.setWantsKeyboardFocus (false);
    volume.setTextValueSuffix (" dB");
    volume.setTitle (U ("Volume d'écoute"));
    volume.setTooltip (U ("Seulement pour écouter ici : ne change pas le volume du son dans ton morceau"));
    volume.onValueChange = [this] { player.setVolumeDb ((float) volume.getValue()); settings.setValue (volumeProp, volume.getValue()); };
    volume.setValue (settings.getDoubleValue (volumeProp, 0.0), juce::dontSendNotification);
    player.setVolumeDb ((float) volume.getValue());

    addButton.setButtonText (U ("Ajouter au curseur"));
    addButton.setTooltip (U ("Pose ce son là où est le curseur, sur une piste « Sons » (Entrée). Tu peux aussi le tirer sur une piste."));
    addButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    addButton.setColour (juce::TextButton::textColourOffId, theme::background);
    addButton.onClick = [this] { if (auto sound = getSelected(); sound != nullptr && onAdd) onAdd (*sound); };
    listenButton.setButtonText (U ("Écouter"));
    listenButton.onClick = [this]
    {
        if (player.isPlaying())
            player.stop();
        else if (auto sound = getSelected())
            listen (*sound);
    };

    for (auto b : { &addButton, &listenButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
    }

    for (auto c : std::initializer_list<juce::Component*> { &wave, &name, &details, &volumeTitle, &volume, &addButton, &listenButton })
        addAndMakeVisible (c);

    setCategory ({});
    startTimerHz (30);
}

void SoundPanel::setSearch (const juce::String& words)      { search.setText (words, false); refresh(); }

void SoundPanel::setCategory (const juce::String& id)
{
    category = id;

    for (int i = 0; i < chips.size(); ++i)
        chips[i]->setToggleState (chipCategories[i] == category, juce::dontSendNotification);

    refresh();
}

void SoundPanel::refresh()
{
    const auto before = getSelected();
    shown = SoundLibrary::search (search.getText(), category == "favoris" ? juce::String() : category);

    if (category == "favoris")
        shown.erase (std::remove_if (shown.begin(), shown.end(), [this] (auto s) { return ! isFavourite (*s); }), shown.end());

    list.updateContent();
    const auto same = std::find (shown.begin(), shown.end(), before);

    if (before != nullptr && same != shown.end())
        list.selectRow ((int) (same - shown.begin()));
    else
        list.deselectAllRows();

    list.repaint();
    refreshSelection();
    repaint();
}

const Sound* SoundPanel::getSelected() const
{
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, (int) shown.size()) ? shown[(size_t) row] : nullptr;
}

void SoundPanel::select (int row, bool andListen)
{
    list.selectRow (row);

    if (auto sound = getSelected(); sound != nullptr && andListen)
        listen (*sound);
}

void SoundPanel::refreshSelection()
{
    const auto sound = getSelected();
    name.setText (sound != nullptr ? sound->name : U ("Clique sur un son pour l'écouter"), juce::dontSendNotification);
    name.setColour (juce::Label::textColourId, sound != nullptr ? theme::text : theme::dimText);
    details.setText (sound == nullptr ? juce::String()
                                      : formatLength (sound->seconds) + (sound->loops ? U ("  ·  tourne en boucle : Ctrl+D pour le prolonger") : juce::String()), juce::dontSendNotification);
    addButton.setEnabled (sound != nullptr);
    listenButton.setEnabled (sound != nullptr);
    wave.setMouseCursor (sound != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    wave.repaint();
}

void SoundPanel::listen (const Sound& sound)
{
    // Pendant une prise, le micro entendrait le son.
    if (session.isRecording())
    {
        if (onMessage)
            onMessage (U ("Pas d'écoute pendant l'enregistrement : le micro l'entendrait"));

        return;
    }

    double rate = 44100.0;

    if (auto samples = SoundLibrary::load (sound, rate); samples.getNumSamples() > 0)
    {
        playingId = sound.id;
        player.play (std::move (samples), rate);
    }
}

void SoundPanel::toggleFavourite (const Sound& sound)
{
    if (favourites.contains (sound.id))
        favourites.removeString (sound.id);
    else
        favourites.add (sound.id);

    settings.setValue (favouritesProp, favourites.joinIntoString (","));
    refresh();
}

//==============================================================================
void SoundPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size()))
        return;

    const auto& sound = *shown[(size_t) row];
    const bool playing = player.isPlaying() && playingId == sound.id;
    auto r = juce::Rectangle<int> (w, h);

    if (selected)
    {
        g.setColour (theme::accent.withAlpha (0.16f));
        g.fillRect (r);
        g.setColour (theme::accent);
        g.fillRect (r.withWidth (3));
    }

    g.setColour (juce::Colours::white.withAlpha (0.045f));
    g.fillRect (0, h - 1, w, 1);

    const auto star = r.removeFromRight (starWidth);
    const auto shape = makeStar (star.toFloat().getCentre(), 7.0f);
    g.setColour (isFavourite (sound) ? theme::accent : theme::line.brighter (0.1f));

    if (isFavourite (sound))
        g.fillPath (shape);
    else
        g.strokePath (shape, juce::PathStrokeType (1.1f));

    r.removeFromLeft (12);
    g.setFont (theme::label (13.0f));
    g.setColour (theme::dimText);
    g.drawText (formatLength (sound.seconds), r.removeFromRight (40), juce::Justification::centredRight);
    r.removeFromRight (8);
    drawShape (g, sound.shape, r.removeFromRight (74).toFloat().reduced (0.0f, 7.0f), playing ? (float) player.getPosition() : 0.0f, theme::dimText.withAlpha (selected ? 0.8f : 0.5f), theme::accent);
    r.removeFromRight (6);
    g.setColour (playing || selected ? theme::text : theme::text.darker (0.12f));
    g.setFont (juce::FontOptions (15.5f));
    g.drawFittedText (sound.name, r, juce::Justification::centredLeft, 1, 0.85f);
}

void SoundPanel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size()))
        return;

    const auto& sound = *shown[(size_t) row];

    if (e.getEventRelativeTo (&list).x >= list.getVisibleRowWidth() - starWidth)
        return toggleFavourite (sound);

    if (e.getNumberOfClicks() > 1)
        return;

    if (player.isPlaying() && playingId == sound.id)
        player.stop();
    else
        listen (sound);
}

void SoundPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    if (juce::isPositiveAndBelow (row, (int) shown.size()) && e.getEventRelativeTo (&list).x < list.getVisibleRowWidth() - starWidth && onAdd)
    {
        player.stop();
        onAdd (*shown[(size_t) row]);
    }
}

void SoundPanel::returnKeyPressed (int)     { addButton.onClick(); }

juce::var SoundPanel::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    const auto row = rows[0];
    return rows.isEmpty() || ! juce::isPositiveAndBelow (row, (int) shown.size()) ? juce::var() : juce::var (SoundLibrary::toDragText (*shown[(size_t) row]));
}

juce::String SoundPanel::getNameForRow (int row)
{
    return juce::isPositiveAndBelow (row, (int) shown.size()) ? shown[(size_t) row]->name + ", " + juce::String (shown[(size_t) row]->seconds, 1).replaceCharacter ('.', ',') + " secondes" : juce::String();
}

juce::String SoundPanel::getTooltipForRow (int)     { return U ("Clic : écouter. Double-clic : ajouter au curseur. Tu peux aussi le tirer sur une piste."); }

//==============================================================================
void SoundPanel::Wave::paint (juce::Graphics& g)
{
    theme::drawWell (g, getLocalBounds().toFloat());

    if (const auto sound = panel.getSelected())
    {
        const bool playing = panel.player.isPlaying() && panel.playingId == sound->id;
        const auto area = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
        const auto position = playing ? (float) panel.player.getPosition() : 0.0f;
        drawShape (g, sound->shape, area, position, theme::lcd.withMultipliedBrightness (0.5f), theme::lcd);

        if (playing)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (area.getX() + position * area.getWidth(), 3.0f, 1.5f, (float) getHeight() - 7.0f);
        }
    }
}

void SoundPanel::Wave::mouseDown (const juce::MouseEvent&)
{
    if (const auto sound = panel.getSelected())
        panel.listen (*sound);
}

void SoundPanel::Wave::mouseDrag (const juce::MouseEvent& e)
{
    if (const auto sound = panel.getSelected(); sound != nullptr && e.getDistanceFromDragStart() > 5)
        if (auto container = juce::DragAndDropContainer::findParentDragContainerFor (this); container != nullptr && ! container->isDragAndDropActive())
            container->startDragging (SoundLibrary::toDragText (*sound), this);
}

//==============================================================================
void SoundPanel::timerCallback()
{
    const auto position = player.isPlaying() ? player.getPosition() : -1.0;

    if (std::abs (std::exchange (shownPosition, position) - position) < 1.0e-6)
        return;

    listenButton.setButtonText (position >= 0.0 ? U ("Arrêter") : U ("Écouter"));
    wave.repaint();

    for (int i = 0; i < (int) shown.size(); ++i)
        if (shown[(size_t) i]->id == playingId)
            list.repaintRow (i);
}

void SoundPanel::visibilityChanged()
{
    if (! isVisible())
        player.stop();
}

void SoundPanel::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    g.setColour (juce::Colours::black);
    g.fillRect (0, 0, 1, getHeight());
    theme::drawEngraved (g, U ("Sons"), getLocalBounds().removeFromTop (headerHeight).withTrimmedLeft (14), juce::Justification::centredLeft, 14.0f);

    g.setColour (theme::dimText);
    g.setFont (theme::label (13.0f));
    g.drawText (juce::String (shown.size()) + (shown.size() > 1 ? U (" sons") : U (" son")), getLocalBounds().removeFromTop (headerHeight).withTrimmedRight (48), juce::Justification::centredRight);

    if (shown.empty())
    {
        g.setFont (juce::FontOptions (15.5f));
        g.drawFittedText (category == "favoris" && search.isEmpty() ? U ("Clique sur l'étoile d'un son pour le retrouver ici.")
                                                                    : U ("Aucun son trouvé. Essaie un autre mot, ou « Tous »."),
                          list.getBounds().reduced (24, 10), juce::Justification::centred, 3);
    }

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRect (footer.withHeight (1));
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (footer.withHeight (1).translated (0, 1));
}

void SoundPanel::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (1);
    closeButton.setBounds (r.removeFromTop (headerHeight).removeFromRight (40).withSizeKeepingCentre (26, 26));
    footer = r.removeFromBottom (166);

    r.reduce (12, 0);
    search.setBounds (r.removeFromTop (32));
    r.removeFromTop (8);

    // Les catégories se rangent à la ligne, chacune à la largeur de son nom.
    int x = r.getX(), y = r.getY();
    const auto font = theme::label (13.5f, true);

    for (auto b : chips)
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt (font, b->getButtonText()) + 18;

        if (x + width > r.getRight())
        {
            x = r.getX();
            y += 28;
        }

        b->setBounds (x, y, width, 24);
        x += width + 5;
    }

    r.setTop (y + 24 + 8);
    list.setBounds (r.withTrimmedBottom (8));

    auto f = footer.reduced (12, 0).withTrimmedTop (10);
    name.setBounds (f.removeFromTop (20));
    details.setBounds (f.removeFromTop (17));
    f.removeFromTop (4);
    wave.setBounds (f.removeFromTop (42));
    f.removeFromTop (5);
    auto line = f.removeFromTop (22);
    volumeTitle.setBounds (line.removeFromLeft (104));
    volume.setBounds (line);
    f.removeFromTop (5);
    line = f.removeFromTop (31);
    listenButton.setBounds (line.removeFromLeft (92));
    line.removeFromLeft (8);
    addButton.setBounds (line);
}
