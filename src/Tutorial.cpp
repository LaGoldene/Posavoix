// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Tutorial.h"

#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

namespace
{
    /** Le nom d'un dossier tel que Windows le montre : « Musique », et non « Music ». */
    juce::String getFolderName (const juce::File& folder)
    {
        SHFILEINFOW info {};

        if (SHGetFileInfoW (folder.getFullPathName().toWideCharPointer(), 0, &info, sizeof (info), SHGFI_DISPLAYNAME) != 0 && info.szDisplayName[0] != 0)
            return info.szDisplayName;

        return folder.getFileName();
    }

    // Ce que le tutoriel retient d'un lancement à l'autre.
    const juce::Identifier answeredProp ("studioTutorialAnswered");     // la proposition du premier lancement a eu sa réponse
    const juce::Identifier openProp ("studioTutorialOpen");             // le studio a été quitté pendant le tutoriel
    const juce::Identifier stepProp ("studioTutorialStep");             // 0 : pas commencé, ou terminé
    const juce::Identifier projectProp ("studioTutorialProject");
    const juce::Identifier trackProp ("studioTutorialTrack");

    constexpr float voiceDb = -40.0f, quietDb = -45.0f;
    constexpr int silenceMs = 8000;

    juce::String getStepTitle (int step)
    {
        static const char* titles[] { "Règle ton micro", "Ajoute une musique", "Enregistre ta voix", "Écoute-toi",
                                      "Essaie un preset", "Ajoute un effet", "Annule une erreur", "Récupère ton morceau" };
        static_assert (std::size (titles) == TutorialPanel::numSteps);
        return U (titles[step]);
    }

    juce::String quote (const juce::String& s)      { return U ("« ") + s + U (" »"); }
    juce::String quoteName (const te::AudioTrack* t)    { return quote (t != nullptr ? t->getName() : U ("Voix 1")); }
}

//==============================================================================
void GuideText::setText (const juce::String& s, float size, bool bold, juce::Colour colour)
{
    setTitle (s);
    text.clear();
    text.setWordWrap (juce::AttributedString::byWord);
    text.setLineSpacing (1.5f);
    const juce::Font normal (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));

    for (int i = 0; i < s.length();)
    {
        const bool name = s[i] == 0xab;     // «
        const auto end = s.indexOfChar (i + 1, name ? 0xbb : 0xab);
        const auto next = end < 0 ? s.length() : name ? end + 1 : end;
        text.append (s.substring (i, next).replace (U ("« "), U ("«\u00a0")).replace (U (" »"), U ("\u00a0»")),
                     name ? normal.boldened() : normal, name ? theme::text : colour);
        i = next;
    }

    repaint();
}

int GuideText::getHeightFor (int width) const
{
    if (text.getText().isEmpty())
        return 0;

    juce::TextLayout layout;
    layout.createLayout (text, (float) width);
    return (int) std::ceil (layout.getHeight());
}

void GuideText::paint (juce::Graphics& g)
{
    juce::TextLayout layout;
    layout.createLayout (text, (float) getWidth());
    layout.draw (g, getLocalBounds().toFloat());
}

std::unique_ptr<juce::AccessibilityHandler> GuideText::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
}

//==============================================================================
bool TutorialPanel::Content::isComplete() const
{
    return ! plainList && ! actions.empty() && std::all_of (actions.begin(), actions.end(), [] (auto& a) { return a.done; });
}

bool TutorialPanel::Content::operator== (const Content& o) const
{
    return heading == o.heading && title == o.title && intro == o.intro && note == o.note && back == o.back && next == o.next
            && actions == o.actions && warning == o.warning && plainList == o.plainList && target == o.target;
}

//==============================================================================
void TutorialPanel::Marker::paint (juce::Graphics& g)
{
    const auto pulse = 0.5f + 0.5f * std::sin ((float) (juce::Time::getMillisecondCounter() % 1400) / 1400.0f * juce::MathConstants<float>::twoPi);
    const auto r = getLocalBounds().toFloat();
    g.setColour (theme::accent.withAlpha (0.15f + 0.2f * pulse));
    g.drawRoundedRectangle (r.reduced (2.0f), 7.0f, 4.0f);
    g.setColour (theme::accent.withAlpha (0.65f + 0.35f * pulse));
    g.drawRoundedRectangle (r.reduced (3.0f), 6.0f, 2.0f);
}

