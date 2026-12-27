// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "KeyView.h"
#include "SoundLibrary.h"

namespace
{
    juce::String clock (double seconds)
    {
        const auto s = juce::roundToInt (seconds);
        return juce::String::formatted ("%d:%02d", s / 60, s % 60);
    }

    juce::String percent (float chance)     { return juce::String (juce::roundToInt (chance * 100.0f)) + " %"; }
}

//==============================================================================
KeyStatus KeyStatus::get (const Session& session, double time)
{
    using Status = KeyAnalysis::Status;

    if (session.edit == nullptr)
        return { U ("–"), {}, {}, theme::dimText };

    if (session.isFindingKey())
        return { U ("Écoute ") + percent (session.getKeyProgress()), U ("Analyse"), U ("Posavoix écoute le son pour trouver sa tonalité. Tu peux continuer à travailler."), theme::accent };

    const auto& edit = *session.edit;

    if (ProjectKey::isChosenByHand (edit))
        return { ProjectKey::getKeyAt (edit, time)->getName(), U ("Choisie par toi"), U ("Ton choix passe avant l'analyse. L'autotune s'en sert."), theme::accent, true };

    const auto analysis = ProjectKey::getAnalysis (edit);

    if (! analysis.has_value())
        return { U ("–"), U ("Pas encore cherchée"), U ("Importe ton beat : Posavoix trouvera sa tonalité tout seul. Tu peux aussi la choisir sur le piano."), theme::dimText };

    const auto key = ProjectKey::getKeyAt (edit, time).value_or (analysis->hasKey() ? analysis->getBest() : MusicalKey());
    auto tuning = juce::String();

    if (analysis->hasKey() && std::abs (analysis->tuning) >= 0.2f)
        tuning = U (" Ce morceau est accordé un peu plus ") + (analysis->tuning > 0.0f ? U ("haut") : U ("bas")) + U (" que d'habitude : l'autotune peut sonner légèrement faux dessus.");

    const auto changes = analysis->changesKey() ? U (" Le morceau change de tonalité en route, et l'autotune changera avec lui.") : juce::String();

    switch (analysis->status)
    {
        case Status::sure:
            return { key.getName(), U ("Sûr"), U ("Les notes du morceau vont clairement dans ce sens. L'autotune s'en sert.") + changes + tuning, theme::good, true };

        case Status::sameNotes:
            return { key.getName(), U ("Notes sûres"), key.getName() + U (" et ") + key.getRelative().getName() + U (" ont exactement les mêmes notes. Pour l'autotune, les deux marchent.") + changes + tuning, theme::good, true };

        case Status::likely:
            return { key.getName(), U ("Probable"), U ("C'est sans doute la bonne. Vérifie à l'oreille : clique sur « Écouter l'accord », il doit bien aller avec le beat.") + changes + tuning, theme::solo, true };

        case Status::unsure:
            return { U ("À vérifier"), U ("Pas sûr"), U ("Posavoix hésite, donc rien n'est appliqué. Écoute les propositions et prends celle qui va le mieux avec le beat.") + tuning, theme::solo };

        case Status::noNotes:
            return { U ("Pas de notes"), U ("Introuvable"), U ("Ce son n'a pas de notes claires : batterie, bruit ou voix parlée. Analyse un autre son, ou choisis sur le piano."), theme::dimText };

        case Status::tooShort:
            return { U ("Trop court"), U ("Introuvable"), U ("Il faut au moins 4 secondes de musique. Analyse un son plus long, ou choisis sur le piano."), theme::dimText };

        case Status::failed:
            break;
    }

    return { U ("–"), U ("Introuvable"), U ("Ce son n'a pas pu être lu. Analyse un autre son, ou choisis sur le piano."), theme::dimText };
}

