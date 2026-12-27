// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "MainComponent.h"
#include "MediaCodec.h"

namespace
{
    const juce::Identifier lastProjectProp ("studioLastProject");
    constexpr int otherInputID = 100000;
    constexpr int topHeight = 66, bottomHeight = 52;

    juce::String formatTime (double seconds)
    {
        const auto tenths = (juce::int64) std::floor (juce::jmax (0.0, seconds) * 10.0 + 1.0e-6);
        return juce::String::formatted ("%d:%02d.%d", (int) (tenths / 600), (int) ((tenths / 10) % 60), (int) (tenths % 10));
    }

    //==============================================================================
    /** Fenêtre « Audio » : carte son, mono/stéréo et correction du décalage. */
    class AudioSettings  : public juce::Component
    {
    public:
        explicit AudioSettings (Session& s)
            : session (s),
              selector (s.engine.getDeviceManager().deviceManager, 0, maxInputChannels, maxOutputChannels, maxOutputChannels,
                        false, false, true, true)
        {
            advice.setText (U ("Pour chanter avec le moins de retard possible, choisis « ASIO » ou « Windows Audio (Exclusive Mode) », "
                               "avec un casque filaire."), juce::dontSendNotification);
            advice.setColour (juce::Label::textColourId, theme::dimText);

            stereo.setButtonText (U ("Enregistrer en stéréo (laisse décoché pour une voix)"));
            stereo.setToggleState (session.areInputsStereo(), juce::dontSendNotification);
            stereo.onClick = [this] { session.setInputsStereo (stereo.getToggleState()); };

            offsetTitle.setText (U ("Correction du décalage de la voix"), juce::dontSendNotification);
            offset.setSliderStyle (juce::Slider::LinearHorizontal);
            offset.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 24);
            offset.setRange (-300.0, 300.0, 1.0);
            offset.setTextValueSuffix (" ms");
            offset.setDoubleClickReturnValue (true, 0.0);
            offset.setValue (session.getLatencyOffsetMs(), juce::dontSendNotification);
            offset.onValueChange = [this] { session.setLatencyOffsetMs (offset.getValue()); };

            offsetHelp.setText (U ("Le décalage de la carte son est déjà corrigé automatiquement. Si ta voix arrive encore en retard "
                                   "sur le beat, augmente cette valeur, puis refais une prise."), juce::dontSendNotification);
            offsetHelp.setColour (juce::Label::textColourId, theme::dimText);

            advice.setMinimumHorizontalScale (1.0f);
            offsetHelp.setMinimumHorizontalScale (1.0f);

            viewport.setViewedComponent (&selector, false);
            viewport.setScrollBarsShown (true, false);

            for (auto c : std::initializer_list<juce::Component*> { &advice, &viewport, &stereo, &offsetTitle, &offset, &offsetHelp })
                addAndMakeVisible (c);

            setSize (620, 640);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (18);
            advice.setBounds (r.removeFromTop (44));
            offsetHelp.setBounds (r.removeFromBottom (44));
            offset.setBounds (r.removeFromBottom (30));
            offsetTitle.setBounds (r.removeFromBottom (26));
            stereo.setBounds (r.removeFromBottom (34));
            viewport.setBounds (r);
            selector.setSize (r.getWidth() - 14, juce::jmax (selector.getHeight(), r.getHeight()));
        }

    private:
        Session& session;
        juce::Label advice, offsetTitle, offsetHelp;
        juce::Viewport viewport;
        juce::AudioDeviceSelectorComponent selector;
        juce::ToggleButton stereo;
        juce::Slider offset;
    };

    juce::String quoteFile (const juce::String& name)     { return U ("« ") + name + U (" »"); }
    juce::String quoteFile (const juce::File& file)       { return quoteFile (file.getFileName()); }

    //==============================================================================
    /** Progression de l'export, avec un bouton pour annuler. */
    class ExportWindow  : public juce::Component,
                          private juce::Timer
    {
    public:
        explicit ExportWindow (Session& s) : session (&s)
        {
            label.setText (U ("Export de ta chanson en cours…"), juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centred);
            cancel.setButtonText (U ("Annuler"));
            cancel.onClick = [this] { if (session != nullptr) session->cancelExport(); };

            addAndMakeVisible (label);
            addAndMakeVisible (bar);
            addAndMakeVisible (cancel);
            setSize (380, 140);
            startTimerHz (20);
        }

        /** Fermer la fenêtre avec la croix annule aussi : l'export ne doit pas continuer en cachette. */
        ~ExportWindow() override
        {
            if (session != nullptr)
                session->cancelExport();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (18);
            label.setBounds (r.removeFromTop (28));
            cancel.setBounds (r.removeFromBottom (32).withSizeKeepingCentre (110, 32));
            bar.setBounds (r.reduced (0, 6));
        }

    private:
        void timerCallback() override
        {
            progress = session != nullptr ? session->getExportProgress() : 0.0f;

            if (session == nullptr || ! session->isExporting())
                if (auto w = findParentComponentOfClass<juce::DialogWindow>())
                    w->exitModalState (0);
        }

        juce::WeakReference<Session> session;
        double progress = 0.0;
        juce::Label label;
        juce::ProgressBar bar { progress };
        juce::TextButton cancel;
    };
}

