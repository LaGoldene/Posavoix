// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "MainComponent.h"

namespace
{
    const juce::Identifier lastProjectProp ("studioLastProject");
    constexpr int otherInputID = 100000;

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

    //==============================================================================
    /** Progression de l'export, avec un bouton pour annuler. */
    class ExportWindow  : public juce::Component,
                          private juce::Timer
    {
    public:
        ExportWindow (Session& s, bool& cancelFlag) : session (s), cancelled (cancelFlag)
        {
            label.setText (U ("Export de ta chanson en cours…"), juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centred);
            cancel.setButtonText (U ("Annuler"));
            cancel.onClick = [this] { cancelled = true; session.cancelExport(); };

            addAndMakeVisible (label);
            addAndMakeVisible (bar);
            addAndMakeVisible (cancel);
            setSize (380, 140);
            startTimerHz (20);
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
            progress = session.getExportProgress();

            if (! session.isExporting())
                if (auto w = findParentComponentOfClass<juce::DialogWindow>())
                    w->exitModalState (0);
        }

        Session& session;
        bool& cancelled;
        double progress = 0.0;
        juce::Label label;
        juce::ProgressBar bar { progress };
        juce::TextButton cancel;
    };
}

//==============================================================================
StudioLookAndFeel::StudioLookAndFeel()
{
    setDefaultSansSerifTypefaceName ("Segoe UI");

    setColour (juce::ResizableWindow::backgroundColourId, theme::panel);
    setColour (juce::DocumentWindow::textColourId, theme::text);
    setColour (juce::TextButton::buttonColourId, theme::raised);
    setColour (juce::TextButton::buttonOnColourId, theme::accent);
    setColour (juce::TextButton::textColourOffId, theme::text);
    setColour (juce::TextButton::textColourOnId, theme::background);
    setColour (juce::ComboBox::backgroundColourId, theme::raised);
    setColour (juce::ComboBox::outlineColourId, theme::line);
    setColour (juce::ComboBox::textColourId, theme::text);
    setColour (juce::ComboBox::arrowColourId, theme::dimText);
    setColour (juce::PopupMenu::backgroundColourId, theme::raised);
    setColour (juce::PopupMenu::textColourId, theme::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::background);
    setColour (juce::Label::textColourId, theme::text);
    setColour (juce::Label::backgroundWhenEditingColourId, theme::background);
    setColour (juce::Label::textWhenEditingColourId, theme::text);
    setColour (juce::Label::outlineWhenEditingColourId, theme::accent);
    setColour (juce::TextEditor::backgroundColourId, theme::background);
    setColour (juce::TextEditor::textColourId, theme::text);
    setColour (juce::TextEditor::outlineColourId, theme::line);
    setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    setColour (juce::TextEditor::highlightColourId, theme::accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, theme::text);
    setColour (juce::Slider::trackColourId, theme::accent);
    setColour (juce::Slider::thumbColourId, theme::text);
    setColour (juce::Slider::textBoxOutlineColourId, theme::line);
    setColour (juce::Slider::textBoxTextColourId, theme::text);
    setColour (juce::ToggleButton::textColourId, theme::text);
    setColour (juce::ToggleButton::tickColourId, theme::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, theme::dimText);
    setColour (juce::ScrollBar::thumbColourId, theme::line.brighter (0.25f));
    setColour (juce::ScrollBar::backgroundColourId, theme::panel);
    setColour (juce::AlertWindow::backgroundColourId, theme::panel);
    setColour (juce::AlertWindow::textColourId, theme::text);
    setColour (juce::AlertWindow::outlineColourId, theme::line);
    setColour (juce::TooltipWindow::backgroundColourId, theme::raised);
    setColour (juce::TooltipWindow::textColourId, theme::text);
    setColour (juce::TooltipWindow::outlineColourId, theme::line);
    setColour (juce::ProgressBar::backgroundColourId, theme::background);
    setColour (juce::ProgressBar::foregroundColourId, theme::accent);
    setColour (juce::ListBox::backgroundColourId, theme::background);
    setColour (juce::ListBox::textColourId, theme::text);
}

void StudioLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour,
                                              bool highlighted, bool down)
{
    auto c = colour.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f);

    if (down)               c = c.darker (0.15f);
    else if (highlighted)   c = c.brighter (0.14f);

    g.setColour (c);
    g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (0.5f), 6.0f);

    if (b.hasKeyboardFocus (false))
    {
        g.setColour (theme::accent);
        g.drawRoundedRectangle (b.getLocalBounds().toFloat().reduced (1.0f), 6.0f, 1.5f);
    }
}

juce::Font StudioLookAndFeel::getTextButtonFont (juce::TextButton& b, int height)
{
    // Les boutons à un seul symbole (annuler, armer, menu) ont besoin d'un dessin plus grand qu'un texte.
    if (b.getButtonText().length() == 1 && b.getButtonText()[0] > 0x2000)
        return juce::Font (juce::FontOptions ((float) height * 0.72f));

    return juce::Font (juce::FontOptions (juce::jmin (14.5f, (float) height * 0.58f), juce::Font::bold));
}

void StudioLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                          juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto cy = (float) y + (float) h * 0.5f;
    g.setColour (theme::background);
    g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle ((float) x, cy - 2.0f, juce::jmax (0.0f, pos - (float) x), 4.0f, 2.0f);
    g.setColour (s.findColour (juce::Slider::thumbColourId));
    g.fillEllipse (pos - 6.5f, cy - 6.5f, 13.0f, 13.0f);
}

void StudioLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float startAngle, float endAngle, juce::Slider& s)
{
    const auto r = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
    const auto radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
    const auto centre = r.getCentre();
    const auto angle = startAngle + pos * (endAngle - startAngle);

    // Le petit bouton gauche/droite de chaque piste.
    if (radius < 18.0f)
    {
        g.setColour (theme::background);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (theme::text);
        g.drawLine ({ centre, centre.getPointOnCircumference (radius - 2.0f, angle) }, 2.2f);
        return;
    }

    // Les boutons d'effets : un anneau rempli jusqu'à la valeur, ou depuis le zéro si le réglage va dans les deux sens.
    const auto ring = juce::jmin (radius, 30.0f) - 2.5f;
    const bool twoWay = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const auto from = startAngle + (twoWay ? (float) s.valueToProportionOfLength (0.0) : 0.0f) * (endAngle - startAngle);
    const juce::PathStrokeType stroke (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path back, value;
    back.addCentredArc (centre.x, centre.y, ring, ring, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, ring, ring, 0.0f, from, angle, true);
    g.setColour (theme::background);
    g.strokePath (back, stroke);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.strokePath (value, stroke);

    g.setColour (theme::line.brighter (0.15f));
    g.fillEllipse (juce::Rectangle<float> (ring * 1.36f, ring * 1.36f).withCentre (centre));
    g.setColour (theme::text);
    g.drawLine ({ centre.getPointOnCircumference (ring * 0.22f, angle), centre.getPointOnCircumference (ring * 0.62f, angle) }, 2.4f);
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
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();
    auto fill = on ? (icon == Icon::record ? theme::record : theme::accent) : theme::raised;

    g.setColour (down ? fill.darker (0.15f) : highlighted ? fill.brighter (0.14f) : fill);
    g.fillEllipse (r.withSizeKeepingCentre (r.getHeight(), r.getHeight()));

    const auto c = r.getCentre();
    const auto s = r.getHeight() * 0.19f;
    g.setColour (icon == Icon::record ? (on ? juce::Colours::white : theme::record) : (on ? theme::background : theme::text));

    juce::Path p;

    switch (icon)
    {
        case Icon::play:    p.addTriangle (c.x - s * 0.8f, c.y - s * 1.2f, c.x - s * 0.8f, c.y + s * 1.2f, c.x + s * 1.35f, c.y); break;
        case Icon::stop:    p.addRoundedRectangle (c.x - s, c.y - s, s * 2.0f, s * 2.0f, 2.0f); break;
        case Icon::record:  p.addEllipse (c.x - s * 1.15f, c.y - s * 1.15f, s * 2.3f, s * 2.3f); break;
        case Icon::toStart: p.addRectangle (c.x - s * 1.2f, c.y - s, s * 0.45f, s * 2.0f);
                            p.addTriangle (c.x + s * 1.1f, c.y - s, c.x + s * 1.1f, c.y + s, c.x - s * 0.6f, c.y); break;
    }

    g.fillPath (p);
}

//==============================================================================
MainComponent::MainComponent (te::Engine& engine)
    : session (engine),
      online (engine.getPropertyStorage().getPropertiesFile()),
      toStart (IconButton::Icon::toStart, U ("Revenir au début (Début)")),
      play (IconButton::Icon::play, U ("Lecture / arrêt (Espace)")),
      record (IconButton::Icon::record, U ("Enregistrer (R)"))
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);

    projectButton.setButtonText (U ("Projet"));
    projectButton.onClick = [this] { makeProjectMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (projectButton)); };

    importButton.setButtonText (U ("Importer"));
    importButton.setTooltip (U ("Ajouter un beat ou un son au projet"));
    importButton.onClick = [this] { chooseImport(); };

    exportButton.setButtonText (U ("Exporter"));
    exportButton.setTooltip (U ("Créer le fichier WAV de ta chanson"));
    exportButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    exportButton.setColour (juce::TextButton::textColourOffId, theme::background);
    exportButton.onClick = [this] { exportSong(); };

    undoButton.setButtonText (juce::String::charToString (0x21b6));
    undoButton.setTooltip (U ("Annuler (Ctrl+Z)"));
    undoButton.onClick = [this] { if (session.edit != nullptr && ! session.isRecording()) session.edit->undo(); };
    redoButton.setButtonText (juce::String::charToString (0x21b7));
    redoButton.setTooltip (U ("Rétablir (Ctrl+Y)"));
    redoButton.onClick = [this] { if (session.edit != nullptr && ! session.isRecording()) session.edit->redo(); };

    splitButton.setButtonText (U ("Couper"));
    splitButton.setTooltip (U ("Couper le clip en deux, là où est le curseur (S)"));
    splitButton.onClick = [this] { arrange.splitAtPlayhead(); };

    toStart.onClick = [this] { session.returnToStart(); };
    play.onClick = [this] { session.togglePlay(); };
    record.onClick = [this] { toggleRecord(); };

    time.setFont (juce::FontOptions (25.0f, juce::Font::bold));
    time.setJustificationType (juce::Justification::centred);

    clickButton.setButtonText (U ("Métronome"));
    clickButton.onClick = [this]
    {
        if (session.edit != nullptr)
            session.edit->clickTrackEnabled = ! session.edit->clickTrackEnabled;

        refreshTransport();
    };

    bpmTitle.setText ("BPM", juce::dontSendNotification);
    bpmTitle.setColour (juce::Label::textColourId, theme::dimText);
    bpm.setEditable (true, true, false);
    bpm.setTooltip (U ("Vitesse du métronome : clique pour la changer"));
    bpm.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    bpm.setJustificationType (juce::Justification::centred);
    bpm.setColour (juce::Label::backgroundColourId, theme::raised);
    bpm.onTextChange = [this]
    {
        if (const auto value = bpm.getText().replaceCharacter (',', '.').getDoubleValue(); value > 0.0)
            session.setBpm (value);

        refreshTransport();
    };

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
        session.setMonitoring (! session.isMonitoring());
        refreshTransport();
    };

    latency.setColour (juce::Label::textColourId, theme::dimText);
    latency.setFont (juce::FontOptions (13.0f));
    message.setFont (juce::FontOptions (14.0f));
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

    for (auto b : { &projectButton, &importButton, &exportButton, &undoButton, &redoButton, &splitButton,
                     &audioButton, &clickButton, &monitorButton, &helpButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    inputList.setWantsKeyboardFocus (false);

    for (auto c : std::initializer_list<juce::Component*> { &toStart, &play, &record, &time, &bpm, &bpmTitle, &inputTitle, &inputList,
                                                            &inputMeter, &latency, &message, &masterTitle, &master, &arrange })
        addAndMakeVisible (c);

    addChildComponent (effects);
    effects.onClose = [this] { showEffects (false); };
    effects.onMessage = [this] (juce::String text, bool isError) { showMessage (text, isError); };
    effects.onShowLibrary = [this] { showLibrary(); };
    effects.onPublish = [this] (const Preset& p) { sharePreset (p); };
    effects.onAskName = [this] (auto title, auto question, auto initial, auto done) { askForName (title, question, initial, done); };

    addChildComponent (tutorial);
    addChildComponent (tutorial.getMarker());
    tutorial.onMessage = [this] (juce::String text) { showMessage (text); };
    tutorial.onOpenOrClose = [this]
    {
        tutorial.setVisible (tutorial.isOpen());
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
            const auto result = session.openProject (file);
            show (result);

            if (result.wasOk())
                next();
        });
    };

    if (auto ui = dynamic_cast<StudioUI*> (&engine.getUIBehaviour()))
        ui->mainWindow = this;

    arrange.onHint = [this] (juce::String text) { showMessage (text); };
    arrange.onShowEffects = [this] (te::AudioTrack& track)
    {
        const bool sameTrack = arrange.getSelectedTrack() == &track;
        arrange.selectTrack (&track);
        showEffects (! (effects.isVisible() && sameTrack));
        arrange.scrollToTrack (track);
    };

    arrange.onImport = [this] (auto files, auto track, auto start) { importFiles (files, track, start); };

    session.onProjectClosing = [this]
    {
        importPool.removeAllJobs (true, 10000);
        importsRunning = 0;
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
    importPool.removeAllJobs (true, 10000);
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
    g.setColour (theme::panel);
    g.fillRect (getLocalBounds().removeFromTop (66));
    g.fillRect (getLocalBounds().removeFromBottom (52));
    g.setColour (theme::line);
    g.fillRect (0, 65, getWidth(), 1);
    g.fillRect (0, getHeight() - 52, getWidth(), 1);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (66).reduced (12, 14);
    auto bottom = r.removeFromBottom (52).reduced (12, 11);

    // Le tutoriel pousse le reste au lieu de le recouvrir : aucun bouton n'est jamais caché.
    if (tutorial.isOpen())
        tutorial.setBounds (r.removeFromRight (TutorialPanel::preferredWidth));

    if (effects.isVisible())
        effects.setBounds (r.removeFromBottom (EffectsPanel::preferredHeight));

    arrange.setBounds (r);

    // Le transport est centré ; les deux côtés se partagent le reste.
    auto centre = top.withSizeKeepingCentre (276, 46);
    time.setBounds (centre.removeFromRight (104));
    toStart.setBounds (centre.removeFromLeft (50));
    play.setBounds (centre.removeFromLeft (56));
    record.setBounds (centre.removeFromLeft (56));

    auto left = top;
    projectButton.setBounds (left.removeFromLeft (82));
    left.removeFromLeft (8);
    importButton.setBounds (left.removeFromLeft (92));
    left.removeFromLeft (16);
    undoButton.setBounds (left.removeFromLeft (38));
    left.removeFromLeft (5);
    redoButton.setBounds (left.removeFromLeft (38));
    left.removeFromLeft (8);
    splitButton.setBounds (left.removeFromLeft (72));

    auto right = top;
    helpButton.setBounds (right.removeFromRight (54));
    right.removeFromRight (8);
    exportButton.setBounds (right.removeFromRight (92));
    right.removeFromRight (10);
    bpmTitle.setBounds (right.removeFromRight (42));
    bpm.setBounds (right.removeFromRight (52));
    right.removeFromRight (6);
    clickButton.setBounds (right.removeFromRight (96));

    inputTitle.setBounds (bottom.removeFromLeft (50));
    inputList.setBounds (bottom.removeFromLeft (230));
    bottom.removeFromLeft (10);
    inputMeter.setBounds (bottom.removeFromLeft (100).withSizeKeepingCentre (100, 9));
    bottom.removeFromLeft (10);
    monitorButton.setBounds (bottom.removeFromLeft (96));
    bottom.removeFromLeft (8);
    audioButton.setBounds (bottom.removeFromLeft (70));

    master.setBounds (bottom.removeFromRight (150));
    masterTitle.setBounds (bottom.removeFromRight (112));
    message.setBounds (bottom.reduced (8, 0));      // le message prend la place de la latence quand il s'affiche
    latency.setBounds (bottom.removeFromRight (120));
}