//==============================================================================
KeyDisplay::KeyDisplay() : juce::Button (U ("Tonalité"))
{
    setTitle (U ("Tonalité"));
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void KeyDisplay::show (const KeyStatus& s)
{
    if (s == shown)
        return;

    shown = s;
    setTooltip (U ("Tonalité du projet (T) : ") + shown.name + (shown.certainty.isNotEmpty() ? " (" + shown.certainty + ")" : juce::String()) + U (". Clique pour vérifier ou changer."));
    repaint();
}

void KeyDisplay::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds();

    if (highlighted || getToggleState())
    {
        g.setColour (theme::accent.withAlpha (0.13f));
        g.fillRoundedRectangle (r.toFloat(), 3.0f);
    }

    r = r.reduced (6, 0);
    const auto caption = r.removeFromTop (16).withTrimmedTop (3);
    g.setFont (theme::label (10.5f, true).withExtraKerningFactor (0.06f));
    g.setColour (theme::dimText);
    g.drawText (U ("TONALITÉ"), caption, juce::Justification::centredLeft);
    theme::drawLed (g, { (float) caption.getRight() - 5.0f, (float) caption.getCentreY() }, 3.0f, shown.colour, shown.isKnown || shown.certainty.isNotEmpty());

    g.setFont (theme::label (17.0f, true));
    g.setColour (shown.isKnown ? theme::lcd : theme::lcd.withMultipliedAlpha (0.7f));
    g.drawFittedText (shown.name, r.withTrimmedBottom (2), juce::Justification::centredLeft, 1, 0.75f);
}

//==============================================================================
void KeyPiano::show (std::optional<MusicalKey> newKey, bool isCertain)
{
    key = newKey;
    certain = isCertain;
    repaint();
}

juce::Rectangle<float> KeyPiano::getNoteArea (int note) const
{
    static constexpr int whites[] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    static constexpr float blacks[] = { 0, 1.0f, 0, 2.0f, 0, 0, 4.0f, 0, 5.0f, 0, 6.0f, 0 };
    const auto w = (float) getWidth() / 7.0f, h = (float) getHeight();

    if (whites[note] >= 0)
        return { (float) whites[note] * w, 0.0f, w, h };

    return { blacks[note] * w - w * 0.31f, 0.0f, w * 0.62f, h * 0.6f };
}

int KeyPiano::getNoteAt (juce::Point<float> p) const
{
    for (auto note : { 1, 3, 6, 8, 10, 0, 2, 4, 5, 7, 9, 11 })      // les touches noires sont au-dessus
        if (getNoteArea (note).contains (p))
            return note;

    return -1;
}

void KeyPiano::setHovered (int n)
{
    if (std::exchange (hovered, n) != n)
        repaint();
}

void KeyPiano::mouseMove (const juce::MouseEvent& e)    { setHovered (getNoteAt (e.position)); }

void KeyPiano::mouseDown (const juce::MouseEvent& e)
{
    if (const auto note = getNoteAt (e.position); note >= 0 && onNote)
        onNote (note);
}

void KeyPiano::paint (juce::Graphics& g)
{
    static const char* names[] = { "Do", "", "R\xc3\xa9", "", "Mi", "Fa", "", "Sol", "", "La", "", "Si" };
    static constexpr int majorScale[] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 }, minorScale[] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 };

    for (auto note : { 0, 2, 4, 5, 7, 9, 11, 1, 3, 6, 8, 10 })
    {
        const auto r = getNoteArea (note).reduced (1.0f, 0.0f);
        const bool black = names[note][0] == 0;
        const auto degree = key.has_value() ? (note - key->root + 12) % 12 : -1;
        const bool root = degree == 0, inside = degree >= 0 && (key->minor ? minorScale : majorScale)[degree] != 0;

        auto colour = black ? juce::Colour (0xff1d1a18) : juce::Colour (0xffd9d3c8);

        if (root)
            colour = certain ? theme::accent : theme::accent.interpolatedWith (colour, 0.5f);
        else if (hovered == note)
            colour = colour.interpolatedWith (theme::accent, 0.35f);

        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (r.expanded (1.0f, 0.0f), 2.5f);
        g.setGradientFill (juce::ColourGradient::vertical (colour.darker (0.12f), r.getY(), colour.brighter (black ? 0.12f : 0.05f), r.getBottom()));
        g.fillRoundedRectangle (r.withTrimmedBottom (1.0f), 2.5f);

        if (inside && ! root)
        {
            g.setColour (theme::accent.darker (black ? 0.0f : 0.25f));
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ r.getCentreX(), r.getBottom() - (black ? 10.0f : 25.0f) }));
        }

        if (! black)
        {
            g.setColour (juce::Colours::black.withAlpha (inside || ! key.has_value() ? 0.85f : 0.4f));
            g.setFont (theme::label (12.0f, true));
            g.drawText (juce::String::fromUTF8 (names[note]), r.withTop (r.getBottom() - 19.0f), juce::Justification::centred);
        }
    }
}