//==============================================================================
IconButton::IconButton (Icon i, const juce::String& tip) : juce::Button (tip), icon (i)
{
    setTooltip (tip);
    setTitle (tip);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void IconButton::setIcon (Icon i)
{
    if (std::exchange (icon, i) != i)
        repaint();
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat();
    const bool on = getToggleState();
    theme::drawKey (g, r, on ? (icon == Icon::record ? theme::record : theme::accent) : theme::raised, highlighted, down, on);

    const auto c = r.getCentre().translated (0.0f, down ? 0.5f : -0.5f);
    const auto s = r.getHeight() * 0.2f;
    g.setColour (icon == Icon::record ? (on ? juce::Colours::white : theme::record) : (on ? theme::background : theme::text));

    juce::Path p;

    switch (icon)
    {
        case Icon::play:    p.addTriangle (c.x - s * 0.8f, c.y - s * 1.2f, c.x - s * 0.8f, c.y + s * 1.2f, c.x + s * 1.35f, c.y); break;
        case Icon::stop:    p.addRoundedRectangle (c.x - s, c.y - s, s * 2.0f, s * 2.0f, 2.0f); break;
        case Icon::record:  p.addEllipse (c.x - s * 1.15f, c.y - s * 1.15f, s * 2.3f, s * 2.3f); break;
        case Icon::toStart: p.addRectangle (c.x - s * 1.2f, c.y - s, s * 0.45f, s * 2.0f);
                            p.addTriangle (c.x + s * 1.1f, c.y - s, c.x + s * 1.1f, c.y + s, c.x - s * 0.6f, c.y); break;
        case Icon::loop:
        {
            // Un anneau ouvert en haut à droite, avec sa flèche.
            juce::Path ring;
            ring.addCentredArc (c.x, c.y, s * 1.25f, s * 1.05f, 0.0f, 1.1f, juce::MathConstants<float>::twoPi - 0.15f, true);
            juce::PathStrokeType (s * 0.42f).createStrokedPath (p, ring);
            p.addTriangle (c.x - s * 0.25f, c.y - s * 1.75f, c.x - s * 0.25f, c.y - s * 0.35f, c.x + s * 0.85f, c.y - s * 1.05f);
            break;
        }
        case Icon::metronome:
        {
            // Le boîtier en pyramide, et son balancier qui penche.
            juce::Path box, arm;
            box.addQuadrilateral (c.x - s * 0.5f, c.y - s * 1.45f, c.x + s * 0.5f, c.y - s * 1.45f, c.x + s * 1.2f, c.y + s * 1.45f, c.x - s * 1.2f, c.y + s * 1.45f);
            juce::PathStrokeType (s * 0.3f, juce::PathStrokeType::curved).createStrokedPath (p, box);
            arm.startNewSubPath (c.x, c.y + s * 0.8f);
            arm.lineTo (c.x + s * 1.35f, c.y - s * 1.1f);
            juce::Path stroke;
            juce::PathStrokeType (s * 0.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (stroke, arm);
            p.addPath (stroke);
            break;
        }
    }

    g.fillPath (p);
}

//==============================================================================
MainComponent::MainComponent (te::Engine& engine)
    : session (engine),
      online (engine.getPropertyStorage().getPropertiesFile()),
      toStart (IconButton::Icon::toStart, U ("Revenir au début (Début)")),
      play (IconButton::Icon::play, U ("Lecture / arrêt (Espace)")),
      record (IconButton::Icon::record, U ("Enregistrer (R)")),
      loop (IconButton::Icon::loop, U ("Répéter un passage en boucle (L). Tire les bords de la barre, tout en haut, pour choisir lequel.")),
      clickButton (IconButton::Icon::metronome, U ("Métronome et décompte (M, D)")),
      player (engine.getDeviceManager().deviceManager),
      sounds (session, player, engine.getPropertyStorage().getPropertiesFile())
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);

    projectButton.setButtonText (U ("Projet"));
    projectButton.onClick = [this] { makeProjectMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (projectButton)); };

    importButton.setButtonText (U ("Importer"));
    importButton.setTooltip (U ("Ajouter un beat ou un son au projet"));
    importButton.onClick = [this] { chooseImport(); };

    soundsButton.setButtonText (U ("Sons"));
    soundsButton.setTooltip (U ("Bruitages à écouter et à poser sur ton morceau (B)"));
    soundsButton.onClick = [this] { showSounds (! sounds.isVisible()); };

    keyDisplay.onClick = [this] { toggleKey(); };

    exportButton.setButtonText (U ("Exporter"));
    exportButton.setTooltip (U ("Créer le fichier de ta chanson, en MP3 ou en WAV (Ctrl+E)"));
    exportButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    exportButton.setColour (juce::TextButton::textColourOffId, theme::background);
    exportButton.onClick = [this] { exportSong(); };

    undoButton.setButtonText (juce::String::charToString (0x21b6));
    undoButton.setTooltip (U ("Annuler (Ctrl+Z)"));
    undoButton.onClick = [this] { session.undo(); };
    redoButton.setButtonText (juce::String::charToString (0x21b7));
    redoButton.setTooltip (U ("Rétablir (Ctrl+Y)"));
    redoButton.onClick = [this] { session.redo(); };

    splitButton.setButtonText (U ("Couper"));
    splitButton.setTooltip (U ("Couper le clip en deux, là où est le curseur (S)"));
    splitButton.onClick = [this] { arrange.splitAtPlayhead(); };

    toStart.onClick = [this] { goToStart(); };
    play.onClick = [this] { session.togglePlay(); };
    record.onClick = [this] { toggleRecord(); };

    // L'afficheur : des chiffres ambre sur fond noir.
    for (auto l : { &timeTitle })
    {
        l->setFont (theme::label (10.5f, true).withExtraKerningFactor (0.06f));
        l->setColour (juce::Label::textColourId, theme::dimText);
        l->setBorderSize ({});
        l->setInterceptsMouseClicks (false, false);
    }

    timeTitle.setText (U ("TEMPS"), juce::dontSendNotification);
    time.setFont (theme::label (27.0f, true));
    time.setColour (juce::Label::textColourId, theme::lcd);
    time.setBorderSize ({});
    time.setJustificationType (juce::Justification::centredLeft);

    clickButton.onClick = [this] { makeMetronomeMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clickButton)); };
    loop.onClick = [this] { toggleLoop(); };

    tempoDisplay.onClick = [this] { toggleTempo(); };

    audioButton.setButtonText (U ("Audio"));
    audioButton.setTooltip (U ("Micro, casque et décalage"));
    audioButton.onClick = [this] { showAudioSettings(); };

    helpButton.setButtonText (U ("Aide"));
    helpButton.setTooltip (U ("Le tutoriel et la liste des raccourcis"));
    helpButton.onClick = [this] { makeHelpMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (helpButton)); };

    inputTitle.setText (U ("Micro"), juce::dontSendNotification);
    inputTitle.setColour (juce::Label::textColourId, theme::dimText);
    inputList.setTextWhenNothingSelected (U ("Aucun micro"));
    inputList.setTextWhenNoChoicesAvailable (U ("Aucun micro trouvé"));
    inputList.onChange = [this]
    {
        const auto inputs = session.getInputs();
        const bool chooseOther = inputList.getSelectedId() == otherInputID;

        if (const auto i = inputList.getSelectedItemIndex(); juce::isPositiveAndBelow (i, inputs.size()))
            session.selectInput (inputs[i]->getDeviceID());

        refreshInputList();

        if (chooseOther)
            showAudioSettings();
    };

    monitorButton.setButtonText (U ("S'entendre"));
    monitorButton.setTooltip (U ("Entendre sa voix dans le casque sur la piste armée. À éviter avec des enceintes : risque de larsen."));
    monitorButton.onClick = [this]
    {
        if (! session.setMonitoring (! session.isMonitoring()))
            showMessage (U ("Termine d'abord ta prise : changer ce réglage la couperait"), true);

        refreshTransport();
    };

    latency.setColour (juce::Label::textColourId, theme::dimText);
    latency.setFont (theme::label (13.5f));
    message.setFont (juce::FontOptions (15.5f));
    message.setJustificationType (juce::Justification::centred);
    message.setMinimumHorizontalScale (1.0f);

    masterTitle.setText (U ("Volume général"), juce::dontSendNotification);
    masterTitle.setColour (juce::Label::textColourId, theme::dimText);
    master.setSliderStyle (juce::Slider::LinearHorizontal);
    master.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    master.setRange (-60.0, 6.0, 0.1);
    master.setSkewFactorFromMidPoint (-12.0);
    master.setDoubleClickReturnValue (true, 0.0);
    master.setPopupDisplayEnabled (true, true, nullptr);
    master.textFromValueFunction = [] (double v) { return v <= -60.0 ? U ("Silence") : juce::String (v, 1) + " dB"; };
    master.onValueChange = [this]
    {
        if (session.edit != nullptr)
            if (auto p = session.edit->getMasterVolumePlugin())
                p->setVolumeDb (master.getValue() <= -60.0 ? -100.0f : (float) master.getValue());
    };

    for (auto b : { &projectButton, &importButton, &soundsButton, &exportButton, &undoButton, &redoButton, &splitButton,
                     &audioButton, &monitorButton, &helpButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    inputList.setWantsKeyboardFocus (false);

    for (auto c : std::initializer_list<juce::Component*> { &toStart, &play, &record, &loop, &clickButton, &timeTitle, &time, &tempoDisplay, &keyDisplay, &inputTitle, &inputList,
                                                            &inputMeter, &latency, &message, &masterTitle, &master, &masterMeter, &arrange })
        addAndMakeVisible (c);

    addChildComponent (effects);
    effects.onClose = [this] { showEffects (false); };
    effects.onMessage = [this] (juce::String text, bool isError) { showMessage (text, isError); };
    effects.onShowLibrary = [this] { showLibrary(); };
    effects.onPublish = [this] (const Preset& p) { sharePreset (p); };
    effects.onAskName = [this] (auto title, auto question, auto initial, auto done) { askForName (title, question, initial, done); };

    addChildComponent (sounds);
    sounds.onClose = [this] { showSounds (false); };
    sounds.onMessage = [this] (juce::String text) { showMessage (text); };
    sounds.onAdd = [this] (const Sound& s) { if (session.edit != nullptr) addSound (s, nullptr, session.edit->getTransport().getPosition()); };
    arrange.onSoundDropped = [this] (const Sound& s, te::AudioTrack* track, te::TimePosition start) { player.stop(); addSound (s, track, start); };

    addChildComponent (tutorial);
    addChildComponent (tutorial.getMarker());
    tutorial.onMessage = [this] (juce::String text) { showMessage (text); };
    tutorial.onOpenOrClose = [this]
    {
        if (tutorial.isOpen() && ! hasRoomForBoth())
            showSounds (false);

        helpButton.setToggleState (tutorial.isOpen(), juce::dontSendNotification);
        resized();
    };
    tutorial.onNewProject = [this] (auto next)
    {
        confirmThen ([this, next]
        {
            const auto result = session.createProject (projectsFolder, TutorialPanel::getFreeProjectName (projectsFolder));
            show (result);

            if (result.wasOk())
                next();
        });
    };
    tutorial.onOpenProject = [this] (juce::File file, auto next)
    {
        confirmThen ([this, file, next]
        {
            openProjectFile (file, [next] (bool opened)
            {
                if (opened)
                    next();
            });
        });
    };

    if (auto ui = dynamic_cast<StudioUI*> (&engine.getUIBehaviour()))
    {
        ui->mainWindow = this;
        ui->onWarning = [safe = juce::Component::SafePointer<MainComponent> (this)] (juce::String text)
        {
            if (safe != nullptr)
                safe->showMessage (text, true);
        };
    }

    arrange.onHint = [this] (juce::String text) { showMessage (text); };
    arrange.onShowEffects = [this] (te::AudioTrack& track)
    {
        const bool sameTrack = arrange.getSelectedTrack() == &track;
        arrange.selectTrack (&track);
        showEffects (! (effects.isVisible() && sameTrack));
        arrange.scrollToTrack (track);
    };

    arrange.onLoopChanged = [this] { refreshTransport(); };
    arrange.onFindSound = [this] (te::WaveAudioClip& c) { chooseSoundFor (c.getSourceFileReference().getFile()); };
    arrange.onImport = [this] (auto files, auto track, auto start) { importFiles (files, track, start); };

    session.onKeyChanged = [this] { refreshKey(); arrange.repaint(); findMissingKey(); };
    session.onTempoFound = [this] (const TempoAnalysis& a)
    {
        showMessage (a.isUsable() ? U ("BPM trouvé : ") + ProjectTempo::describe (a.bpm) : U ("Pas de rythme clair dans ce son : écris le BPM ou tape le rythme"));
    };
    session.onExportLevel = [this] (const Session::ExportLevel& level, auto answer) { askAboutLevel (level, answer); };
    session.onKeyFound = [this] (const KeyAnalysis& a) { keyFound (a); };

    session.onProjectClosing = [this]
    {
        if (keyView != nullptr)
            toggleKey();

        if (tempoView != nullptr)
            toggleTempo();

        player.stop();
        masterMeter.setSource (nullptr);
        stopImports();
        inputMeter.setSource (nullptr);
        session.edit->getTransport().removeChangeListener (this);
        arrange.projectClosing();
        effects.setTrack (nullptr);
    };

    session.onProjectOpened = [this]
    {
        session.edit->getTransport().addChangeListener (this);
        arrange.projectOpened();
        rememberProject();
        refreshInputList();
        refreshTransport();
        refreshKey();
        findMissingKey();
        soundsAway.clear();

        for (auto& s : sounds::findMissing (*session.edit))
            soundsAway.push_back (s.file);

        // Une fois le projet affiché : on voit de quels clips il s'agit.
        if (! soundsAway.empty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->askForMissingSounds(); });
    };

    session.onRecordTrackChosen = [this] (te::AudioTrack& chosen, te::AudioTrack* insteadOf)
    {
        arrange.selectTrack (&chosen);
        arrange.scrollToTrack (chosen);

        if (insteadOf != nullptr)
            showMessage (U ("Ta voix s'enregistre sur « ") + chosen.getName() + U (" », pour ne pas effacer « ") + insteadOf->getName() + U (" »"));
    };

    session.onTakeSaved = [this] (const Session::TakeSummary& take)
    {
        if (take.silent)
            explain (U ("Je n'ai rien entendu pendant cette prise : le micro n'a envoyé aucun son.\n\n"
                        "Vérifie que le micro n'est pas coupé (bouton « muet »), qu'il est bien branché, et que c'est le bon dans la liste « Micro », en bas.\n\n"
                        "La prise est quand même gardée. Ctrl+Z l'enlève."));
        else if (! take.movedSounds.isEmpty())
            showMessage (U ("Déplacé sur la piste « Sons » pour ne pas être coupé par ta voix : ") + take.movedSounds.joinIntoString (", "));
        else if (take.replacedOldTake)
            showMessage (U ("Nouvelle prise à la place de l'ancienne. Pour retrouver l'ancienne : Ctrl+Z"));
    };

    session.onTakeInterrupted = [this] (const Session::TakeEnd& end)
    {
        refreshTransport();
        explain (end.explain());
    };

    session.onSilentMicrophone = [this] (bool silent)
    {
        microphoneIsSilent = silent;

        if (silent)
            showMessage (U ("Je n'entends rien. Si tu chantes déjà, vérifie que le micro n'est pas coupé"), true);
        else
            messageTime = 1;        // le message a fait son travail
    };

    session.onAutoSaveFailed = [this] (juce::String why)
    {
        explain (U ("La sauvegarde automatique ne marche plus. ") + why);
    };

    session.onArmChanged = [this] { arrange.refreshHeaders(); };
    session.onInputsChanged = [this] { refreshInputList(); };

    engine.getDeviceManager().addChangeListener (this);
    setSize (1240, 760);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    session.engine.getDeviceManager().removeChangeListener (this);
    delete keyView.getComponent();
    delete tempoView.getComponent();
    stopImports();
    libraryWindow.reset();
    shortcutsWindow.reset();
    session.close();
    session.onProjectClosing = nullptr;
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    const auto top = getLocalBounds().removeFromTop (topHeight), bottom = getLocalBounds().removeFromBottom (bottomHeight);
    theme::drawPanel (g, top);
    theme::drawPanel (g, bottom);
    g.setColour (juce::Colours::black);
    g.fillRect (top.withTop (top.getBottom() - 1));
    g.fillRect (bottom.withHeight (1).translated (0, -1));

    theme::drawWell (g, screen.toFloat(), 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));

    for (auto x : { tempoDisplay.getX() - 3, keyDisplay.getX() - 3 })
        g.fillRect (x, screen.getY() + 7, 1, screen.getHeight() - 15);
}