void TutorialPanel::ActionRow::paint (juce::Graphics& g)
{
    if (current)
    {
        theme::drawKey (g, getLocalBounds().toFloat(), theme::raised.darker (0.12f), false, false, false);
        g.setColour (theme::accent);
        g.fillRect (1, 6, 3, getHeight() - 13);
    }

    if (plain)
    {
        g.setColour (theme::accent);
        g.fillEllipse (17.0f, 15.0f, 6.0f, 6.0f);
        return;
    }

    const juce::Rectangle<float> circle (9.0f, 8.0f, 22.0f, 22.0f);
    g.setColour (done || current ? theme::accent : theme::line.brighter (0.25f));

    if (done)
    {
        g.fillEllipse (circle);
        juce::Path tick;
        tick.startNewSubPath (circle.getX() + 6.2f, circle.getCentreY() + 0.3f);
        tick.lineTo (circle.getX() + 9.8f, circle.getCentreY() + 3.9f);
        tick.lineTo (circle.getX() + 16.0f, circle.getCentreY() - 3.7f);
        g.setColour (theme::background);
        g.strokePath (tick, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    g.drawEllipse (circle.reduced (0.9f), 1.8f);
    g.setColour (current ? theme::accent : theme::dimText);
    g.setFont (theme::label (14.0f, true));
    g.drawText (juce::String (number), circle, juce::Justification::centred);
}

//==============================================================================
TutorialPanel::TutorialPanel (Studio s) : closeButton (U ("Fermer le tutoriel")), studio (s), session (s.session)
{
    setTitle ("Tutoriel");
    closeButton.onClick = [this] { close(); };
    backButton.onClick = [this] { back(); };
    nextButton.onClick = [this] { next(); };

    for (auto b : { &backButton, &nextButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    addAndMakeVisible (closeButton);

    for (auto t : { &title, &intro, &note })
        body.addAndMakeVisible (t);

    viewport.setViewedComponent (&body, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
}

juce::PropertiesFile& TutorialPanel::settings() const   { return session.engine.getPropertyStorage().getPropertiesFile(); }

//==============================================================================
void TutorialPanel::offer()
{
    if (! settings().getBoolValue (answeredProp))
        setPage (Page::offer);
    else if (settings().getBoolValue (openProp))
        open();
}

void TutorialPanel::open()
{
    if (isOpen())
        return;

    step = juce::jlimit (0, (int) numSteps - 1, settings().getIntValue (stepProp) - 1);
    tutorialProject = juce::File::createFileWithoutCheckingPath (settings().getValue (projectProp));
    takeTrack = te::EditItemID::fromString (settings().getValue (trackProp));

    // Un tutoriel laissé en plein milieu se reprend, sauf si son projet a disparu depuis.
    setPage (settings().getIntValue (stepProp) > 0 && tutorialProject.existsAsFile() ? Page::resume : Page::offer);
}

void TutorialPanel::close()
{
    settings().setValue (answeredProp, true);
    settings().setValue (openProp, false);
    setPage (Page::closed);

    if (onMessage)
        onMessage (U ("Tu retrouves le tutoriel avec « Aide », en haut à droite"));
}

void TutorialPanel::setPage (Page p)
{
    const bool wasOpen = isOpen();
    page = p;
    marker.setVisible (false);
    lastTarget = nullptr;

    if (page == Page::closed)
        shown = {};
    else
        show (makeContent());

    if (isOpen() != wasOpen && onOpenOrClose)
        onOpenOrClose();
}

juce::String TutorialPanel::getFreeProjectName (const juce::File& folder)
{
    const auto name = U ("Mon premier morceau");
    auto freeName = name;

    for (int i = 2; folder.getChildFile (freeName).exists(); ++i)
        freeName = name + " " + juce::String (i);

    return freeName;
}

void TutorialPanel::begin()
{
    tutorialProject = session.getProjectFile();
    takeTrack = {};
    song = juce::File();
    goToStep (0);
}

void TutorialPanel::goToStep (int newStep)
{
    step = juce::jlimit (0, (int) numSteps - 1, newStep);
    stepStarted = juce::Time::getMillisecondCounter();
    loudTicks = 0;
    wentToStart = played = undone = false;
    chainAtStart = 0;

    if (auto t = getVoiceTrack())
        chainAtStart = Session::getChain (*t).size();

    busyAtStart.clear();

    for (auto t : session.getTracks())
        if (! t->getClips().isEmpty())
            busyAtStart.add (t->itemID);

    settings().setValue (answeredProp, true);
    settings().setValue (openProp, true);
    settings().setValue (stepProp, step + 1);
    settings().setValue (projectProp, tutorialProject.getFullPathName());
    settings().setValue (trackProp, takeTrack.toString());
    setPage (Page::steps);
}

void TutorialPanel::next()
{
    if (page == Page::steps && ! isElsewhere())
    {
        if (step + 1 < numSteps)
            return goToStep (step + 1);

        settings().setValue (stepProp, 0);
        settings().setValue (openProp, false);
        return setPage (Page::end);
    }

    if (page == Page::end)
        return close();

    // Tout le reste ouvre un projet : jamais pendant une prise ou un export.
    if (session.isRecording() || session.isExporting())
    {
        if (onMessage)
            onMessage (session.isRecording() ? U ("Arrête d'abord l'enregistrement") : U ("Attends la fin de l'export"));

        return;
    }

    if (page == Page::offer)
    {
        const auto current = session.getProjectFile();

        if (isProjectBlank() && (current == freshProject || current == tutorialProject))
            begin();
        else if (onNewProject)
            onNewProject ([this] { begin(); });

        return;
    }

    // « Reprendre » ou « Y retourner ».
    const auto carryOn = [this] { goToStep (step); };

    if (! isElsewhere())
        carryOn();
    else if (! tutorialProject.existsAsFile())
        setPage (Page::offer);
    else if (onOpenProject)
        onOpenProject (tutorialProject, carryOn);
}

void TutorialPanel::back()
{
    if (page == Page::offer)
        close();
    else if (page == Page::resume)
        setPage (Page::offer);
    else if (page == Page::steps && ! isElsewhere())
        goToStep (step - 1);
}

void TutorialPanel::songExported (const juce::File& f)
{
    if (page == Page::steps && ! isElsewhere())
        song = f;
}

//==============================================================================
bool TutorialPanel::isElsewhere() const     { return session.getProjectFile() != tutorialProject; }

bool TutorialPanel::isProjectBlank() const
{
    const auto tracks = session.getTracks();
    return ! session.hasUnsavedChanges()
            && std::all_of (tracks.begin(), tracks.end(), [] (auto t) { return t->getClips().isEmpty() && Session::getChain (*t).isEmpty(); });
}

te::AudioTrack* TutorialPanel::findTrack (te::EditItemID id) const
{
    for (auto t : session.getTracks())
        if (t->itemID == id)
            return t;

    return nullptr;
}

bool TutorialPanel::hasTake() const
{
    const auto t = findTrack (takeTrack);
    return t != nullptr && ! t->getClips().isEmpty() && ! session.isRecording();
}

te::AudioTrack* TutorialPanel::getVoiceTrack() const
{
    if (auto t = findTrack (takeTrack))
        return t;

    const auto tracks = session.getTracks();

    // L'étape de la voix a été passée : les effets iront sur le dernier son du projet.
    if (page == Page::steps && step > recordStep)
        for (int i = tracks.size(); --i >= 0;)
            if (! tracks[i]->getClips().isEmpty())
                return tracks[i];

    // Avant la prise : une piste vide, de préférence pas la première, prévue pour la musique.
    if (auto t = session.getArmedTrack(); t != nullptr && t->getClips().isEmpty())
        return t;

    for (int i = 1; i < tracks.size(); ++i)
        if (tracks[i]->getClips().isEmpty())
            return tracks[i];

    return ! tracks.isEmpty() && tracks[0]->getClips().isEmpty() ? tracks[0] : nullptr;
}

//==============================================================================
void TutorialPanel::watch()
{
    const auto level = studio.inputMeter.getLevelDb();
    const bool recording = session.isRecording();

    if (recording)
    {
        if (! wasRecording)
        {
            takeLevel = -100.0f;

            if (auto t = session.getArmedTrack())
            {
                takeTrack = t->itemID;
                settings().setValue (trackProp, takeTrack.toString());
            }
        }

        takeLevel = juce::jmax (takeLevel, level);
    }
    else if (wasRecording)
    {
        quietTake = takeLevel < quietDb;
    }

    wasRecording = recording;

    if (level > voiceDb)
        ++loudTicks;

    // Sans micro, le premier son importé pendant l'étape de la voix prend sa place.
    if (step == recordStep && session.getSelectedInput() == nullptr && findTrack (takeTrack) == nullptr)
    {
        for (auto t : session.getTracks())
        {
            if (! t->getClips().isEmpty() && ! busyAtStart.contains (t->itemID))
            {
                takeTrack = t->itemID;
                settings().setValue (trackProp, takeTrack.toString());
                quietTake = false;
                break;
            }
        }
    }

    if (! recording)
    {
        if (session.edit->getTransport().getPosition().inSeconds() < 0.05)
            wentToStart = true;

        // La lecture ne compte que si elle fait entendre ce que l'étape vient de demander.
        const auto voice = getVoiceTrack();
        const bool ready = step == listenStep ? wentToStart : step == presetStep && voice != nullptr && ! Session::getChain (*voice).isEmpty();

        if (session.isPlaying() && ready)
            played = true;
    }

    if (session.edit->getUndoManager().canRedo())
        undone = true;
}

void TutorialPanel::update()
{
    if (! isOpen() || session.edit == nullptr)
        return;

    if (page == Page::steps && ! isElsewhere())
        watch();

    if (const auto content = makeContent(); ! (content == shown))
        show (content);

    moveMarker();
}

//==============================================================================
TutorialPanel::Content TutorialPanel::makeContent() const
{
    Content c;

    switch (page)
    {
        case Page::closed:
            break;

        case Page::offer:
        {
            const auto current = session.getProjectFile();
            c.title = U ("Bienvenue dans Posavoix");
            c.intro = U ("Jamais touché à un logiciel de musique ? Ce tutoriel te montre chaque bouton, jusqu'à ton premier morceau avec ta voix.");
            c.plainList = true;
            c.actions = { { U ("Huit petites étapes, à ton rythme.") },
                          { U ("Tu peux arrêter quand tu veux avec la croix, en haut.") },
                          { U ("Tu le retrouves avec « Aide », en haut à droite.") } };

            if (! (isProjectBlank() && (current == freshProject || current == tutorialProject)))
                c.note = U ("Ton projet ") + quote (session.getProjectName()) + U (" ne change pas : le tutoriel se fait dans un nouveau projet, ")
                           + quote (getFreeProjectName (studio.projectsFolder)) + ".";

            c.back = U ("Plus tard");
            c.next = U ("Commencer");
            break;
        }

        case Page::resume:
            c.title = U ("On reprend ?");
            c.intro = U ("Tu en étais à l'étape ") + juce::String (step + 1) + U (" sur ") + juce::String ((int) numSteps) + U (" : ") + quote (getStepTitle (step)) + ".";
            c.note = U ("« Recommencer » repart de la première étape. Rien n'est effacé.");
            c.back = U ("Recommencer");
            c.next = U ("Reprendre");
            break;

        case Page::steps:
            if (isElsewhere())
            {
                c.title = U ("Un autre projet est ouvert");
                c.intro = U ("Travaille ici autant que tu veux. Le tutoriel t'attend dans ") + quote (tutorialProject.getFileNameWithoutExtension()) + U (", à l'étape ")
                            + juce::String (step + 1) + U (" sur ") + juce::String ((int) numSteps) + ".";
                c.next = U ("Y retourner");
                break;
            }

            c = makeStepContent();
            c.heading = U ("Étape ") + juce::String (step + 1) + U (" sur ") + juce::String ((int) numSteps);
            c.title = getStepTitle (step);
            c.back = step > 0 ? U ("Précédent") : juce::String();
            c.next = c.isComplete() ? U ("Suivant") : U ("Passer l'étape");
            break;

        case Page::end:
            c.title = song != juce::File() ? U ("Bravo, ton morceau est prêt !") : U ("Tu connais l'essentiel !");
            c.intro = song != juce::File() ? U ("Il s'appelle ") + quote (song.getFileName()) + U (". Tu peux l'écouter et l'envoyer.")
                                           : U ("Quand ton morceau te plaît, clique sur « Exporter » pour en faire un fichier.");
            c.plainList = true;
            c.actions = { { U ("Garde ton travail : « Projet », puis « Enregistrer le projet ».") },
                          { U ("Une deuxième voix ? Clique sur « Ajouter une piste ».") },
                          { U ("Des bruitages ? Clique sur « Sons », en haut.") } };
            c.note = U ("Pour refaire le tutoriel ou voir les raccourcis : « Aide », en haut à droite.");
            c.next = U ("Fermer");
            break;
    }

    return c;
}

TutorialPanel::Content TutorialPanel::makeStepContent() const
{
    Content c;
    const auto voice = getVoiceTrack();
    const auto voiceName = quoteName (voice);
    const bool micFound = session.getSelectedInput() != nullptr;
    const bool recording = session.isRecording();
    const bool empty = session.edit->getLength() <= te::TimeDuration();
    const auto chainSize = voice != nullptr ? Session::getChain (*voice).size() : 0;
    const auto header = [&] (bool arm) -> juce::Component* { return voice != nullptr ? studio.arrange.getTrackButton (*voice, arm) : nullptr; };
    const auto warn = [&c] (const juce::String& s)      { c.note = s; c.warning = true; };

    // La première action pas encore faite dit quoi entourer.
    std::vector<juce::Component*> targets;
    const auto add = [&] (const juce::String& text, bool done, juce::Component* target)
    {
        c.actions.push_back ({ text, done });
        targets.push_back (target);
    };

    // Lire depuis la fin du morceau ne ferait rien entendre : on repasse d'abord par le début.
    const auto playTarget = [&]() -> juce::Component*
    {
        const auto position = session.edit->getTransport().getPosition();
        return position.inSeconds() > 0.05 && ! session.isPlaying() ? &studio.toStart : &studio.play;
    };

    const auto openEffects = [&]
    {
        const bool isShown = studio.effects.isVisible() && voice != nullptr && studio.arrange.getSelectedTrack() == voice;
        const bool used = chainSize > (step == effectStep ? chainAtStart : 0);
        add (U ("Sur la piste ") + voiceName + U (", clique sur « FX »."), isShown || used, header (false));
    };

    switch (step)
    {
        case micStep:
            if (! micFound)
            {
                c.intro = U ("Posavoix ne trouve aucun micro pour l'instant.");
                add (U ("Branche ton micro, clique sur « Audio », en bas, puis choisis-le à la ligne « Entrée »."), false, &studio.audioButton);
                c.note = U ("Pas de micro aujourd'hui ? Clique sur « Passer l'étape » : tu mettras un autre son à la place de ta voix.");
                break;
            }

            c.intro = U ("On vérifie d'abord que Posavoix t'entend.");
            add (U ("Parle normalement : la barre à droite de la liste « Micro », en bas à gauche, doit bouger."), loudTicks >= 4, &studio.inputMeter);

            if (loudTicks >= 4)
            {
                c.note = U ("Parfait, ton micro marche. Si la barre devient rouge, éloigne-toi un peu.");
            }
            else if (juce::Time::getMillisecondCounter() - stepStarted > silenceMs)
            {
                warn (U ("Rien ne bouge ? Choisis un autre micro dans la liste. Toujours rien ? Dans les paramètres de Windows, ouvre "
                         "« Confidentialité », puis « Microphone », et autorise les applications de bureau."));
                targets[0] = &studio.inputList;
            }
            break;

        case musicStep:
        {
            const auto tracks = session.getTracks();
            const auto music = std::find_if (tracks.begin(), tracks.end(), [&] (auto t) { return t->itemID != takeTrack && ! t->getClips().isEmpty(); });
            const bool done = music != tracks.end();
            c.intro = U ("Pour chanter par-dessus. Ce n'est pas obligatoire.");
            add (U ("Clique sur « Importer », en haut à gauche, et choisis une musique de ton PC (MP3, WAV, M4A…)."), done, &studio.importButton);
            c.note = done ? U ("Ta musique est sur la piste ") + quoteName (*music) + "."
                          : U ("Pas de musique ? Clique sur « Passer l'étape », ta voix suffit.");
            break;
        }

        case recordStep:
        {
            const bool taken = hasTake();

            if (! micFound && ! recording && ! taken)
            {
                c.intro = U ("Sans micro, on prend un autre son à la place de ta voix.");
                add (U ("Clique sur « Importer », en haut à gauche, et choisis un son de ton PC."), false, &studio.importButton);
                c.note = U ("Tu as branché un micro ? Reviens à la première étape avec « Précédent ».");
                break;
            }

            const auto armed = session.getArmedTrack();
            const bool wrongTrack = armed != nullptr && ! recording && ! taken && ! armed->getClips().isEmpty();
            c.intro = U ("Chaque ligne est une piste. ") + (voice != nullptr ? U ("Ta voix va sur ") + voiceName + "." : U ("Il en faut une vide pour ta voix."));

            if (voice == nullptr)
                add (U ("Clique sur « Ajouter une piste », à gauche."), false, &studio.arrange.getAddTrackButton());

            add (U ("Sur la piste ") + (voice != nullptr ? voiceName : U ("vide")) + U (", clique sur le rond rouge."), recording || taken || (armed != nullptr && ! wrongTrack), header (true));
            add (U ("Clique sur « Enregistrer », le grand rond rouge en haut."), recording || taken, &studio.record);
            add (U ("Chante ou parle, puis reclique dessus pour arrêter."), taken, &studio.record);

            if (wrongTrack && voice != nullptr)
                warn (U ("Attention, il y a déjà un son sur ") + quoteName (armed) + U (". Prends le rond rouge de ") + voiceName + U (" : c'est là que ta voix doit aller."));
            else if (recording)
                c.note = U ("Ça enregistre ! Quelques secondes suffisent.");
            else if (taken && quietTake)
                warn (U ("Posavoix n'a presque rien entendu. Vérifie ton micro à la première étape, reviens au début du morceau et refais la prise."));
            else if (taken)
                c.note = U ("Envie de la refaire ? Clique sur « Revenir au début », puis sur « Enregistrer » : la nouvelle prise remplace l'ancienne.");
            else if (! empty)
                c.note = U ("Mets un casque : sinon, le micro enregistre aussi la musique.");
            break;
        }

        case listenStep:
            c.intro = U ("Écoute ce que tu viens de faire.");
            add (U ("Clique sur « Revenir au début », en haut : le triangle avec une barre."), wentToStart, &studio.toStart);
            add (U ("Clique sur « Lecture », juste à côté. La touche Espace marche aussi."), played, &studio.play);
            c.note = U ("Tu n'entends rien ? Vérifie ton casque et monte le « Volume général », en bas à droite.");
            break;

        case presetStep:
            c.intro = U ("Un preset, c'est un lot d'effets déjà réglés : ta voix change en un clic.");
            openEffects();
            add (U ("En bas, clique sur « Presets », puis choisis « Voix claire »."), chainSize > 0, &studio.effects.getPresetButton());
            add (U ("Clique sur « Revenir au début », puis sur « Lecture », pour entendre la différence."), chainSize > 0 && played, playTarget());
            c.note = chainSize > 0 ? U ("Essaies-en d'autres de la même façon : chaque preset remplace celui d'avant.")
                   : studio.libraryAddress.isEmpty()
                       ? U ("La « Bibliothèque en ligne » n'est pas encore ouverte. Choisis sous « Prêts à l'emploi ».")
                       : U ("La « Bibliothèque en ligne », en haut du même menu, propose les presets des autres.");
            break;

        case effectStep:
            c.intro = U ("Tu peux aussi ajouter les effets un par un.");
            openEffects();
            add (U ("En bas, clique sur « Ajouter un effet », puis choisis « Delay » : ta voix fait de l'écho."), chainSize > chainAtStart, &studio.effects.getAddButton());
            c.note = U ("Pour changer un réglage, tire son bouton rond vers le haut ou vers le bas.");
            break;

        case undoStep:
            c.intro = U ("Cet effet ne te plaît pas ? Enlève-le.");
            add (U ("Clique sur la flèche « Annuler », en haut à gauche, ou appuie sur Ctrl+Z."), undone, &studio.undo);

            if (undone)
                c.note = U ("La flèche d'à côté, « Rétablir », remet ce que tu viens d'annuler.");
            else if (! session.edit->getUndoManager().canUndo())
                warn (U ("Il n'y a rien à annuler pour l'instant. Clique sur « Précédent » et ajoute un effet."));
            else
                c.note = U ("Ça marche pour presque tout : un effet, une prise, une coupure…");
            break;

        case exportStep:
            c.intro = U ("Dernière étape : en faire un fichier à écouter partout.");
            add (U ("Clique sur « Exporter », en haut à droite, choisis MP3, puis clique sur « Enregistrer » dans la fenêtre qui s'ouvre."), song != juce::File(), &studio.exportButton);
            c.note = song != juce::File() ? U ("C'est fait : ") + quote (song.getFileName()) + U (" est dans le dossier ") + quote (getFolderName (song.getParentDirectory())) + "."
                                          : U ("Posavoix crée le fichier, puis ouvre son dossier. Le WAV est plus lourd, mais il a la meilleure qualité.");
            break;

        default:
            break;
    }

    // Une étape passée ne doit pas laisser les suivantes sans explication.
    if (recording && step != recordStep)
    {
        warn (U ("L'enregistrement tourne encore : reclique sur « Enregistrer », en haut, pour l'arrêter."));
        c.target = &studio.record;
        return c;
    }

    if (empty && ! recording && step > recordStep && ! c.isComplete())
        warn (U ("Ton projet n'a pas encore de son. Reviens à l'étape ") + quote (getStepTitle (recordStep)) + U (" avec « Précédent »."));

    for (size_t i = 0; i < targets.size() && c.target == nullptr; ++i)
        if (! c.actions[i].done)
            c.target = targets[i];

    return c;
}

//==============================================================================
void TutorialPanel::show (const Content& c)
{
    const bool sameScreen = c.title == shown.title;
    shown = c;

    title.setText (c.title, 20.0f, true, theme::text);
    intro.setText (c.intro, 15.5f, false, theme::dimText.brighter (0.25f));
    note.setText (c.note, 14.5f, false, c.warning ? theme::solo : theme::dimText.brighter (0.1f));

    while (rows.size() > (int) c.actions.size())
        rows.removeLast();

    while (rows.size() < (int) c.actions.size())
        body.addAndMakeVisible (rows.add (new ActionRow()));

    bool currentFound = c.plainList;

    for (int i = 0; i < rows.size(); ++i)
    {
        auto& row = *rows[i];
        const auto& action = c.actions[(size_t) i];
        row.number = i + 1;
        row.plain = c.plainList;
        row.done = action.done;
        row.current = ! action.done && ! currentFound;
        currentFound = currentFound || row.current;
        row.text.setText (action.text, 15.5f, false, action.done ? theme::dimText : theme::text.darker (0.12f));
        row.setTitle (action.done ? U ("Fait") : juce::String());
        row.repaint();
    }

    nextButton.setButtonText (c.next);
    backButton.setButtonText (c.back);
    backButton.setVisible (c.back.isNotEmpty());

    // Le bouton coloré est celui qu'on attend : pas « Passer l'étape ».
    const bool main = page != Page::steps || isElsewhere() || c.isComplete();
    nextButton.setColour (juce::TextButton::buttonColourId, main ? theme::accent : theme::raised);
    nextButton.setColour (juce::TextButton::textColourOffId, main ? theme::background : theme::text);

    layoutBody();

    if (! sameScreen)
        viewport.setViewPosition (0, 0);

    repaint();
}

void TutorialPanel::layoutBody()
{
    // La barre de défilement n'apparaît que si le texte est trop long pour la fenêtre.
    const auto layout = [this] (int width)
    {
        int y = 0;
        const auto place = [&] (juce::Component& c, int height, int gap) { c.setBounds (0, y, width, height); y += height > 0 ? height + gap : 0; };

        place (title, title.getHeightFor (width), 8);
        place (intro, intro.getHeightFor (width), 12);

        for (auto r : rows)
            place (*r, r->getHeightFor (width), 4);

        y += rows.isEmpty() ? 0 : 8;
        place (note, note.getHeightFor (width), 0);
        body.setSize (width, juce::jmax (1, y));
    };

    layout (viewport.getWidth());

    if (body.getHeight() > viewport.getHeight())
        layout (viewport.getWidth() - viewport.getScrollBarThickness() - 4);
}

void TutorialPanel::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (1).reduced (16, 0);
    auto top = r.removeFromTop (44);
    closeButton.setBounds (top.removeFromRight (30).withSizeKeepingCentre (30, 30).translated (6, 0));

    r.removeFromTop (34);       // l'avancement, dessiné dans paint()
    r.removeFromBottom (14);
    auto bottom = r.removeFromBottom (36);
    backButton.setBounds (bottom.removeFromLeft ((bottom.getWidth() - 8) / 2));
    bottom.removeFromLeft (8);
    nextButton.setBounds (bottom);
    r.removeFromBottom (10);
    viewport.setBounds (r);
    layoutBody();
}

void TutorialPanel::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    g.setColour (juce::Colours::black);
    g.fillRect (0, 0, 1, getHeight());

    auto r = getLocalBounds().withTrimmedLeft (1).reduced (16, 0);
    auto top = r.removeFromTop (44);
    theme::drawEngraved (g, "Tutoriel", top, juce::Justification::centredLeft, 14.0f);

    if (shown.heading.isEmpty())
        return;

    g.setColour (theme::dimText);
    g.setFont (theme::label (14.0f));
    g.drawText (shown.heading, top.withTrimmedRight (34), juce::Justification::centredRight);

    auto bar = r.removeFromTop (18).removeFromTop (4).toFloat();
    const auto width = (bar.getWidth() - 4.0f * (float) (numSteps - 1)) / (float) numSteps;

    for (int i = 0; i < numSteps; ++i)
    {
        g.setColour (i <= step ? theme::accent : theme::accent.withMultipliedBrightness (0.22f));
        g.fillRect (bar.removeFromLeft (width));
        bar.removeFromLeft (4.0f);
    }
}

//==============================================================================
void TutorialPanel::moveMarker()
{
    const auto parent = marker.getParentComponent();
    auto target = shown.target;

    if (parent == nullptr)
        return;

    if (std::exchange (lastTarget, target) != target && target != nullptr && studio.arrange.isParentOf (target))
        if (auto t = getVoiceTrack())
            studio.arrange.scrollToTrack (*t);

    // Rien à entourer si le bouton est caché ou sorti de la partie visible.
    for (auto c = target; c != nullptr && c != parent; c = c->getParentComponent())
    {
        if (! c->isVisible() || c->getParentComponent() == nullptr
             || ! c->getParentComponent()->getLocalBounds().contains (c->getBoundsInParent().getCentre()))
            target = nullptr;

        if (target == nullptr)
            break;
    }

    marker.setVisible (target != nullptr);

    if (target != nullptr)
    {
        marker.setBounds (parent->getLocalArea (target, target->getLocalBounds()).expanded (6));
        marker.toFront (false);
        marker.repaint();
    }
}