//==============================================================================
KeyView::Proposal::Proposal()
{
    listen.setButtonText (juce::String::charToString (0x25b6));
    listen.setTooltip (U ("Écouter l'accord de cette tonalité"));
    choose.setButtonText (U ("Choisir"));

    for (auto b : { &listen, &choose })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
}

void KeyView::Proposal::resized()
{
    auto r = getLocalBounds().reduced (0, 1);
    listen.setBounds (r.removeFromLeft (30));
    choose.setBounds (r.removeFromRight (78));
}

void KeyView::Proposal::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().withTrimmedLeft (40).withTrimmedRight (88);
    g.setColour (chosen ? theme::accent : theme::text);
    g.setFont (theme::label (15.0f, true));
    g.drawText (key.getName(), r.removeFromLeft (104), juce::Justification::centredLeft);
    g.setColour (theme::dimText);
    g.setFont (theme::label (13.5f));
    g.drawText (percent (chance), r.removeFromRight (44), juce::Justification::centredRight);
    const auto bar = r.reduced (4, 0).withSizeKeepingCentre (r.getWidth() - 8, 8).toFloat();
    theme::drawWell (g, bar, 2.0f);
    g.setColour (chosen ? theme::accent : theme::dimText);
    g.fillRect (bar.reduced (1.5f).withTrimmedBottom (1.0f).withWidth ((bar.getWidth() - 3.0f) * juce::jlimit (0.0f, 1.0f, chance)));
}