bool MainComponent::hasRoomForBoth() const
{
    return getWidth() >= 1360;
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (topHeight).reduced (10, 0);
    auto bottom = r.removeFromBottom (bottomHeight).reduced (12, 11);

    // Le tutoriel et les sons poussent le reste au lieu de le recouvrir : aucun bouton n'est jamais caché.
    // Dans une petite fenêtre, les sons prennent la place du tutoriel, qui revient dès qu'on les ferme.
    const bool showTutorial = tutorial.isOpen() && (! sounds.isVisible() || hasRoomForBoth());
    tutorial.setVisible (showTutorial);

    if (showTutorial)
        tutorial.setBounds (r.removeFromRight (TutorialPanel::preferredWidth));

    if (sounds.isVisible())
        sounds.setBounds (r.removeFromRight (SoundPanel::preferredWidth));

    if (effects.isVisible())
        effects.setBounds (r.removeFromBottom (EffectsPanel::preferredHeight));

    arrange.setBounds (r);

    // Tout tient à la largeur minimale ; chaque bouton prend ses aises dans une fenêtre plus grande.
    const auto ease = juce::jlimit (0.0f, 1.0f, (float) (top.getWidth() - 1004) / 200.0f);
    const auto place = [ease] (juce::Rectangle<int>& row, juce::Component& c, int width, int gap, bool fromLeft)
    {
        const auto w = width + juce::roundToInt (ease * 12.0f), space = gap + juce::roundToInt (ease * 3.0f);
        c.setBounds ((fromLeft ? row.removeFromLeft (w) : row.removeFromRight (w)).withSizeKeepingCentre (w, 36));
        fromLeft ? row.removeFromLeft (space) : row.removeFromRight (space);
    };

    auto left = top, right = top;
    place (left, projectButton, 62, 5, true);
    place (left, importButton, 76, 5, true);
    place (left, soundsButton, 52, 10, true);
    place (left, undoButton, 32, 3, true);
    place (left, redoButton, 32, 6, true);
    place (left, splitButton, 62, 0, true);
    place (right, helpButton, 46, 6, false);
    place (right, exportButton, 76, 6, false);
    place (right, clickButton, 40, 0, false);

    // Le transport et l'afficheur sont au milieu, sans jamais toucher les boutons des côtés.
    const int screenWidth = 272 + juce::roundToInt (ease * 44.0f), centreWidth = 4 * 44 + 4 + screenWidth;
    const int free = juce::jmax (0, right.getRight() - left.getX() - centreWidth);
    const int x = juce::jlimit (left.getX() + juce::jmin (6, free / 2), juce::jmax (left.getX() + juce::jmin (6, free / 2), right.getRight() - centreWidth - 6), (getWidth() - centreWidth) / 2);
    auto centre = juce::Rectangle<int> (x, 0, centreWidth, topHeight);

    for (auto b : { &toStart, &play, &record, &loop })
    {
        b->setBounds (centre.removeFromLeft (41).withSizeKeepingCentre (41, 42));
        centre.removeFromLeft (3);
    }

    centre.removeFromLeft (4);
    screen = centre.withWidth (screenWidth).withSizeKeepingCentre (screenWidth, 48);
    auto lcd = screen.reduced (10, 1);
    auto part = lcd.removeFromLeft (98 + juce::roundToInt (ease * 10.0f));
    timeTitle.setBounds (part.removeFromTop (16).withTrimmedTop (3));
    time.setBounds (part.withTrimmedBottom (3));
    lcd.removeFromLeft (3);
    tempoDisplay.setBounds (lcd.removeFromLeft (51).withTrimmedBottom (1));
    lcd.removeFromLeft (3);
    keyDisplay.setBounds (lcd.withRight (screen.getRight() - 3).withTrimmedBottom (1));

    inputTitle.setBounds (bottom.removeFromLeft (50));
    inputList.setBounds (bottom.removeFromLeft (230));
    bottom.removeFromLeft (10);
    inputMeter.setBounds (bottom.removeFromLeft (100).withSizeKeepingCentre (100, 12));
    bottom.removeFromLeft (10);
    monitorButton.setBounds (bottom.removeFromLeft (96));
    bottom.removeFromLeft (8);
    audioButton.setBounds (bottom.removeFromLeft (70));

    auto output = bottom.removeFromRight (160).expanded (0, 5);
    masterMeter.setBounds (output.removeFromTop (12).reduced (5, 0));
    master.setBounds (output.withTrimmedTop (1));
    masterTitle.setBounds (bottom.removeFromRight (112));
    message.setBounds (bottom.reduced (4, 0).expanded (0, 6));      // le message prend la place de la latence quand il s'affiche
    latency.setBounds (bottom.removeFromRight (120));
    repaint();
}

std::vector<Shortcut> MainComponent::makeShortcuts()
{
    using K = juce::KeyPress;
    const auto key = [] (int code) { return K (code, 0, 0); };
    const auto ctrl = [] (int code) { return K (code, juce::ModifierKeys::commandModifier, 0); };
    const auto sound = U ("Écouter et enregistrer"), editing = U ("Montage"), project = U ("Projet"), windows = U ("Fenêtres");

    return { { sound,   U ("Espace"),       U ("Lecture / arrêt"),                              { key (K::spaceKey) },  [this] { session.togglePlay(); } },
             { sound,   "R",                U ("Commencer ou arrêter l'enregistrement"),        { key ('r') },          [this] { toggleRecord(); } },
             { sound,   U ("Début"),        U ("Revenir au début"),                             { key (K::homeKey) },   [this] { goToStart(); } },
             { sound,   "L",                U ("Répéter un passage en boucle, ou arrêter"),     { key ('l') },          [this] { toggleLoop(); } },
             { sound,   "M",                U ("Allumer ou éteindre le métronome"),             { key ('m') },          [this] { toggleMetronome(); } },
             { sound,   "D",                U ("Décompte avant d'enregistrer, ou non"),         { key ('d') },          [this] { toggleCountIn(); } },
             { editing, "S",                U ("Couper le clip au curseur"),                    { key ('s') },          [this] { arrange.splitAtPlayhead(); } },
             { editing, "Ctrl + C",         U ("Copier le clip"),                               { ctrl ('c') },         [this] { arrange.copySelection(); } },
             { editing, "Ctrl + V",         U ("Coller au curseur, sur la piste choisie"),      { ctrl ('v') },         [this] { pasteAtPlayhead(); } },
             { editing, "Ctrl + D",         U ("Dupliquer le clip à la suite"),                 { ctrl ('d') },         [this] { arrange.duplicateSelection(); } },
             { editing, U ("Suppr ou Retour arrière"), U ("Supprimer le clip"),                 { key (K::deleteKey), key (K::backspaceKey) }, [this] { arrange.deleteSelection(); } },
             { editing, "Ctrl + Z",         U ("Annuler"),                                      { ctrl ('z') },         [this] { undoButton.onClick(); } },
             { editing, "Ctrl + Y",         U ("Rétablir"),                                     { ctrl ('y') },         [this] { redoButton.onClick(); } },
             { project, "Ctrl + S",         U ("Enregistrer le projet"),                        { ctrl ('s') },         [this] { saveProject(); } },
             { project, "Ctrl + N",         U ("Nouveau projet"),                               { ctrl ('n') },         [this] { newProject(); } },
             { project, "Ctrl + O",         U ("Ouvrir un projet"),                             { ctrl ('o') },         [this] { openProject(); } },
             { project, "Ctrl + I",         U ("Importer un son"),                              { ctrl ('i') },         [this] { chooseImport(); } },
             { project, "Ctrl + E",         U ("Exporter la chanson"),                          { ctrl ('e') },         [this] { exportSong(); } },
             { windows, "F",                U ("Montrer ou cacher les effets de la piste"),     { key ('f') },          [this] { showEffects (! effects.isVisible()); } },
             { windows, "B",                U ("Montrer ou cacher les sons"),                   { key ('b') },          [this] { showSounds (! sounds.isVisible()); } },
             { windows, "T",                U ("Montrer ou cacher la tonalité du projet"),      { key ('t') },          [this] { toggleKey(); } },
             { windows, "F1",               U ("Montrer ou cacher cette liste"),                { key (K::F1Key) },     [this] { toggleShortcuts(); } },
             { windows, U ("Échap"),        U ("Fermer cette liste ou la bibliothèque en ligne") } };
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    for (auto& s : shortcuts)
        for (auto& press : s.presses)
            if (key == press)
                return s.run(), true;

    return false;
}