std::vector<Shortcut> MainComponent::makeShortcuts()
{
    using K = juce::KeyPress;
    const auto key = [] (int code) { return K (code, 0, 0); };
    const auto ctrl = [] (int code) { return K (code, juce::ModifierKeys::commandModifier, 0); };
    const auto sound = U ("Écouter et enregistrer"), editing = U ("Montage"), project = U ("Projet"), windows = U ("Fenêtres");

    return { { sound,   U ("Espace"),       U ("Lecture / arrêt"),                              { key (K::spaceKey) },  [this] { session.togglePlay(); } },
             { sound,   "R",                U ("Commencer ou arrêter l'enregistrement"),        { key ('r') },          [this] { toggleRecord(); } },
             { sound,   U ("Début"),        U ("Revenir au début"),                             { key (K::homeKey) },   [this] { session.returnToStart(); } },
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

void MainComponent::showEffects (bool shouldShow)
{
    effects.setTrack (shouldShow ? arrange.getSelectedTrack() : nullptr);
    effects.setVisible (shouldShow);
    resized();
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
    projectButton.setEnabled (! recording);
    importButton.setEnabled (! recording);
    exportButton.setEnabled (! recording);

    if (session.edit == nullptr)
        return;

    clickButton.setToggleState (session.edit->clickTrackEnabled, juce::dontSendNotification);

    if (! bpm.isBeingEdited())
        bpm.setText (juce::String (session.getBpm(), 1).replace (".0", ""), juce::dontSendNotification);

    if (auto p = session.edit->getMasterVolumePlugin(); p != nullptr && ! master.isMouseButtonDown())
        master.setValue (p->getVolumeDb(), juce::dontSendNotification);
}

void MainComponent::timerCallback()
{
    if (session.edit == nullptr)
        return;

    time.setText (formatTime (session.edit->getTransport().getPosition().inSeconds()), juce::dontSendNotification);

    if (effects.isVisible())
        effects.setTrack (arrange.getSelectedTrack());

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

    if (messageTime != 0 && juce::Time::getMillisecondCounter() - messageTime > 6000)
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

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = U ("Partager en ligne");
    o.dialogBackgroundColour = theme::panel;
    o.content.setOwned (view.release());
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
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
        // Avec une fonction de rappel, même vide, la fenêtre ne bloque pas le reste du logiciel.
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::WarningIcon, "Posavoix",
                                                                              result.getErrorMessage(), "OK", this),
                                      [] (int) {});
}