//==============================================================================
KeyView::KeyView (Session& s, PreviewPlayer& p) : session (s), player (p)
{
    setWantsKeyboardFocus (true);
    setTitle (U ("Tonalité du projet"));

    piano.onNote = [this] (int note) { choose ({ note, minorMode }); };
    addAndMakeVisible (piano);

    majorButton.setButtonText (U ("Majeur"));
    minorButton.setButtonText (U ("Mineur"));
    majorButton.setTooltip (U ("Couleur plutôt joyeuse"));
    minorButton.setTooltip (U ("Couleur plutôt triste ou sombre"));

    for (auto b : { &majorButton, &minorButton })
        b->onClick = [this, b]
        {
            minorMode = b == &minorButton;

            if (const auto key = ProjectKey::getKeyAt (*session.edit, getShownTime()); key.has_value() && pendingTime < 0.0)
                choose ({ key->root, minorMode });

            lastState.clear();
            refresh();
        };

    listenButton.setButtonText (U ("Écouter l'accord"));
    listenButton.setTooltip (U ("Joue la tonalité affichée, note par note puis ensemble"));
    listenButton.onClick = [this]
    {
        const auto analysis = ProjectKey::getAnalysis (*session.edit);

        if (player.isPlaying())
            player.stop();
        else if (const auto key = ProjectKey::getKeyAt (*session.edit, getShownTime()))
            listen (*key);
        else if (analysis.has_value() && analysis->hasKey())
            listen (analysis->getBest());
    };

    addButton.setButtonText (U ("+  Changement au curseur"));
    addButton.setTooltip (U ("Si le morceau change de tonalité en route : place le curseur à cet endroit, clique ici, puis choisis la nouvelle tonalité"));
    addButton.onClick = [this] { addChangeAtPlayhead(); };
    removeButton.setButtonText (U ("Enlever"));
    removeButton.setTooltip (U ("Enlever ce changement de tonalité"));
    removeButton.onClick = [this] { removeStep(); };

    analyseButton.setButtonText (U ("Analyser"));
    analyseButton.setTooltip (U ("Chercher la tonalité de ce son. Le résultat remplace celle du projet s'il est assez sûr."));
    analyseButton.onClick = [this] { analyse(); };
    sourceList.setWantsKeyboardFocus (false);

    backButton.setButtonText (U ("Revenir à la détection"));
    backButton.setTooltip (U ("Oublier ton choix et reprendre ce que Posavoix a trouvé"));
    backButton.onClick = [this] { editTime = pendingTime = -1.0; session.setKeyByHand ({}); refresh(); };

    applyButton.setButtonText (U ("Suivre le projet"));
    applyButton.setTooltip (U ("Tous les autotunes du projet utilisent cette tonalité (Ctrl+Z pour revenir)"));
    applyButton.onClick = [this] { session.makeAutotunesFollowKey(); refresh(); };

    autotuneText.setFont (juce::FontOptions (15.5f));
    autotuneText.setColour (juce::Label::textColourId, theme::dimText);
    autotuneText.setBorderSize ({});
    autotuneText.setMinimumHorizontalScale (0.85f);

    for (auto b : { &majorButton, &minorButton, &listenButton, &addButton, &removeButton, &analyseButton, &backButton, &applyButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addChildComponent (b);
    }

    addAndMakeVisible (explanation);
    addAndMakeVisible (sourceList);
    addAndMakeVisible (autotuneText);

    refresh();
    startTimerHz (10);
}

KeyView::~KeyView()     { player.stop(); }

double KeyView::getShownTime() const
{
    return pendingTime >= 0.0 ? pendingTime : editTime >= 0.0 ? editTime : session.edit->getTransport().getPosition().inSeconds();
}

std::vector<std::pair<juce::String, juce::File>> KeyView::getSources (const Session& s)
{
    std::vector<std::pair<juce::String, juce::File>> result;

    for (auto track : s.getTracks())
        for (auto clip : track->getClips())
            if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && ! SoundLibrary::isFromLibrary (*wave))
            {
                const auto file = wave->getCurrentSourceFile();

                if (te::AudioFile (s.engine, file).getLength() >= KeyFinder::shortest && std::none_of (result.begin(), result.end(), [&] (auto& r) { return r.second == file; }))
                    result.push_back ({ clip->getName() == track->getName() ? clip->getName() : clip->getName() + " (" + track->getName() + ")", file });
            }

    return result;
}

//==============================================================================
void KeyView::choose (MusicalKey key)
{
    auto timeline = ProjectKey::getTimeline (*session.edit);
    minorMode = key.minor;

    if (pendingTime >= 0.0 && ! timeline.empty())
    {
        editTime = std::exchange (pendingTime, -1.0);
        timeline.push_back ({ editTime, key });
    }
    else if (const auto step = ProjectKey::getStepAt (timeline, getShownTime()))
    {
        timeline[(size_t) (step - timeline.data())].key = key;
    }
    else
    {
        timeline = { { 0.0, key } };
    }

    session.setKeyByHand (std::move (timeline));
    refresh();
}

void KeyView::addChangeAtPlayhead()
{
    pendingTime = session.edit->getTransport().getPosition().inSeconds();
    editTime = -1.0;
    refresh();
}

void KeyView::selectStep (int i)
{
    if (const auto timeline = ProjectKey::getTimeline (*session.edit); juce::isPositiveAndBelow (i, (int) timeline.size()))
    {
        editTime = timeline[(size_t) i].start;
        pendingTime = -1.0;
        refresh();
    }
}

void KeyView::removeStep()
{
    if (pendingTime >= 0.0)
    {
        pendingTime = -1.0;
        return refresh();
    }

    auto timeline = ProjectKey::getTimeline (*session.edit);
    const auto step = ProjectKey::getStepAt (timeline, getShownTime());

    if (step == nullptr || timeline.size() < 2)
        return;

    const auto index = step - timeline.data();
    timeline.erase (timeline.begin() + index);
    editTime = index > 0 ? timeline[(size_t) index - 1].start : 0.0;
    session.setKeyByHand (std::move (timeline));
    refresh();
}

void KeyView::listen (MusicalKey key)       { player.play (PreviewPlayer::makeChord (key, 44100.0), 44100.0); }