void MainComponent::toggleShortcuts()
{
    if (shortcutsWindow == nullptr)
        shortcutsWindow = std::make_unique<ShortcutsWindow> (shortcuts, *this);

    if (shortcutsWindow->isVisible())
        shortcutsWindow->setVisible (false);
    else
        shortcutsWindow->open();
}

void MainComponent::pasteAtPlayhead()
{
    if (session.edit != nullptr)
        arrange.paste (arrange.getSelectedTrack(), session.edit->getTransport().getPosition());
}

void MainComponent::goToStart()
{
    session.returnToStart();
    arrange.scrollToTime ({});
}

void MainComponent::showEffects (bool shouldShow)
{
    effects.setTrack (shouldShow ? arrange.getSelectedTrack() : nullptr);
    effects.setVisible (shouldShow);
    resized();
}

void MainComponent::showSounds (bool shouldShow)
{
    if (sounds.isVisible() == shouldShow)
        return;

    sounds.setVisible (shouldShow);
    soundsButton.setToggleState (shouldShow, juce::dontSendNotification);
    resized();

    if (! shouldShow)
        grabKeyboardFocus();
}

void MainComponent::addSound (const Sound& sound, te::AudioTrack* track, te::TimePosition start)
{
    te::Clip::Ptr clip;
    const bool wasEmpty = session.edit != nullptr && session.edit->getLength() <= te::TimeDuration();
    const auto result = SoundLibrary::addTo (session, sound, track, start, clip);

    if (clip == nullptr)
        return show (result);

    session.selection.selectOnly (clip.get());

    if (wasEmpty)
        arrange.zoomToFit();

    arrange.scrollToTime (start);

    if (const auto on = dynamic_cast<te::AudioTrack*> (clip->getClipTrack()))
    {
        // La nouvelle piste n'est peut-être pas encore affichée.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), t = te::AudioTrack::Ptr (on)]
        {
            if (safe != nullptr && t->state.getParent().isValid())
                safe->arrange.scrollToTrack (*t);
        });

        showMessage (U ("Son ajouté sur « ") + on->getName() + U (" » : ") + sound.name);
    }
}

//==============================================================================
void MainComponent::toggleKey()
{
    if (keyView != nullptr)
    {
        if (auto box = keyView->findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();

        return;
    }

    if (session.edit == nullptr)
        return;

    auto view = std::make_unique<KeyView> (session, player);
    view->onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };
    keyView = view.get();
    keyDisplay.setToggleState (true, juce::dontSendNotification);
    const auto target = keyDisplay.getScreenBounds();
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (view), target, nullptr);

    // La bulle change de hauteur selon ce qu'elle montre. Dans une bande étroite elle reste sous son bouton, au lieu de sauter sur le côté.
    if (const auto display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (target); display != nullptr && display->userArea.getBottom() - target.getBottom() > 600)
    {
        const auto band = juce::Rectangle<int> (box.getWidth() + 20, display->userArea.getHeight()).withCentre ({ target.getCentreX(), display->userArea.getCentreY() });
        box.updatePosition (target, band.constrainedWithin (display->userArea));
    }

    if (keyView != nullptr && keyView->isShowing())
        keyView->grabKeyboardFocus();
}

void MainComponent::toggleTempo()
{
    if (tempoView != nullptr)
    {
        if (auto box = tempoView->findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();

        return;
    }

    if (session.edit == nullptr)
        return;

    auto view = std::make_unique<TempoView> (session);
    view->onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };
    tempoView = view.get();
    tempoDisplay.setToggleState (true, juce::dontSendNotification);
    juce::CallOutBox::launchAsynchronously (std::move (view), tempoDisplay.getScreenBounds(), nullptr);

    if (tempoView != nullptr && tempoView->isShowing())
        tempoView->grabKeyboardFocus();
}

void MainComponent::refreshKey()
{
    keyDisplay.show (KeyStatus::get (session, session.edit != nullptr ? session.edit->getTransport().getPosition().inSeconds() : 0.0));
    keyDisplay.setToggleState (keyView != nullptr, juce::dontSendNotification);
}

void MainComponent::keyFound (const KeyAnalysis& a)
{
    const auto key = session.getKeyAtPlayhead();

    // Le beat a changé, mais la tonalité choisie à la main pour l'ancien est toujours là : seul le musicien peut trancher.
    if (key.has_value() && a.isUsable() && ProjectKey::isChoiceOutdated (*session.edit))
    {
        if (a.getBest() != *key && a.getBest() != key->getRelative())
            showMessage (U ("Nouveau beat en ") + a.getBest().getName() + U (", mais tu avais choisi ") + key->getName() + U (" : clique sur « Tonalité » pour changer"));
    }
    // La bulle montre déjà tout.
    else if (keyView == nullptr)
    {
        if (a.isUsable() && key.has_value())
            showMessage (U ("Tonalité trouvée : ") + key->getName() + (a.status == KeyAnalysis::Status::likely ? U (" (à vérifier à l'oreille)") : juce::String()));
        else if (a.status == KeyAnalysis::Status::unsure && ! key.has_value())
        {
            const auto choices = a.getChoices (2);
            showMessage (U ("Tonalité pas sûre : ") + choices[0].getName() + " ou " + choices[1].getName() + U (" ? Clique sur « Tonalité », en haut, pour choisir"));
        }
    }
    else if (! a.hasKey() && key.has_value())
    {
        showMessage (U ("Pas de notes claires dans ce son : la tonalité du projet ne change pas"));
    }

    refreshKey();
    findMissingKey();
}

/** Quand les sons changent : cherche la tonalité tant que le projet n'en a pas de crédible. */
void MainComponent::findMissingKey()
{
    if (session.edit != nullptr && ! session.isFindingKey() && ! session.isRecording())
        if (const auto file = session.findSoundToAnalyse(); file != juce::File())
            session.findKey (file);
}

//==============================================================================
void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &session.engine.getDeviceManager())
        session.refreshInputs();

    refreshTransport();
}

void MainComponent::refreshInputList()
{
    const auto inputs = session.getInputs();
    const auto selected = session.getSelectedInput();
    const auto device = session.engine.getDeviceManager().deviceManager.getAudioDeviceSetup().inputDeviceName;
    inputList.clear (juce::dontSendNotification);

    for (int i = 0; i < inputs.size(); ++i)
    {
        // Le numéro d'abord : il reste lisible même si le nom de la carte son est long.
        const auto generic = inputs[i]->getAlias().startsWithIgnoreCase ("Input ") && device.isNotEmpty();
        inputList.addItem (generic ? inputs[i]->getAlias().substring (6) + U (" · ") + device : inputs[i]->getAlias(), i + 1);

        if (inputs[i] == selected)
            inputList.setSelectedId (i + 1, juce::dontSendNotification);
    }

    inputList.addSeparator();
    inputList.addItem (U ("Choisir un autre micro…"), otherInputID);

    inputMeter.setSource (selected != nullptr ? &selected->levelMeasurer : nullptr);
}

void MainComponent::refreshTransport()
{
    const bool playing = session.isPlaying(), recording = session.isRecording();
    play.setIcon (playing ? IconButton::Icon::stop : IconButton::Icon::play);
    play.setToggleState (playing, juce::dontSendNotification);
    record.setToggleState (recording, juce::dontSendNotification);
    monitorButton.setToggleState (session.isMonitoring(), juce::dontSendNotification);
    inputList.setEnabled (! recording);
    monitorButton.setEnabled (! recording);     // le moteur arrêterait la prise
    audioButton.setEnabled (! recording);
    projectButton.setEnabled (! recording);
    importButton.setEnabled (! recording);
    exportButton.setEnabled (! recording);

    if (session.edit == nullptr)
        return;

    clickButton.setToggleState (session.isMetronomeOn(), juce::dontSendNotification);
    loop.setToggleState (session.isLooping(), juce::dontSendNotification);

    tempoDisplay.show (TempoStatus::get (session));
    tempoDisplay.setToggleState (tempoView != nullptr, juce::dontSendNotification);

    if (auto p = session.edit->getMasterVolumePlugin(); p != nullptr && ! master.isMouseButtonDown())
        master.setValue (p->getVolumeDb(), juce::dontSendNotification);
}

void MainComponent::timerCallback()
{
    if (session.edit == nullptr)
        return;

    const auto count = session.getCount();
    timeTitle.setText (count > 0 ? U ("PRÊT ?") : U ("TEMPS"), juce::dontSendNotification);
    time.setText (count > 0 ? juce::String (count) : formatTime (juce::jmax (0.0, session.edit->getTransport().getPosition().inSeconds())), juce::dontSendNotification);

    if (effects.isVisible())
        effects.setTrack (arrange.getSelectedTrack());

    // Le BPM, la boucle ou le volume peuvent changer sans que la lecture bouge (analyse finie, Ctrl+Z...).
    refreshKey();
    refreshTransport();
    placeArrivedSounds();
    watchSounds();

    if (session.edit == nullptr)
        return;         // un son attendu était le dernier avant de fermer le projet

    if (auto context = session.edit->getTransport().getCurrentPlaybackContext())
        masterMeter.setSource (&context->masterLevels);

    // Après avoir tapé une valeur dans un réglage, les raccourcis (Espace, S...) doivent remarcher tout de suite.
    if (juce::Component::getCurrentlyFocusedComponent() == nullptr && juce::Component::getCurrentlyModalComponent() == nullptr)
        if (auto peer = getPeer(); peer != nullptr && peer->isFocused())
            grabKeyboardFocus();

    undoButton.setEnabled (session.edit->getUndoManager().canUndo() && ! session.isRecording());
    redoButton.setEnabled (session.edit->getUndoManager().canRedo() && ! session.isRecording());

    auto& dm = session.engine.getDeviceManager();
    auto device = dm.deviceManager.getCurrentAudioDevice();
    latency.setText (device == nullptr ? U ("Pas de carte son")
                                       : U ("Latence ") + juce::String (juce::roundToInt (dm.getRecordAdjustmentMs())) + " ms",
                     juce::dontSendNotification);

    if (messageTime != 0 && ! microphoneIsSilent && juce::Time::getMillisecondCounter() - messageTime > 6000)
    {
        messageTime = 0;
        message.setText ({}, juce::dontSendNotification);
        latency.setVisible (true);
    }

    tutorial.update();

    const auto title = session.getProjectName() + (session.hasUnsavedChanges() ? " *" : "");

    if (title != lastTitle)
    {
        lastTitle = title;

        if (onTitleChanged)
            onTitleChanged (title);
    }
}