//==============================================================================
void MainComponent::openInitialProject (const juce::File& requested)
{
    auto file = requested;

    if (! file.existsAsFile())
        file = juce::File::createFileWithoutCheckingPath (session.engine.getPropertyStorage().getPropertiesFile()
                                                              .getValue (lastProjectProp));

    if (file.existsAsFile())
    {
        const auto result = session.openProject (file);

        if (result.wasOk())
            return tutorial.offer();

        show (result);
    }

    const auto result = session.createProject (projectsFolder, projectsFolder.getNonexistentChildFile (U ("Mon projet"), {}, false).getFileName());
    show (result);

    if (result.wasOk())
    {
        tutorial.setFreshProject (session.getProjectFile());
        tutorial.offer();
    }
}

void MainComponent::rememberProject()
{
    session.engine.getPropertyStorage().getPropertiesFile().setValue (lastProjectProp, session.getProjectFile().getFullPathName());
}

void MainComponent::confirmThen (std::function<void()> next)
{
    if (session.isExporting())
    {
        exportCancelled = true;
        session.onExportEnded = [this, next] { confirmThen (next); };
        session.cancelExport();
        return;
    }

    if (session.isRecording())
        show (session.toggleRecord());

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
                                      show (session.openProject (c.getResult()));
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
    if (session.edit == nullptr || files.isEmpty() || session.isRecording())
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
        importPool.addJob ([safe, file, folder, projectFile, targetID, start]
        {
            juce::File copied;
            const auto result = Session::copyAudioIntoFolder (file, folder, copied);

            juce::MessageManager::callAsync ([safe, file, copied, result, projectFile, targetID, start]
            {
                if (safe == nullptr || safe->session.getProjectFile() != projectFile)
                    return;

                auto& s = safe->session;
                --safe->importsRunning;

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

                if (track == nullptr || s.insertClip (*track, copied, file.getFileNameWithoutExtension(), start) == nullptr)
                    return safe->show (juce::Result::fail (U ("Ce son n'a pas pu être ajouté : ") + file.getFileName()));

                if (wasEmpty)
                    safe->arrange.zoomToFit();

                safe->showMessage (U ("Son importé : ") + file.getFileNameWithoutExtension());
            });
        });

        targetID = {};      // les fichiers suivants vont chacun sur leur propre piste
    }
}