void KeyView::analyse()
{
    if (session.isFindingKey())
        session.stopFindingKey();
    else if (const auto i = sourceList.getSelectedItemIndex(); juce::isPositiveAndBelow (i, (int) sources.size()))
    {
        editTime = pendingTime = -1.0;
        session.findKey (sources[(size_t) i].second, true);
    }

    refresh();
}

//==============================================================================
/** Tout ce qui change l'affichage. Rien n'est refait tant que c'est pareil : les boutons ne bougent pas sous la souris. */
juce::String KeyView::describeState() const
{
    auto& edit = *session.edit;
    juce::String s;
    s << (int) session.isFindingKey() << "|" << juce::roundToInt (session.getKeyProgress() * 100.0f) << "|" << (int) player.isPlaying() << "|" << pendingTime << "|" << editTime << "|" << (int) minorMode << "|"
      << (int) ProjectKey::isChosenByHand (edit) << "|" << ProjectKey::getAnalysedFile (edit);

    const auto timeline = ProjectKey::getTimeline (edit);

    for (auto& step : timeline)
        s << "|" << step.start << "=" << step.key.toIndex();

    if (const auto step = ProjectKey::getStepAt (timeline, getShownTime()))
        s << "|" << (int) (step - timeline.data());

    if (const auto a = ProjectKey::getAnalysis (edit))
        s << "|" << (int) a->status << "|" << a->getBest().toIndex() << "|" << a->seconds;

    for (auto& source : getSources (session))
        s << "|" << source.first;

    for (auto autotune : session.getAutotunes())
        s << "|" << (int) autotune->isFollowingKey();

    return s;
}