LibraryWindow& MainComponent::showLibrary()
{
    if (libraryWindow == nullptr)
    {
        libraryWindow = std::make_unique<LibraryWindow> (online, session, *this);
        auto& view = libraryWindow->getView();
        view.onAskText = [this] (auto title, auto question, auto initial, auto done) { askForName (title, question, initial, done); };
        view.onTry = [this] (const Preset& p)
        {
            if (arrange.getSelectedTrack() == nullptr)
                return libraryWindow->getView().say (U ("Choisis d'abord une piste dans le studio."), true);

            showEffects (true);
            effects.applyPreset (p);
        };
    }

    libraryWindow->open();
    return *libraryWindow;
}

void MainComponent::sharePreset (const Preset& preset)
{
    auto view = std::make_unique<PublishView> (online, preset);
    view->onPublished = [this] (juce::String text)
    {
        showMessage (text);

        if (libraryWindow != nullptr && libraryWindow->isVisible())
            libraryWindow->getView().showTab (LibraryView::Tab::mine);
    };

    showDialog (std::move (view), U ("Partager en ligne"));
}

void MainComponent::showDialog (std::unique_ptr<juce::Component> content, const juce::String& title, bool escapeCloses)
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = title;
    o.dialogBackgroundColour = theme::panel;
    o.content.setOwned (content.release());
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = escapeCloses;
    o.useNativeTitleBar = true;
    o.resizable = false;

    if (auto window = o.launchAsync())
        theme::darkenTitleBar (*window);
}

void MainComponent::showMessage (const juce::String& text, bool isError)
{
    // La bibliothèque peut cacher le bas du studio.
    if (libraryWindow != nullptr && libraryWindow->isVisible())
        libraryWindow->getView().say (text, isError);

    message.setColour (juce::Label::textColourId, isError ? theme::record : theme::accent);
    message.setText (text, juce::dontSendNotification);
    latency.setVisible (false);
    messageTime = juce::Time::getMillisecondCounter();
}

void MainComponent::show (const juce::Result& result)
{
    if (result.failed() && result.getErrorMessage().isNotEmpty())
        explain (result.getErrorMessage());
}

void MainComponent::explain (const juce::String& text)
{
    // Avec une fonction de rappel, même vide, la fenêtre ne bloque pas le reste du logiciel.
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::WarningIcon, "Posavoix", text, "OK", this),
                                  [] (int) {});
}

//==============================================================================
void MainComponent::openInitialProject (const juce::File& requested)
{
    auto file = requested;

    if (! file.existsAsFile())
        file = juce::File::createFileWithoutCheckingPath (session.engine.getPropertyStorage().getPropertiesFile()
                                                              .getValue (lastProjectProp));

    if (file == juce::File())
        return createFirstProject();

    // Renommé ou déplacé : il vaut mieux que ses copies de secours, restées à l'ancienne place.
    if (! file.existsAsFile())
        if (const auto moved = sounds::findMovedProject (file, projectsFolder); moved != juce::File() || rescue::findBestCopy (file) == juce::File())
            return askForMovedProject (file, moved);

    openProjectFile (file, [this] (bool opened)
    {
        if (opened)
            tutorial.offer();
        else
            createFirstProject();
    });
}

/** Le dernier projet n'est plus à sa place. Ouvrir un projet vide sans rien dire ferait croire que tout est perdu. */
void MainComponent::askForMovedProject (const juce::File& project, const juce::File& found)
{
    const auto drive = sounds::getMissingDrive (project);
    const auto name = U ("« ") + project.getFileNameWithoutExtension() + U (" »");
    const bool canRetry = drive.isNotEmpty() && found == juce::File();
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this);

    if (found != juce::File())
        options = options.withMessage (U ("Ton projet ") + name + U (" a changé de place ou de nom. Je pense l'avoir retrouvé ici :\n\n") + found.getFullPathName()
                                         + U ("\n\nDernier enregistrement : ") + rescue::describe (found.getLastModificationTime()) + ".")
                         .withButton (U ("L'ouvrir"));
    else if (canRetry)
        options = options.withMessage (U ("Ton projet ") + name + U (" est sur le disque ") + drive + U (", qui n'est pas branché.\n\nBranche-le, puis clique sur « Réessayer »."))
                         .withButton (U ("Réessayer"));
    else
        options = options.withMessage (U ("Je ne retrouve pas ton projet ") + name + U (". Il était ici :\n\n") + project.getFullPathName()
                                         + U ("\n\nIl a peut-être été déplacé, renommé ou effacé. Si tu sais où il est, montre-le-moi. Regarde aussi dans la corbeille."));

    options = options.withButton (found != juce::File() || canRetry ? U ("Chercher ailleurs…") : U ("Le retrouver…")).withButton (U ("Nouveau projet"));
    juce::Component::SafePointer<MainComponent> safe (this);

    juce::AlertWindow::showAsync (options, [safe, project, found, canRetry] (int button)
    {
        if (safe == nullptr)
            return;

        // Sans la première proposition, les boutons commencent à « Le retrouver ».
        if (found == juce::File() && ! canRetry && button > 0)
            ++button;

        if (button == 1 && canRetry)
            return safe->openInitialProject (project);

        if (button == 1)
            return safe->openProjectFile (found, [safe, project, found] (bool opened)
            {
                if (safe != nullptr && opened)
                    safe->tutorial.offer();
                else if (safe != nullptr)
                    safe->chooseMovedProject (project, found);
            });

        if (button == 2)
            return safe->chooseMovedProject (project, found);

        safe->createFirstProject();
    });
}

void MainComponent::chooseMovedProject (const juce::File& project, const juce::File& found)
{
    chooser = std::make_unique<juce::FileChooser> (U ("Où est « ") + project.getFileNameWithoutExtension() + U (" » ?"), projectsFolder, juce::String ("*") + Session::fileExtension);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, project, found] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return askForMovedProject (project, found);

        juce::Component::SafePointer<MainComponent> safe (this);
        openProjectFile (c.getResult(), [safe, project, found] (bool opened)
        {
            if (safe != nullptr && opened)
                safe->tutorial.offer();
            else if (safe != nullptr)
                safe->askForMovedProject (project, found);
        });
    });
}

//==============================================================================
/** Une clé USB rebranchée, un fichier remis à sa place : on le remarque tout seul. */
void MainComponent::watchSounds()
{
    if (session.edit == nullptr || session.isRecording() || session.isExporting() || --ticksUntilWatch > 0)
        return;

    ticksUntilWatch = 40;
    std::vector<juce::File> away;

    for (auto& s : sounds::findMissing (*session.edit))
        away.push_back (s.file);

    if (away == soundsAway)
        return;

    const auto before = std::exchange (soundsAway, away);
    const auto isIn = [] (auto& list, auto& f) { return std::find (list.begin(), list.end(), f) != list.end(); };

    for (auto& f : before)
        if (! isIn (away, f) && f.existsAsFile())
        {
            sounds::replace (*session.edit, f, f);
            showMessage (U ("« ") + f.getFileNameWithoutExtension() + U (" » est de retour"));
        }

    for (auto& f : away)
        if (! isIn (before, f))
        {
            session.engine.getAudioFileManager().forceFileUpdate (te::AudioFile (session.engine, f));
            showMessage (U ("Le fichier de « ") + f.getFileNameWithoutExtension() + U (" » a disparu : on ne l'entend plus. « Projet », « Retrouver les sons »"));
        }

    arrange.refreshWaves();
}

static juce::String quoteNames (const juce::StringArray& names)
{
    auto list = names;

    if (const auto more = list.size() - 6; more > 0)
    {
        list.removeRange (6, more);
        return U ("« ") + list.joinIntoString (U (" », « ")) + U (" » et ") + juce::String (more) + (more > 1 ? " autres" : " autre");
    }

    return U ("« ") + list.joinIntoString (U (" », « ")) + U (" »");
}

void MainComponent::askForMissingSounds()
{
    if (session.edit == nullptr || isSearchingSounds)
        return;

    juce::StringArray names;

    for (auto& s : sounds::findMissing (*session.edit))
        names.add (s.name);

    if (names.isEmpty())
        return;

    const auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Posavoix").withAssociatedComponent (this)
                            .withMessage ((names.size() > 1 ? U ("Il manque ") + juce::String (names.size()) + U (" sons dans ce projet : ") : U ("Il manque un son dans ce projet : ")) + quoteNames (names)
                                            + (names.size() > 1 ? U (".\n\nLeurs fichiers ont été déplacés, renommés ou effacés. Tant qu'ils manquent, on ne les entend pas.")
                                                                : U (".\n\nSon fichier a été déplacé, renommé ou effacé. Tant qu'il manque, on ne l'entend pas."))
                                            + U ("\n\nMontre-moi le dossier où chercher : je regarde aussi dans ses sous-dossiers, et je remets ce que je trouve à sa place. Le reste du projet n'a pas bougé."))
                            .withButton (U ("Choisir un dossier…")).withButton (U ("Plus tard"));
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (options, [safe] (int button) { if (safe != nullptr && button == 1) safe->chooseFolderOfSounds(); });
}