void MainComponent::exportSong()
{
    if (session.edit == nullptr || session.isRecording() || session.isExporting())
        return;

    if (session.edit->getLength() <= te::TimeDuration())
        return show (juce::Result::fail (U ("Le projet est vide : importe un beat ou enregistre ta voix d'abord.")));

    const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                              .getChildFile (session.getProjectName() + ".wav");

    chooser = std::make_unique<juce::FileChooser> (U ("Exporter la chanson"), suggested, "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return;

        exportTo (c.getResult().withFileExtension ("wav"), true);
    });
}

void MainComponent::exportTo (const juce::File& destination, bool revealWhenDone)
{
    const auto started = session.startExport (destination, [this, destination, revealWhenDone] (juce::Result result)
    {
        if (result.wasOk())
        {
            showMessage (U ("Chanson exportée : ") + destination.getFileName());
            tutorial.songExported (destination);

            if (revealWhenDone)
                destination.revealToUser();
        }
        else if (exportCancelled)
        {
            showMessage (U ("Export annulé"));
        }
        else
        {
            show (juce::Result::fail (U ("L'export a échoué : ") + result.getErrorMessage()));
        }
    });

    if (started.failed())
        return show (started);

    exportCancelled = false;    // le résultat arrive toujours plus tard, jamais pendant startExport

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = U ("Export");
    o.dialogBackgroundColour = theme::panel;
    o.content.setOwned (new ExportWindow (session, exportCancelled));
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = false;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::showAudioSettings()
{
    if (session.isRecording())
        return;

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = U ("Réglages audio");
    o.dialogBackgroundColour = theme::panel;
    o.content.setOwned (new AudioSettings (session));
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::toggleRecord()
{
    if (session.edit == nullptr)
        return;

    // Un seul geste pour chanter : si aucune piste n'est armée, on prend la piste sélectionnée.
    if (! session.isRecording() && session.getArmedTrack() == nullptr)
        if (auto t = arrange.getSelectedTrack())
            session.setArmed (*t, true);

    show (session.toggleRecord());
    refreshTransport();
}