void KeyView::refresh()
{
    if (session.edit == nullptr || std::exchange (lastState, describeState()) == lastState)
        return;

    auto& edit = *session.edit;
    const auto timeline = ProjectKey::getTimeline (edit);
    const auto analysis = ProjectKey::getAnalysis (edit);
    const auto step = ProjectKey::getStepAt (timeline, getShownTime());
    const bool byHand = ProjectKey::isChosenByHand (edit), busy = session.isFindingKey();
    status = KeyStatus::get (session, getShownTime());

    if (pendingTime >= 0.0)
        status.explanation = U ("Choisis la tonalité à partir de ") + clock (pendingTime) + U (", sur le piano ou dans la liste.");

    if (step != nullptr && pendingTime < 0.0)
        minorMode = step->key.minor;
    else if (step == nullptr && analysis.has_value() && analysis->hasKey() && lastState.isNotEmpty() && proposals.isEmpty())
        minorMode = analysis->getBest().minor;

    explanation.setText (status.explanation, 15.5f, false, theme::text.darker (0.15f));

    // Les autres possibilités, pour comparer à l'oreille.
    proposals.clear();

    if (analysis.has_value() && analysis->hasKey() && ! busy)
    {
        const auto ranking = analysis->getRanking();

        for (size_t i = 0; i < juce::jmin<size_t> (3, ranking.size()); ++i)
        {
            auto& row = *proposals.add (new Proposal());
            row.key = ranking[i];
            row.chance = analysis->chances[(size_t) row.key.toIndex()];
            row.chosen = step != nullptr && step->key == row.key && pendingTime < 0.0;
            row.choose.setButtonText (row.chosen ? U ("Choisie") : U ("Choisir"));
            row.choose.setToggleState (row.chosen, juce::dontSendNotification);
            row.listen.onClick = [this, key = row.key] { listen (key); };
            // Choisir reconstruit cette liste : on attend la fin du clic.
            row.choose.onClick = [safe = juce::Component::SafePointer<KeyView> (this), key = row.key] { juce::MessageManager::callAsync ([safe, key] { if (safe != nullptr) safe->choose (key); }); };
            addAndMakeVisible (row);
        }
    }

    piano.show (step != nullptr ? std::optional (step->key) : analysis.has_value() && analysis->hasKey() ? std::optional (analysis->getBest()) : std::nullopt, step != nullptr);
    majorButton.setToggleState (! minorMode, juce::dontSendNotification);
    minorButton.setToggleState (minorMode, juce::dontSendNotification);
    listenButton.setButtonText (player.isPlaying() ? U ("Arrêter") : U ("Écouter l'accord"));
    listenButton.setEnabled (step != nullptr || (analysis.has_value() && analysis->hasKey()));

    // Les passages, quand le morceau change de tonalité.
    steps.clear();

    if (timeline.size() > 1 || pendingTime >= 0.0)
        for (size_t i = 0; i < timeline.size(); ++i)
        {
            auto& b = *steps.add (new juce::TextButton (clock (timeline[i].start) + "  " + timeline[i].key.getName()));
            b.setWantsKeyboardFocus (false);
            b.setMouseClickGrabsKeyboardFocus (false);
            b.setToggleState (pendingTime < 0.0 && step == &timeline[i], juce::dontSendNotification);
            b.onClick = [safe = juce::Component::SafePointer<KeyView> (this), i] { juce::MessageManager::callAsync ([safe, i] { if (safe != nullptr) safe->selectStep ((int) i); }); };
            addAndMakeVisible (b);
        }

    addButton.setVisible (! timeline.empty() && pendingTime < 0.0);
    removeButton.setVisible (pendingTime >= 0.0 || timeline.size() > 1);
    removeButton.setButtonText (pendingTime >= 0.0 ? U ("Annuler") : U ("Enlever"));
    backButton.setVisible (byHand);
    backButton.setButtonText (analysis.has_value() && analysis->isUsable() ? U ("Revenir à la détection") : U ("Effacer mon choix"));

    // Les sons à analyser. Celui qui a servi est proposé d'abord, sinon le premier, en général le beat.
    const auto wanted = sourceList.getSelectedItemIndex() >= 0 ? sourceList.getText() : juce::String();
    sources = getSources (session);
    sourceList.clear (juce::dontSendNotification);
    int selected = 0;

    for (int i = 0; i < (int) sources.size(); ++i)
    {
        sourceList.addItem (sources[(size_t) i].first, i + 1);

        if (wanted.isNotEmpty() ? sources[(size_t) i].first == wanted : sources[(size_t) i].second.getFileName() == ProjectKey::getAnalysedFile (edit))
            selected = i;
    }

    sourceList.setTextWhenNoChoicesAvailable (U ("Aucun son assez long"));
    sourceList.setTextWhenNothingSelected (U ("Aucun son assez long"));

    if (! sources.empty())
        sourceList.setSelectedItemIndex (selected, juce::dontSendNotification);

    sourceList.setEnabled (! sources.empty() && ! busy);
    analyseButton.setVisible (true);
    analyseButton.setEnabled (! sources.empty());
    analyseButton.setButtonText (busy ? U ("Arrêter") : U ("Analyser"));

    const auto autotunes = session.getAutotunes();
    const auto following = (int) std::count_if (autotunes.begin(), autotunes.end(), [] (auto a) { return a->isFollowingKey(); });
    autotuneText.setText (autotunes.isEmpty()              ? U ("Pas encore d'autotune dans ce projet")
                            : following == autotunes.size() ? (following > 1 ? U ("Les autotunes suivent cette tonalité") : U ("L'autotune suit cette tonalité"))
                            : autotunes.size() == 1         ? U ("L'autotune a sa propre tonalité")
                                                            : juce::String (autotunes.size() - following) + U (" autotune(s) ont leur propre tonalité"), juce::dontSendNotification);
    applyButton.setVisible (following < autotunes.size());

    for (auto b : { &majorButton, &minorButton, &listenButton })
        b->setVisible (true);

    layOut();
    repaint();
    lastState = describeState();
}