void MainComponent::chooseFolderOfSounds()
{
    chooser = std::make_unique<juce::FileChooser> (U ("Dossier où chercher les sons"), projectsFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
    {
        if (c.getResult().isDirectory())
            searchSounds (c.getResult());
    });
}

void MainComponent::searchSounds (const juce::File& folder)
{
    if (session.edit == nullptr || isSearchingSounds)
        return;

    isSearchingSounds = true;
    showMessage (U ("Je cherche dans « ") + folder.getFileName() + U (" »…"));

    // Fermer le projet arrête la recherche : elle n'a encore rien changé.
    importPool.addJob ([safe = juce::Component::SafePointer<MainComponent> (this), missing = sounds::findMissing (*session.edit), folder, project = session.getProjectName(), stopped = importsStopped]
    {
        const auto start = juce::Time::getMillisecondCounter();
        const auto isTooLong = [start] { return juce::Time::getMillisecondCounter() - start > 60000; };
        const auto files = sounds::search (missing, folder, project, true, [&] { return *stopped || isTooLong(); });
        std::vector<std::pair<MissingSound, juce::File>> found;
        juce::StringArray notFound;

        for (size_t i = 0; i < missing.size(); ++i)
            if (files[i] != juce::File())
                found.push_back ({ missing[i], files[i] });
            else
                notFound.add (missing[i].name);

        auto rest = juce::String();

        if (! notFound.isEmpty())
            rest = (isTooLong() ? U ("Ce dossier est trop grand, alors j'ai arrêté de chercher avant la fin. Choisis un dossier plus précis.\n\nPas encore trouvé : ")
                                : U ("Je n'ai pas trouvé, ou je ne suis pas sûr que ce soit le bon fichier : ")) + quoteNames (notFound)
                     + U (".\n\nTu peux essayer un autre dossier, ou choisir toi-même le fichier : clic droit sur le clip, puis « Retrouver ce son ».");

        juce::MessageManager::callAsync ([safe, stopped, found, rest]
        {
            if (safe == nullptr || *stopped)
                return;

            safe->isSearchingSounds = false;
            safe->bringBack (found, rest);
        });
    });
}

void MainComponent::bringBack (std::vector<std::pair<MissingSound, juce::File>> found, juce::String notFound)
{
    if (session.edit == nullptr)
        return;

    if (found.empty())
        return explain (notFound);

    ++importsRunning;

    importPool.addJob ([safe = juce::Component::SafePointer<MainComponent> (this), found, notFound, folder = session.getProjectFile().getParentDirectory(), audio = session.getAudioFolder(), stopped = importsStopped]
    {
        std::vector<std::pair<juce::File, juce::File>> ready;
        juce::StringArray names, problems;

        for (auto& [sound, file] : found)
        {
            // Déjà dans le projet : une copie de plus ne servirait à rien.
            auto result = file;

            if (! file.isAChildOf (folder) || ! file.hasFileExtension ("wav"))
                if (const auto r = Session::bringSoundBack (file, sound.file, audio, result, [stopped] (float) { return ! *stopped; }); r.failed())
                {
                    problems.add (r.getErrorMessage());
                    continue;
                }

            if (sounds::getSeconds (result) < sound.seconds - 0.1)
                problems.add (U ("« ") + file.getFileName() + U (" » est plus court que le son d'avant : la fin du clip reste vide."));

            ready.push_back ({ sound.file, result });
            names.add (sound.name);
        }

        juce::MessageManager::callAsync ([safe, stopped, ready, names, problems, notFound]
        {
            if (safe == nullptr || *stopped)
                return;

            safe->arrivedSounds.push_back ([safe, ready, names, problems, notFound]
            {
                for (auto& [missing, file] : ready)
                    sounds::replace (*safe->session.edit, missing, file);

                safe->soundsAway.clear();

                for (auto& s : sounds::findMissing (*safe->session.edit))
                    safe->soundsAway.push_back (s.file);

                safe->arrange.refreshWaves();

                if (! names.isEmpty())
                    safe->showMessage ((names.size() > 1 ? U ("Sons retrouvés : ") : U ("Son retrouvé : ")) + quoteNames (names));

                if (notFound.isNotEmpty() || ! problems.isEmpty())
                    safe->explain ((problems.joinIntoString ("\n\n") + "\n\n" + notFound).trim());
            });
            safe->placeArrivedSounds();
        });
    });
}

void MainComponent::chooseSoundFor (const juce::File& missing)
{
    chooser = std::make_unique<juce::FileChooser> (U ("Où est « ") + missing.getFileNameWithoutExtension() + U (" » ?"), projectsFolder, Session::getImportWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, missing] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File() || session.edit == nullptr)
            return;

        for (auto& s : sounds::findMissing (*session.edit))
            if (s.file == missing)
                return bringBack ({ { s, c.getResult() } }, {});
    });
}

//==============================================================================
void MainComponent::createFirstProject()
{
    const auto result = session.createProject (projectsFolder, projectsFolder.getNonexistentChildFile (U ("Mon projet"), {}, false).getFileName());
    show (result);

    if (result.wasOk())
    {
        tutorial.setFreshProject (session.getProjectFile());
        tutorial.offer();
    }
}

void MainComponent::openProjectFile (const juce::File& file, std::function<void (bool)> done)
{
    const bool healthy = rescue::read (file) != nullptr;
    const auto found = rescue::find (file);
    const auto copy = healthy ? juce::File() : rescue::findBestCopy (file);

    if (healthy ? ! found.has_value() : copy == juce::File())
    {
        const auto result = session.openProject (file);
        show (result);

        if (done)
            done (result.wasOk());

        return;
    }

    juce::Component::SafePointer<MainComponent> safe (this);
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this);
    const auto name = U ("« ") + file.getFileNameWithoutExtension() + U (" »");

    if (! healthy)
    {
        const auto what = file.existsAsFile() ? U ("Le fichier du projet ") + name + U (" est abîmé. Ça arrive après une coupure de courant ou un écran bleu.")
                                              : U ("Le fichier du projet ") + name + U (" a disparu.");

        options = options.withMessage (what + U ("\n\nPosavoix en a gardé une copie : ") + rescue::describe (copy.getLastModificationTime()) + ".")
                         .withButton (U ("Ouvrir la copie")).withButton (U ("Annuler"));

        return juce::AlertWindow::showAsync (options, [safe, file, copy, done] (int button)
        {
            if (safe != nullptr && button == 1)
                safe->recoverProject (file, copy, done);
            else if (safe != nullptr && done)
                done (false);
        });
    }

    options = options.withMessage (U ("Posavoix s'est arrêté d'un coup la dernière fois, mais ton travail sur ") + name + U (" a été gardé.\n\n")
                                     + U ("Travail gardé : ") + rescue::describe (found->time) + (found->hasTake ? U (", avec la prise en cours") : juce::String())
                                     + U ("\nDernière version enregistrée : ") + rescue::describe (file.getLastModificationTime())
                                     + U ("\n\nCelle que tu ne prends pas reste dans « Projet », « Revenir à une version précédente »."))
                     .withButton (U ("Récupérer mon travail")).withButton (U ("Garder la version enregistrée"));

    juce::AlertWindow::showAsync (options, [safe, file, done] (int button)
    {
        if (safe == nullptr)
            return;

        if (button == 1)
            return safe->recoverProject (file, rescue::getLiveFile (file), done);

        if (const auto kept = rescue::setAside (file); kept.failed())
            safe->show (kept);

        const auto result = safe->session.openProject (file);
        safe->show (result);

        if (done)
            done (result.wasOk());
    });
}

void MainComponent::recoverProject (const juce::File& file, const juce::File& copy, std::function<void (bool)> done)
{
    Session::Recovered recovered;
    const auto result = session.recoverProject (file, copy, recovered);
    const bool opened = session.edit != nullptr && session.getProjectFile() == file;
    show (result);

    if (opened)
        showMessage (recovered.takeSeconds > 0.0 ? U ("Travail récupéré, avec ta prise de ") + formatTime (recovered.takeSeconds).upToFirstOccurrenceOf (".", false, false)
                                                     + U (" sur « ") + recovered.takeTrack + U (" »")
                                                 : U ("Travail récupéré"));

    if (done)
        done (opened);
}

void MainComponent::goBackTo (const rescue::Version& version)
{
    juce::Component::SafePointer<MainComponent> safe (this);
    const auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this)
                            .withMessage (U ("Revenir à cette version de ton projet ?\n\n") + version.label
                                            + U ("\n\nLa version actuelle ne sera pas perdue : elle rejoindra la liste des versions précédentes."))
                            .withButton (U ("Revenir à cette version")).withButton (U ("Annuler"));

    juce::AlertWindow::showAsync (options, [safe, file = session.getProjectFile(), copy = version.file] (int button)
    {
        if (safe != nullptr && button == 1 && safe->session.getProjectFile() == file && ! safe->session.isRecording() && ! safe->session.isExporting())
            safe->recoverProject (file, copy, {});
    });
}

void MainComponent::rememberProject()
{
    session.engine.getPropertyStorage().getPropertiesFile().setValue (lastProjectProp, session.getProjectFile().getFullPathName());
}

void MainComponent::confirmThen (std::function<void()> next)
{
    if (session.isExporting())
    {
        session.onExportEnded = [this, next] { confirmThen (next); };
        session.cancelExport();
        return;
    }

    if (session.isRecording())
        show (session.toggleRecord());

    placeArrivedSounds();

    // Un import coupé en route serait un son perdu sans un mot : on le laisse finir, puis on continue tout seul.
    if (importsRunning > 0)
    {
        showMessage (U ("J'attends la fin de l'import, puis je continue…"));
        whenImported = [this, next] { confirmThen (next); };
        return;
    }

    session.settleChanges();

    if (! session.hasUnsavedChanges())
        return next();

    const auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                            .withTitle ("Posavoix")
                            .withMessage (U ("Enregistrer les modifications de « ") + session.getProjectName() + U (" » ?"))
                            .withButton (U ("Enregistrer"))
                            .withButton (U ("Ne pas enregistrer"))
                            .withButton (U ("Annuler"))
                            .withAssociatedComponent (this);

    juce::Component::SafePointer<MainComponent> safe (this);

    juce::AlertWindow::showAsync (options, [safe, next] (int button)
    {
        if (safe == nullptr || button == 0)     // 1 = enregistrer, 2 = ne pas enregistrer, 0 = annuler
            return;

        if (button == 1)
        {
            if (const auto result = safe->session.save(); result.failed())
                return safe->show (result);
        }

        next();
    });
}

void MainComponent::askForName (const juce::String& title, const juce::String& text, const juce::String& initial,
                                std::function<void (juce::String)> done)
{
    nameWindow = std::make_unique<juce::AlertWindow> (title, text, juce::MessageBoxIconType::NoIcon, this);
    nameWindow->addTextEditor ("nom", initial);
    nameWindow->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    nameWindow->addButton (U ("Annuler"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    nameWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this, done] (int button)
    {
        const auto name = nameWindow->getTextEditorContents ("nom");
        nameWindow->setVisible (false);

        if (button == 1)
            done (name);
    }), false);
}

juce::PopupMenu MainComponent::makeProjectMenu()
{
    juce::PopupMenu m;
    m.addItem (juce::PopupMenu::Item (U ("Nouveau projet…")).setAction ([this] { newProject(); }));
    m.addItem (juce::PopupMenu::Item (U ("Ouvrir un projet…")).setAction ([this] { openProject(); }));
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item (U ("Enregistrer le projet   (Ctrl+S)")).setAction ([this] { saveProject(); }));
    m.addItem (juce::PopupMenu::Item (U ("Enregistrer une copie sous…")).setAction ([this] { saveProjectAs(); }));

    juce::PopupMenu versions;

    for (auto& v : rescue::findVersions (session.getProjectFile()))
        versions.addItem (juce::PopupMenu::Item (v.label + (v.wasSaved ? juce::String() : U ("   (pas enregistrée)"))).setAction ([this, v] { goBackTo (v); }));

    if (! soundsAway.empty())
        m.addItem (juce::PopupMenu::Item (U ("Retrouver les sons qui manquent…")).setAction ([this] { askForMissingSounds(); }));

    m.addSubMenu (U ("Revenir à une version précédente"), versions, versions.getNumItems() > 0 && ! session.isExporting());
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item (U ("Afficher le dossier du projet")).setAction ([this] { session.getProjectFile().revealToUser(); }));
    return m;
}

juce::PopupMenu MainComponent::makeHelpMenu()
{
    juce::PopupMenu m;
    m.addItem (juce::PopupMenu::Item (U ("Tutoriel")).setTicked (tutorial.isOpen())
                  .setAction ([this] { if (tutorial.isOpen()) tutorial.close(); else tutorial.open(); }));
    m.addItem (juce::PopupMenu::Item (U ("Raccourcis   (F1)")).setAction ([this] { toggleShortcuts(); }));
    return m;
}

void MainComponent::newProject()
{
    if (session.isRecording() || session.isExporting())
        return;

    confirmThen ([this]
    {
        askForName (U ("Nouveau projet"), U ("Nom de ta chanson :"),
                    projectsFolder.getNonexistentChildFile (U ("Mon projet"), {}, false).getFileName(),
                    [this] (juce::String name) { show (session.createProject (projectsFolder, name)); });
    });
}

void MainComponent::openProject()
{
    if (session.isRecording() || session.isExporting())
        return;

    confirmThen ([this]
    {
        chooser = std::make_unique<juce::FileChooser> (U ("Ouvrir un projet"), projectsFolder,
                                                       juce::String ("*") + Session::fileExtension);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& c)
                              {
                                  if (c.getResult() != juce::File())
                                      openProjectFile (c.getResult());
                              });
    });
}

void MainComponent::saveProject()
{
    if (session.isRecording())
        return;

    const auto result = session.save();
    show (result);

    if (result.wasOk())
        showMessage (U ("Projet enregistré"));
}

void MainComponent::saveProjectAs()
{
    askForName (U ("Enregistrer une copie"), U ("Nom de la copie :"), session.getProjectName() + " 2",
                [this] (juce::String name)
                {
                    const auto result = session.saveCopyAs (name);
                    show (result);

                    if (result.wasOk())
                        showMessage (U ("Copie créée : ") + session.getProjectName());
                });
}

//==============================================================================
void MainComponent::chooseImport()
{
    if (session.edit == nullptr || session.isRecording())
        return;

    chooser = std::make_unique<juce::FileChooser> (U ("Importer un beat ou un son"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   Session::getImportWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
                          {
                              importFiles (c.getResults(), arrange.getSelectedTrack(), {});
                          });
}

void MainComponent::importFiles (juce::Array<juce::File> files, te::AudioTrack* target, te::TimePosition start)
{
    if (session.edit == nullptr || files.isEmpty() || session.isRecording() || session.isExporting())
        return;

    juce::Component::SafePointer<MainComponent> safe (this);
    const auto folder = session.getAudioFolder();
    const auto projectFile = session.getProjectFile();
    auto targetID = target != nullptr ? target->itemID : te::EditItemID();
    showMessage (files.size() > 1 ? U ("Import des sons…") : U ("Import du son…"));

    for (auto& file : files)
    {
        ++importsRunning;

        // La conversion d'un MP3 prend un instant : elle se fait en arrière-plan pour ne pas figer la fenêtre.
        importPool.addJob ([safe, file, folder, targetID, start, stopped = importsStopped]
        {
            juce::File copied;
            const auto result = Session::copyAudioIntoFolder (file, folder, copied, [stopped] (float) { return ! *stopped; });
            const auto tempo = result.wasOk() ? ProjectTempo::combine (TempoFinder::analyse (copied), TempoFinder::fromFileName (file.getFileNameWithoutExtension())) : TempoAnalysis();

            const auto place = [safe, file, copied, result, targetID, start, tempo]
            {
                auto& s = safe->session;

                if (result.failed())
                    return safe->show (result);

                te::AudioTrack* track = nullptr;

                for (auto t : s.getTracks())
                    if (t->itemID == targetID)
                        track = t;

                // Jamais de superposition par surprise : si la place est prise, le son va sur une nouvelle piste.
                const auto length = te::TimeDuration::fromSeconds (te::AudioFile (s.engine, copied).getLength());
                const te::TimeRange range (start, length);

                if (track != nullptr)
                    for (auto c : track->getClips())
                        if (c->getEditTimeRange().overlaps (range))
                            track = nullptr;

                s.edit->getUndoManager().beginNewTransaction();

                if (track == nullptr)
                    track = s.addTrack (file.getFileNameWithoutExtension());

                const bool wasEmpty = s.edit->getLength() <= te::TimeDuration();

                const auto clip = track != nullptr ? s.insertClip (*track, copied, file.getFileNameWithoutExtension(), start) : te::WaveAudioClip::Ptr();

                if (clip == nullptr)
                    return safe->show (juce::Result::fail (U ("Ce son n'a pas pu être ajouté : ") + file.getFileName()));

                Session::markAsImported (*clip);

                if (wasEmpty)
                    safe->arrange.zoomToFit();

                const auto oldBpm = s.getBpm();
                s.setFoundTempo (copied, tempo);
                safe->showMessage (U ("Son importé : ") + file.getFileNameWithoutExtension() + safe->describeNewTempo (tempo, oldBpm));
            };

            juce::MessageManager::callAsync ([safe, stopped, place]
            {
                if (safe == nullptr || *stopped)
                    return;

                safe->arrivedSounds.push_back (place);
                safe->placeArrivedSounds();
            });
        });

        targetID = {};      // les fichiers suivants vont chacun sur leur propre piste
    }
}

void MainComponent::placeArrivedSounds()
{
    // Pendant une prise, un son qui arrive attend : ajouter une piste obligerait le moteur à tout recalculer sous la voix.
    while (! arrivedSounds.empty() && ! session.isRecording())
    {
        const auto place = arrivedSounds.front();
        arrivedSounds.erase (arrivedSounds.begin());
        --importsRunning;
        place();
    }

    if (importsRunning == 0 && whenImported != nullptr)
        std::exchange (whenImported, nullptr)();
}

void MainComponent::stopImports()
{
    *importsStopped = true;
    importPool.removeAllJobs (true, 10000);
    importsStopped = std::make_shared<std::atomic<bool>> (false);
    arrivedSounds.clear();
    importsRunning = 0;
    isSearchingSounds = false;
    whenImported = nullptr;
}

juce::String MainComponent::describeNewTempo (const TempoAnalysis& found, double oldBpm) const
{
    if (! found.isUsable())
        return {};

    // Le choix à la main reste, même quand le beat change : seul le musicien peut trancher.
    if (const auto manual = ProjectTempo::getManual (*session.edit); manual.has_value())
        return ProjectTempo::isChoiceOutdated (*session.edit) && std::abs (*manual - found.bpm) > 0.5
                 ? U (" (") + ProjectTempo::describe (found.bpm) + U (" BPM, mais tu avais choisi ") + ProjectTempo::describe (*manual) + U (" : clique sur « BPM » pour changer)") : juce::String();

    if (const auto current = ProjectTempo::getFound (*session.edit); ! current.has_value() || std::abs (current->analysis.bpm - found.bpm) > 0.01 || std::abs (oldBpm - found.bpm) < 0.01)
        return {};

    return U (" – BPM trouvé : ") + ProjectTempo::describe (found.bpm) + (found.status == TempoAnalysis::Status::sure ? juce::String() : U (", à vérifier"));
}

juce::PopupMenu MainComponent::makeMetronomeMenu()
{
    juce::PopupMenu m;
    m.addItem (juce::PopupMenu::Item (U ("Métronome : un clac à chaque temps   (M)")).setTicked (session.isMetronomeOn()).setAction ([this] { toggleMetronome(); }));
    m.addItem (juce::PopupMenu::Item (U ("Décompte : quatre clacs avant d'enregistrer   (D)")).setTicked (session.hasCountIn()).setAction ([this] { toggleCountIn(); }));
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item (U ("Vitesse : ") + ProjectTempo::describe (session.getBpm()) + U (" BPM. Changer…")).setAction ([this] { toggleTempo(); }));
    return m;
}