void KeyView::layOut()
{
    auto r = juce::Rectangle<int> (preferredWidth, 2000).reduced (4, 2);
    const auto gap = [&] (int h) { r.removeFromTop (h); };

    screen = r.removeFromTop (74);
    gap (8);
    explanation.setBounds (r.removeFromTop (explanation.getHeightFor (r.getWidth() - 4)).reduced (2, 0));
    gap (8);

    for (auto p : proposals)
    {
        p->setBounds (r.removeFromTop (28));
        gap (3);
    }

    gap (proposals.isEmpty() ? 0 : 5);
    auto keys = r.removeFromTop (84);
    auto side = keys.removeFromRight (128);
    piano.setBounds (keys.withTrimmedRight (10));
    auto modes = side.removeFromTop (39);
    majorButton.setBounds (modes.removeFromLeft (62));
    minorButton.setBounds (modes.removeFromRight (62));
    listenButton.setBounds (side.withTrimmedTop (6));
    gap (10);

    // Les passages se rangent à la ligne quand il y en a beaucoup.
    stepsTitle = {};

    if (addButton.isVisible() || removeButton.isVisible())
    {
        stepsTitle = r.removeFromTop (18);
        int x = r.getX();

        if (! steps.isEmpty())
        {
            const int width = 131, perRow = 3;

            for (int i = 0; i < steps.size(); ++i)
            {
                if (i > 0 && i % perRow == 0)
                    gap (31);

                x = r.getX() + (i % perRow) * (width + 6);
                steps[i]->setBounds (x, r.getY(), width, 27);
            }

            gap (33);
        }

        auto row = r.removeFromTop (28);
        addButton.setBounds (row.removeFromLeft (addButton.isVisible() ? 190 : 0));
        row.removeFromLeft (addButton.isVisible() ? 6 : 0);
        removeButton.setBounds (row.removeFromLeft (84));
        gap (10);
    }

    sourceTitle = r.removeFromTop (18);
    auto row = r.removeFromTop (28);
    analyseButton.setBounds (row.removeFromRight (90));
    sourceList.setBounds (row.withTrimmedRight (8));
    gap (10);

    row = r.removeFromTop (28);
    applyButton.setBounds (row.removeFromRight (applyButton.isVisible() ? 128 : 0));
    autotuneText.setBounds (row.withTrimmedRight (8));

    if (backButton.isVisible())
    {
        gap (6);
        backButton.setBounds (r.removeFromTop (28).removeFromLeft (190));
    }

    setSize (preferredWidth, r.getY() + 2);
}

void KeyView::resized() {}

void KeyView::paint (juce::Graphics& g)
{
    theme::drawWell (g, screen.toFloat());
    auto r = screen.reduced (14, 7);
    auto top = r.removeFromTop (16);
    g.setFont (theme::label (11.0f, true).withExtraKerningFactor (0.06f));
    g.setColour (theme::dimText);

    const auto timeline = session.edit != nullptr ? ProjectKey::getTimeline (*session.edit) : ProjectKey::Timeline();
    const auto step = ProjectKey::getStepAt (timeline, session.edit != nullptr ? getShownTime() : 0.0);
    const bool several = timeline.size() > 1 && step != nullptr;
    g.drawText (pendingTime >= 0.0 ? U ("NOUVELLE TONALITÉ À ") + clock (pendingTime)
                                   : several ? U ("TONALITÉ À PARTIR DE ") + clock (step->start) : U ("TONALITÉ DU PROJET"), top, juce::Justification::centredLeft);

    g.setFont (theme::label (32.0f, true));
    g.setColour (status.isKnown ? theme::lcd : theme::lcd.withMultipliedAlpha (0.75f));
    g.drawFittedText (pendingTime >= 0.0 ? U ("À choisir") : status.name, r.withTrimmedRight (140), juce::Justification::centredLeft, 1, 0.8f);

    if (status.certainty.isNotEmpty() && pendingTime < 0.0)
    {
        const auto font = theme::label (15.0f, true);
        const auto width = juce::GlyphArrangement::getStringWidth (font, status.certainty);
        g.setFont (font);
        g.setColour (status.colour);
        g.drawText (status.certainty, r, juce::Justification::centredRight);
        theme::drawLed (g, { (float) r.getRight() - width - 13.0f, (float) r.getCentreY() }, 4.5f, status.colour, status.colour != theme::dimText);
    }

    if (! stepsTitle.isEmpty())
        theme::drawEngraved (g, U ("Le morceau change de tonalité ?"), stepsTitle);

    theme::drawEngraved (g, U ("Son à analyser"), sourceTitle);
}

bool KeyView::keyPressed (const juce::KeyPress& key)    { return onKey && onKey (key); }

void KeyView::timerCallback()   { refresh(); }