void MainComponent::toggleMetronome()
{
    session.setMetronome (! session.isMetronomeOn());
    refreshTransport();
    showMessage (session.isMetronomeOn() ? U ("Métronome allumé, à ") + ProjectTempo::describe (session.getBpm()) + " BPM" : U ("Métronome éteint"));
}

void MainComponent::toggleCountIn()
{
    if (session.isRecording())
        return;

    session.setCountIn (! session.hasCountIn());
    showMessage (session.hasCountIn() ? U ("Décompte allumé : quatre clacs, puis l'enregistrement commence") : U ("Décompte éteint : l'enregistrement commence tout de suite"));
}

void MainComponent::toggleLoop()
{
    if (session.edit == nullptr)
        return;

    arrange.toggleLoop();
    refreshTransport();

    if (session.isRecording())
        showMessage (session.isLooping() ? U ("La boucle commencera après ta prise") : U ("Boucle éteinte"));
    else if (session.isLooping())
        showMessage (U ("Boucle allumée. Tire les bords de la barre orange, tout en haut, pour choisir le passage"));
}

juce::PopupMenu MainComponent::makeExportMenu()
{
    juce::PopupMenu m;
    const bool mp3 = MediaCodec::canWriteMp3();
    m.addSectionHeader (U ("Exporter la chanson"));
    m.addItem (juce::PopupMenu::Item (mp3 ? U ("MP3 : léger, pour envoyer ou publier") : U ("MP3 : impossible, il manque le pack multimédia de Windows"))
                  .setEnabled (mp3).setAction ([this] { checkThenExport ("mp3"); }));
    m.addItem (juce::PopupMenu::Item (U ("WAV : la meilleure qualité, mais plus lourd")).setAction ([this] { checkThenExport ("wav"); }));
    return m;
}

void MainComponent::exportSong()
{
    if (session.edit == nullptr || session.isRecording() || session.isExporting())
        return;

    if (importsRunning > 0)
        return showMessage (U ("Un son est encore en train d'arriver. Exporte juste après."));

    if (session.checkExport().isEmpty)
        return show (juce::Result::fail (U ("Le projet est vide : importe un beat ou enregistre ta voix d'abord.")));

    makeExportMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (exportButton));
}

void MainComponent::checkThenExport (const juce::String& extension, bool skipMissing)
{
    const auto check = session.checkExport();
    const auto list = [] (const juce::StringArray& names) { return U ("« ") + names.joinIntoString (U (" », « ")) + U (" »"); };

    if (check.nothingHeard)
        return explain (check.solo.isEmpty() && check.hiddenBySolo.isEmpty()
                            ? U ("On n'entendrait rien : toutes les pistes qui ont du son sont coupées. Reclique sur leur bouton M pour les rallumer, puis exporte.")
                            : U ("On n'entendrait rien : une piste sans son est en solo, et les autres se taisent. Reclique sur son bouton S pour l'arrêter, puis exporte."));

    juce::Component::SafePointer<MainComponent> safe (this);

    if (! check.missing.isEmpty() && ! skipMissing)
    {
        const auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Posavoix").withAssociatedComponent (this)
                                .withMessage ((check.missing.size() > 1 ? U ("Ces sons manquent, et on ne les entendrait pas dans ton fichier : ") : U ("Ce son manque, et on ne l'entendrait pas dans ton fichier : ")) + list (check.missing) + ".")
                                .withButton (U ("Les retrouver…")).withButton (U ("Exporter quand même")).withButton (U ("Annuler"));

        return juce::AlertWindow::showAsync (options, [safe, extension] (int button)
        {
            if (safe != nullptr && button == 1)
                safe->chooseFolderOfSounds();
            else if (safe != nullptr && button == 2)
                safe->checkThenExport (extension, true);
        });
    }

    if (check.hiddenBySolo.isEmpty())
        return chooseExportFile (extension);

    // Un solo oublié : le fichier partirait sans le beat.
    const auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this)
                            .withMessage (U ("Le bouton S (solo) est allumé sur ") + list (check.solo) + U (".\n\nTon fichier n'aurait donc pas ") + list (check.hiddenBySolo) + ".")
                            .withButton (U ("Exporter toute la chanson")).withButton (U ("Seulement le solo")).withButton (U ("Annuler"));

    juce::AlertWindow::showAsync (options, [safe, extension] (int button)
    {
        if (safe == nullptr || button == 0)
            return;

        if (button == 1)
            safe->session.stopSolo();

        safe->chooseExportFile (extension);
    });
}

void MainComponent::chooseExportFile (const juce::String& extension)
{
    const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (session.getProjectName() + "." + extension);

    chooser = std::make_unique<juce::FileChooser> (U ("Exporter la chanson"), suggested, "*." + extension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, extension] (const juce::FileChooser& c)
    {
        const auto chosen = c.getResult();

        if (chosen == juce::File())
            return;

        // « Feat. Bob » n'a pas d'extension : on ajoute la nôtre sans rien couper dans le nom.
        const auto file = chosen.hasFileExtension (extension) ? chosen : chosen.getSiblingFile (chosen.getFileName() + "." + extension);

        if (file == chosen || ! file.existsAsFile())
            return exportTo (file, true);

        // Windows n'a pas pu prévenir : il ne connaissait pas encore le nom complet.
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this)
                                         .withMessage (quoteFile (file) + U (" existe déjà. Le remplacer ?")).withButton (U ("Remplacer")).withButton (U ("Annuler")),
                                      [safe, file] (int button) { if (safe != nullptr && button == 1) safe->exportTo (file, true); });
    });
}

void MainComponent::askAboutLevel (const Session::ExportLevel& level, std::function<void (Session::ExportChoice)> answer)
{
    using Kind = Session::ExportLevel::Kind;
    using Choice = Session::ExportChoice;
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Posavoix").withAssociatedComponent (this);
    const auto decibels = juce::String (std::abs (level.peakDb), 1).replaceCharacter ('.', ',') + " dB";
    const auto master = session.edit->getMasterVolumePlugin();
    const bool lowMaster = master != nullptr && master->getVolumeDb() < -12.0f;

    if (level.kind == Kind::silent)
        options = options.withMessage (U ("On n'entend rien dans cette chanson. ")
                                          + (lowMaster ? U ("Le « Volume général », en bas à droite, est presque à zéro : remonte-le, puis réessaie.")
                                                       : U ("Vérifie le volume des pistes et leurs boutons M et S, puis réessaie.")))
                         .withButton (U ("Créer le fichier quand même")).withButton (U ("Revenir à ma chanson"));
    else if (level.kind == Kind::loud)
        options = options.withMessage (U ("Ta chanson est trop forte de ") + decibels + U (" : les passages forts vont grésiller.\n\nPosavoix peut baisser le fichier juste ce qu'il faut. L'équilibre entre tes pistes ne change pas."))
                         .withButton (U ("Baisser juste ce qu'il faut")).withButton (U ("Garder tel quel")).withButton (U ("Annuler"));
    else
        options = options.withMessage (U ("Ta chanson est très basse : on l'entendrait beaucoup moins que les autres.")
                                          + (lowMaster ? U (" Le « Volume général », en bas à droite, est baissé.") : juce::String())
                                          + U ("\n\nPosavoix peut monter le fichier au bon niveau. L'équilibre entre tes pistes ne change pas."))
                         .withButton (U ("Monter au bon niveau")).withButton (U ("Garder tel quel")).withButton (U ("Annuler"));

    juce::AlertWindow::showAsync (options, [answer, silent = level.kind == Kind::silent] (int button)
    {
        if (silent)
            return answer (button == 1 ? Choice::keep : Choice::cancel);

        answer (button == 1 ? Choice::adjust : button == 2 ? Choice::keep : Choice::cancel);
    });
}

void MainComponent::exportTo (const juce::File& destination, bool revealWhenDone)
{
    const auto started = session.startExport (destination, [this, destination, revealWhenDone] (const Session::ExportEnd& end)
    {
        if (end.cancelled)
            return showMessage (U ("Export annulé"));

        if (end.result.failed())
            return show (juce::Result::fail (U ("L'export a échoué. ") + end.result.getErrorMessage()));

        const auto muted = session.checkExport().muted;
        showMessage (U ("Chanson exportée : ") + end.file.getFileName()
                        + (muted.isEmpty() ? juce::String() : U (" (sans ") + quoteFile (muted[0]) + (muted.size() > 1 ? U (" ni les autres pistes coupées)") : U (", piste coupée)"))));
        tutorial.songExported (end.file);

        if (end.renamed)
            explain (quoteFile (destination) + U (" est ouvert dans un autre logiciel, donc il n'a pas été remplacé. Ta chanson est juste à côté, sous le nom ") + quoteFile (end.file) + ".");

        if (revealWhenDone)
            end.file.revealToUser();
    });

    if (started.failed())
        return show (started);

    showDialog (std::make_unique<ExportWindow> (session), U ("Export"), false);
}

void MainComponent::showAudioSettings()
{
    if (session.isRecording())
        return;

    showDialog (std::make_unique<AudioSettings> (session), U ("Réglages audio"));
}

void MainComponent::toggleRecord()
{
    if (session.edit == nullptr)
        return;

    // Un seul geste pour chanter : si aucune piste n'est armée, la session en choisit une qui convient à une voix.
    const auto armed = session.isRecording() || session.isExporting() ? juce::Result::ok() : session.armForRecording (arrange.getSelectedTrack());
    show (armed.wasOk() ? session.toggleRecord() : armed);
    refreshTransport();
}
