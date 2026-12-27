// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "ArrangeView.h"

namespace
{
    juce::Path menuIcon()
    {
        juce::Path p;
        for (int i = 0; i < 3; ++i)
            p.addEllipse ((float) i * 5.0f, 0.0f, 2.6f, 2.6f);
        return p;
    }

    /** Écart entre deux repères de la règle, pour qu'ils restent lisibles à tous les zooms. */
    double chooseTickSpacing (double pixelsPerSecond)
    {
        for (auto s : { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 })
            if (s * pixelsPerSecond >= 70.0)
                return s;

        return 600.0;
    }

    //==============================================================================
    /** Palette de couleurs affichée dans une bulle. */
    class ColourPalette  : public juce::Component
    {
    public:
        explicit ColourPalette (std::function<void (juce::Colour)> cb) : onPick (std::move (cb))
        {
            custom.setButtonText (U ("Autre couleur…"));
            custom.onClick = [this] { showCustom(); };
            addAndMakeVisible (custom);
            setSize (4 * cell + 16, 3 * cell + 52);
        }

        void paint (juce::Graphics& g) override
        {
            for (int i = 0; i < theme::trackColours().size(); ++i)
            {
                g.setColour (theme::trackColours()[i]);
                g.fillRoundedRectangle (getCell (i).toFloat().reduced (4.0f), 3.0f);
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            for (int i = 0; i < theme::trackColours().size(); ++i)
                if (getCell (i).contains (e.getPosition()))
                    return pick (theme::trackColours()[i], true);
        }

        void resized() override
        {
            if (selector != nullptr)
                selector->setBounds (getLocalBounds());
            else
                custom.setBounds (getLocalBounds().removeFromBottom (40).reduced (8, 5));
        }

    private:
        struct Selector  : public juce::ColourSelector,
                           private juce::ChangeListener
        {
            Selector (std::function<void (juce::Colour)> cb)
                : juce::ColourSelector (showColourAtTop | showSliders | showColourspace), onChange (std::move (cb))
            {
                addChangeListener (this);
            }

            ~Selector() override    { removeChangeListener (this); }
            void changeListenerCallback (juce::ChangeBroadcaster*) override     { onChange (getCurrentColour()); }
            std::function<void (juce::Colour)> onChange;
        };

        juce::Rectangle<int> getCell (int i) const      { return { 8 + (i % 4) * cell, 8 + (i / 4) * cell, cell, cell }; }

        void pick (juce::Colour c, bool closeAfter)
        {
            onPick (c);

            if (closeAfter)
                if (auto box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
        }

        void showCustom()
        {
            custom.setVisible (false);
            selector = std::make_unique<Selector> ([this] (juce::Colour c) { pick (c, false); });
            addAndMakeVisible (*selector);
            setSize (260, 300);
            resized();
        }

        static constexpr int cell = 40;
        std::function<void (juce::Colour)> onPick;
        juce::TextButton custom;
        std::unique_ptr<Selector> selector;
    };

    //==============================================================================
    /** Bulle avec le volume d'un seul clip. */
    class ClipVolume  : public juce::Component
    {
    public:
        explicit ClipVolume (te::WaveAudioClip::Ptr c) : clip (c)
        {
            title.setText (U ("Volume de ce clip"), juce::dontSendNotification);
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 24);
            slider.setRange (-24.0, 12.0, 0.1);
            slider.setTextValueSuffix (" dB");
            slider.setDoubleClickReturnValue (true, 0.0);
            slider.setValue (clip->getGainDB(), juce::dontSendNotification);
            slider.onDragStart = [this] { clip->edit.getUndoManager().beginNewTransaction(); };
            slider.onValueChange = [this] { clip->setGainDB ((float) slider.getValue()); };
            addAndMakeVisible (title);
            addAndMakeVisible (slider);
            setSize (300, 70);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10, 6);
            title.setBounds (r.removeFromTop (24));
            slider.setBounds (r);
        }

    private:
        te::WaveAudioClip::Ptr clip;
        juce::Label title;
        juce::Slider slider;
    };

    constexpr int clipTitleHeight = 17;
    constexpr double shortestFade = 0.003;      // le petit fondu qui évite les « clics »
}

//==============================================================================
LevelMeter::LevelMeter()    { setInterceptsMouseClicks (false, false); startTimerHz (30); }
LevelMeter::~LevelMeter()   { setSource (nullptr); }

void LevelMeter::setSource (te::LevelMeasurer* newSource)
{
    if (source.get() == newSource)
        return;

    if (source != nullptr)
        source->removeClient (client);

    source = newSource;
    levelDb = -100.0f;

    if (source != nullptr)
        source->addClient (client);
}

void LevelMeter::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    auto newLevel = levelDb - 1.6f;

    if (source != nullptr)
        for (int i = juce::jmax (1, client.getNumChannelsUsed()); --i >= 0;)
            newLevel = juce::jmax (newLevel, client.getAndClearAudioLevel (i).dB);

    newLevel = juce::jlimit (-100.0f, 12.0f, newLevel);

    if (newLevel >= -0.1f)
        clipTime = now;

    // Le segment le plus haut reste allumé un instant : on a le temps de le lire.
    auto newPeak = peakDb;

    if (newLevel >= peakDb)
    {
        newPeak = newLevel;
        peakTime = now;
    }
    else if (now - peakTime > 900)
    {
        newPeak = juce::jmax (newLevel, peakDb - 1.2f);
    }

    if (std::abs (newLevel - levelDb) > 0.05f || std::abs (newPeak - peakDb) > 0.05f)
    {
        levelDb = newLevel;
        peakDb = newPeak;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto toProportion = [] (float db) { return juce::jlimit (0.0f, 1.0f, juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f)); };
    const bool clipped = clipTime != 0 && juce::Time::getMillisecondCounter() - clipTime < 1500;
    theme::drawMeter (g, getLocalBounds().toFloat(), toProportion (levelDb), toProportion (peakDb), clipped);
}

//==============================================================================
ClipView::ClipView (ArrangeView& v, te::WaveAudioClip& c)
    : view (v), clip (&c)
{
    if (const te::AudioFile file (clip->getAudioFile()); file.getFile().existsAsFile() && file.isValid())
        thumbnail = std::make_unique<te::SmartThumbnail> (clip->edit.engine, file, *this, &clip->edit);

    view.session.selection.addChangeListener (this);
}

ClipView::~ClipView()
{
    view.session.selection.removeChangeListener (this);
}

void ClipView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f, 0.0f);
    const auto colour = clip->getClipTrack() != nullptr ? clip->getClipTrack()->getColour() : theme::accent;
    const auto position = getShownPosition();
    const bool selected = view.session.selection.isSelected (clip.get());

    // Un fond sombre teinté, et un bandeau de la couleur de la piste pour le nom.
    const auto alpha = dragging ? 0.75f : 1.0f;
    g.setGradientFill (juce::ColourGradient::vertical (colour.withMultipliedBrightness (0.4f).withMultipliedSaturation (0.85f).withAlpha (alpha), 0.0f,
                                                       colour.withMultipliedBrightness (0.27f).withMultipliedSaturation (0.85f).withAlpha (alpha), (float) getHeight()));
    g.fillRoundedRectangle (bounds, 3.0f);

    {
        const juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (0, 0, getWidth(), clipTitleHeight);
        g.setColour (colour.withMultipliedBrightness (0.82f).withAlpha (alpha));
        g.fillRoundedRectangle (bounds.withHeight ((float) clipTitleHeight + 6.0f), 3.0f);
    }

    auto wave = getLocalBounds().withTrimmedTop (clipTitleHeight).reduced (0, 3);

    if (thumbnail != nullptr && ! wave.isEmpty())
    {
        // Seule la partie visible est dessinée : le zoom reste fluide sur les longs morceaux.
        const auto visible = wave.getIntersection (g.getClipBounds().expanded (2, 0));

        if (! visible.isEmpty())
        {
            const auto offset = position.getOffset().inSeconds();
            const auto start = te::TimePosition::fromSeconds (offset + visible.getX() / view.scale.pixelsPerSecond);
            const auto length = te::TimeDuration::fromSeconds (visible.getWidth() / view.scale.pixelsPerSecond);

            g.setColour (colour.withMultipliedSaturation (0.8f).brighter (0.2f));
            thumbnail->drawChannels (g, visible, { start, length }, clip->getGain());
        }
    }
    else if (thumbnail == nullptr)
    {
        g.setColour (theme::record);
        g.setFont (13.0f);
        g.drawFittedText (U ("Son introuvable. Clic droit pour le retrouver"), wave.reduced (8, 0), juce::Justification::centredLeft, 3, 1.0f);
    }

    for (const bool fadeIn : { true, false })
    {
        const auto length = (float) (getShownFade (fadeIn) * view.scale.pixelsPerSecond);

        if (length < 3.0f)
            continue;

        const auto top = (float) clipTitleHeight, bottom = (float) getHeight();
        const auto edge = fadeIn ? 0.0f : (float) getWidth(), inner = fadeIn ? length : (float) getWidth() - length;
        juce::Path hidden;
        hidden.addTriangle (edge, top, inner, top, edge, bottom);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (hidden);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.drawLine (edge, bottom, inner, top, 1.3f);
    }

    if (getWidth() > 60)
    {
        g.setColour (juce::Colours::black.withAlpha (0.88f));
        g.setFont (theme::label (12.5f, true));
        g.drawText (clip->getName(), getLocalBounds().removeFromTop (clipTitleHeight).withTrimmedLeft (18).withTrimmedRight (16),
                    juce::Justification::centredLeft);
    }

    if ((isMouseOverOrDragging() || selected) && ! getFadeHandle (true).isOrigin())
    {
        for (const bool fadeIn : { true, false })
        {
            const auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre (getFadeHandle (fadeIn));
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.fillEllipse (dot.expanded (1.5f));
            g.setColour (juce::Colours::white);
            g.fillEllipse (dot);
        }
    }

    g.setColour (selected ? juce::Colours::white : juce::Colours::black.withAlpha (0.65f));
    g.drawRoundedRectangle (bounds.reduced (selected ? 1.0f : 0.5f), 3.0f, selected ? 2.0f : 1.0f);
}

//==============================================================================
double ClipView::getShownFade (bool fadeIn) const
{
    if (dragging)
        return fadeIn ? dragFadeIn : dragFadeOut;

    return (fadeIn ? clip->getFadeIn() : clip->getFadeOut()).inSeconds();
}

/** Le point à tirer pour régler un fondu, ou {0, 0} si le clip est trop étroit pour en avoir. */
juce::Point<float> ClipView::getFadeHandle (bool fadeIn) const
{
    if (getWidth() < 44)
        return {};

    const auto x = juce::jlimit (9.0f, (float) getWidth() - 9.0f, (float) (getShownFade (fadeIn) * view.scale.pixelsPerSecond));
    return { fadeIn ? x : (float) getWidth() - x, clipTitleHeight * 0.5f };
}

ClipView::Zone ClipView::getZone (juce::Point<int> p) const
{
    for (const bool fadeIn : { true, false })
        if (const auto handle = getFadeHandle (fadeIn); ! handle.isOrigin() && handle.getDistanceFrom (p.toFloat()) < 7.0f)
            return fadeIn ? Zone::fadeIn : Zone::fadeOut;

    const auto edge = juce::jmin (7, getWidth() / 4);
    return p.x < edge ? Zone::trimStart : p.x >= getWidth() - edge ? Zone::trimEnd : Zone::move;
}

juce::String ClipView::getTooltip()
{
    if (view.session.isRecording() || isMouseButtonDown())
        return {};

    switch (getZone (getMouseXYRelative()))
    {
        case Zone::trimStart:
        case Zone::trimEnd:     return U ("Tire pour raccourcir ou rallonger");
        case Zone::fadeIn:      return U ("Tire pour que le son arrive en douceur");
        case Zone::fadeOut:     return U ("Tire pour que le son s'éteigne en douceur");
        case Zone::move:        break;
    }

    return {};
}

void ClipView::updateBounds()
{
    const auto range = getShownPosition().time;
    const auto x1 = juce::roundToInt (view.scale.toX (range.getStart())), x2 = juce::roundToInt (view.scale.toX (range.getEnd()));
    setBounds (x1, 4, juce::jmax (3, x2 - x1), getParentHeight() - 9);
}

void ClipView::mouseMove (const juce::MouseEvent& e)
{
    const auto z = getZone (e.getPosition());
    setMouseCursor (z == Zone::trimStart || z == Zone::trimEnd ? juce::MouseCursor::LeftRightResizeCursor
                    : z == Zone::move                          ? juce::MouseCursor::NormalCursor
                                                               : juce::MouseCursor::PointingHandCursor);
}

void ClipView::mouseDown (const juce::MouseEvent& e)
{
    view.session.selection.selectOnly (clip.get());
    view.selectTrack (dynamic_cast<te::AudioTrack*> (clip->getClipTrack()));
    toFront (false);

    if (e.mods.isPopupMenu())
        return showMenu (view.scale.toTime ((float) (getX() + e.x)));

    zone = getZone (e.getPosition());
    dragTrack = nullptr;
}

void ClipView::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || view.session.isRecording() || ! e.mouseWasDraggedSinceMouseDown())
        return;

    if (! dragging)
    {
        dragFadeIn = getShownFade (true);
        dragFadeOut = getShownFade (false);
        dragging = true;
    }

    // L'aimant se coupe en gardant Alt enfoncé.
    auto snapped = [&] (double seconds) { return e.mods.isAltDown() ? seconds : view.snap (seconds, clip.get()); };

    const auto original = clip->getPosition();
    const auto moved = (e.position.x - e.mouseDownPosition.x) / view.scale.pixelsPerSecond;
    const auto start = original.getStart().inSeconds(), end = original.getEnd().inSeconds(), length = end - start;

    switch (zone)
    {
        case Zone::trimStart:
        case Zone::trimEnd:
        {
            const bool trimStart = zone == Zone::trimStart;
            dragPosition = Session::getTrimmedPosition (*clip, trimStart, te::TimePosition::fromSeconds (snapped (juce::jmax (0.0, (trimStart ? start : end) + moved))));
            break;
        }

        case Zone::fadeIn:
        case Zone::fadeOut:
        {
            const bool fadeIn = zone == Zone::fadeIn;
            const auto old = (fadeIn ? clip->getFadeIn() : clip->getFadeOut()).inSeconds(), other = fadeIn ? dragFadeOut : dragFadeIn;
            auto fade = old + (fadeIn ? moved : -moved);

            if (fade * view.scale.pixelsPerSecond < 4.0)
                fade = shortestFade;

            (fadeIn ? dragFadeIn : dragFadeOut) = juce::jlimit (0.0, juce::jmax (0.0, length - other), fade);
            dragPosition = original;
            break;
        }

        case Zone::move:
        {
            auto newStart = juce::jmax (0.0, start + moved);

            // On cale le début, ou sinon la fin, sur le repère le plus proche.
            if (const auto s = snapped (newStart); s != newStart)
                newStart = s;
            else
                newStart = juce::jmax (0.0, snapped (newStart + length) - length);

            dragPosition = { { te::TimePosition::fromSeconds (newStart), original.getLength() }, original.getOffset() };

            const auto inArea = e.getEventRelativeTo (&view.laneArea).getPosition();
            dragTrack = view.trackAt (inArea.y);

            if (dragTrack == nullptr)
                dragTrack = dynamic_cast<te::AudioTrack*> (clip->getClipTrack());

            const auto target = view.getLocalPoint (&view.laneArea, juce::Point<int> (juce::roundToInt (view.scale.toX (dragPosition.getStart())), inArea.y));
            view.showDropTarget (dragTrack != clip->getClipTrack() ? target : juce::Point<int> (-1, -1));
            break;
        }
    }

    updateBounds();
    repaint();
}

void ClipView::mouseUp (const juce::MouseEvent&)
{
    if (! std::exchange (dragging, false))
        return;

    const te::WaveAudioClip::Ptr keepAlive (clip);      // ce composant peut être reconstruit après le déplacement
    auto& session = view.session;
    view.showDropTarget ({ -1, -1 });

    if (zone == Zone::fadeIn || zone == Zone::fadeOut)
    {
        clip->edit.getUndoManager().beginNewTransaction();

        if (zone == Zone::fadeIn)   clip->setFadeIn (te::TimeDuration::fromSeconds (dragFadeIn));
        else                        clip->setFadeOut (te::TimeDuration::fromSeconds (dragFadeOut));
    }
    else
    {
        session.setClipPosition (*clip, dragPosition, zone == Zone::move ? dragTrack : nullptr);
    }

    updateBounds();
    repaint();
}

void ClipView::showMenu (te::TimePosition clicked)
{
    juce::PopupMenu m;
    const bool editable = ! view.session.isRecording();
    const auto playhead = clip->edit.getTransport().getPosition();
    const auto range = clip->getEditTimeRange().reduced (te::TimeDuration::fromSeconds (0.001));

    auto add = [&] (const juce::String& text, bool enabled, std::function<void (ClipView&)> action)
    {
        m.addItem (text, enabled && editable, false, [safe = juce::Component::SafePointer<ClipView> (this), action]
        {
            if (safe != nullptr)
                action (*safe);
        });
    };

    if (! clip->getSourceFileReference().getFile().existsAsFile())
    {
        add (U ("Retrouver ce son…"), true, [] (ClipView& c)
        {
            if (c.view.onFindSound)
                c.view.onFindSound (*c.clip);
        });
        m.addSeparator();
    }

    add (U ("Couper ici"), range.contains (clicked), [clicked] (ClipView& c) { c.view.session.splitClip (*c.clip, clicked); });
    add (U ("Couper au curseur   (S)"), range.contains (playhead), [] (ClipView& c) { c.view.splitAtPlayhead(); });
    m.addSeparator();
    add (U ("Copier   (Ctrl+C)"), true, [] (ClipView& c) { c.view.copySelection(); });
    add (U ("Dupliquer à la suite   (Ctrl+D)"), true, [] (ClipView& c) { c.view.duplicateSelection(); });
    add (U ("Volume de ce clip…"), true, [] (ClipView& c)
    {
        const auto area = c.localAreaToGlobal (c.getLocalBounds()).getIntersection (c.view.laneArea.getScreenBounds());
        juce::CallOutBox::launchAsynchronously (std::make_unique<ClipVolume> (c.clip), area, nullptr);
    });
    add (U ("Répéter ce passage en boucle"), true, [] (ClipView& c)
    {
        c.view.loop (c.clip->getEditTimeRange());

        if (c.view.onLoopChanged)
            c.view.onLoopChanged();
    });
    m.addSeparator();
    add (U ("Supprimer   (Suppr)"), true, [] (ClipView& c) { c.view.deleteSelection(); });
    m.showMenuAsync ({});
}

//==============================================================================
LaneView::LaneView (ArrangeView& v, te::AudioTrack& t) : view (v), track (&t)
{
    rebuildClips();
}

void LaneView::rebuildClips()
{
    clips.clear();

    for (auto c : track->getClips())
        if (auto wave = dynamic_cast<te::WaveAudioClip*> (c))
            addAndMakeVisible (clips.add (new ClipView (view, *wave)));

    resized();
}

void LaneView::resized()
{
    for (auto c : clips)
        c->updateBounds();
}

void LaneView::paint (juce::Graphics& g)
{
    const bool selected = view.getSelectedTrack() == track.get();
    g.fillAll (selected ? theme::lane.brighter (0.05f) : theme::lane);

    const auto spacing = chooseTickSpacing (view.scale.pixelsPerSecond);
    g.setColour (theme::line.withAlpha (0.4f));

    for (auto t = std::floor (view.scale.startSeconds / spacing) * spacing;; t += spacing)
    {
        const auto x = view.scale.toX (te::TimePosition::fromSeconds (t));

        if (x > (float) getWidth())
            break;

        g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
    }

    g.setColour (juce::Colours::black);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
}

void LaneView::updateRecording()
{
    const bool recording = view.session.isRecording() && view.session.isArmed (*track);

    if (recording)
    {
        if (recordingThumb == nullptr)
            for (auto instance : track->edit.getAllInputDevices())
                if (instance->isRecording (track->itemID))
                    if (const auto file = instance->getRecordingFile (track->itemID); file != juce::File())
                        recordingThumb = track->edit.engine.getRecordingThumbnailManager().getThumbnailFor (file);

        repaint();
    }
    else if (wasRecording)
    {
        recordingThumb = nullptr;
        repaint();
    }

    wasRecording = recording;
}

void LaneView::paintOverChildren (juce::Graphics& g)
{
    if (! wasRecording || recordingThumb == nullptr)
        return;

    const auto start = recordingThumb->punchInTime;
    const auto now = track->edit.getTransport().getPosition();

    if (now <= start)
        return;

    const auto x1 = juce::roundToInt (view.scale.toX (start));
    const auto x2 = juce::roundToInt (view.scale.toX (now));
    const juce::Rectangle<int> area (x1, 4, juce::jmax (2, x2 - x1), getHeight() - 9);

    g.setColour (theme::record.withMultipliedBrightness (0.4f));
    g.fillRoundedRectangle (area.toFloat(), 3.0f);

    const auto visible = area.reduced (0, 6).getIntersection (getLocalBounds());

    if (! visible.isEmpty())
    {
        const auto t1 = (visible.getX() - x1) / view.scale.pixelsPerSecond;
        g.setColour (theme::record.brighter (0.2f));
        recordingThumb->thumb->drawChannels (g, visible, t1, t1 + visible.getWidth() / view.scale.pixelsPerSecond, 1.0f);
    }

    g.setColour (theme::record);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 3.0f, 1.2f);
}

void LaneView::mouseDown (const juce::MouseEvent& e)
{
    const auto time = view.scale.toTime ((float) e.x);
    view.selectTrack (track.get());
    view.session.selection.deselectAll();

    if (view.session.isRecording())
        return;

    view.session.edit->getTransport().setPosition (time);

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (U ("Coller ici   (Ctrl+V)"), view.session.hasCopiedClip(), false, [safe = juce::Component::SafePointer<LaneView> (this), time]
        {
            if (safe != nullptr)
                safe->view.paste (safe->track.get(), time);
        });
        m.showMenuAsync ({});
    }
}

//==============================================================================
HeaderView::HeaderView (ArrangeView& v, te::AudioTrack& t) : view (v), track (&t)
{
    name.setEditable (false, true, false);
    name.setFont (juce::FontOptions (16.5f, juce::Font::bold));
    name.setTooltip (U ("Double-clique pour renommer la piste"));
    name.setMinimumHorizontalScale (0.8f);
    name.onTextChange = [this]
    {
        view.session.setTrackName (*track, name.getText());
        name.setText (track->getName(), juce::dontSendNotification);
    };
    name.addMouseListener (this, false);

    colourButton.setTooltip (U ("Changer la couleur"));
    colourButton.onClick = [this] { chooseColour(); };
    colourButton.setAlpha (0.0f);       // la pastille est dessinée dans paint()

    armButton.setTooltip (U ("Enregistrer sur cette piste"));
    armButton.setButtonText (juce::String::charToString (0x25cf));
    armButton.setColour (juce::TextButton::buttonOnColourId, theme::record);
    armButton.setColour (juce::TextButton::textColourOffId, theme::record);
    armButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    armButton.onClick = [this]
    {
        view.selectTrack (track.get());
        view.session.setArmed (*track, ! view.session.isArmed (*track));
    };

    muteButton.setTooltip (U ("Couper le son de la piste (muet)"));
    muteButton.setColour (juce::TextButton::buttonOnColourId, theme::mute);
    muteButton.setColour (juce::TextButton::textColourOnId, theme::background);
    muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };

    soloButton.setTooltip (U ("Écouter seulement cette piste (solo)"));
    soloButton.setColour (juce::TextButton::buttonOnColourId, theme::solo);
    soloButton.setColour (juce::TextButton::textColourOnId, theme::background);
    soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };

    effectsButton.setTooltip (U ("Effets de la piste : anti-bruit, égaliseur, compresseur, delay, reverb (F)"));
    effectsButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    effectsButton.setColour (juce::TextButton::textColourOnId, theme::background);
    effectsButton.onClick = [this] { if (view.onShowEffects) view.onShowEffects (*track); };

    menuButton.setTooltip (U ("Options de la piste"));
    menuButton.setButtonText (juce::String::charToString (0x22ef));
    menuButton.onClick = [this] { showMenu(); };

    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setPopupDisplayEnabled (true, true, nullptr);
    volume.textFromValueFunction = [] (double v) { return v <= -60.0 ? U ("Silence") : juce::String (v, 1) + " dB"; };
    volume.setTooltip (U ("Volume (double-clic : 0 dB)"));
    volume.onValueChange = [this]
    {
        if (auto p = track->getVolumePlugin())
            p->setVolumeDb (volume.getValue() <= -60.0 ? -100.0f : (float) volume.getValue());
    };

    pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    pan.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.setPopupDisplayEnabled (true, true, nullptr);
    pan.textFromValueFunction = [] (double v)
    {
        const auto percent = juce::roundToInt (std::abs (v) * 100.0);
        return percent == 0 ? U ("Centre") : (v < 0 ? U ("Gauche ") : U ("Droite ")) + juce::String (percent) + " %";
    };
    pan.setTooltip (U ("Gauche / droite (double-clic : centre)"));
    pan.onValueChange = [this]
    {
        if (auto p = track->getVolumePlugin())
            p->setPan ((float) pan.getValue());
    };

    for (auto b : { &armButton, &muteButton, &soloButton, &effectsButton, &menuButton, &colourButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
    }

    for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &colourButton, (juce::Component*) &armButton,
                                (juce::Component*) &muteButton, (juce::Component*) &soloButton, (juce::Component*) &effectsButton, (juce::Component*) &menuButton,
                                (juce::Component*) &volume, (juce::Component*) &pan, (juce::Component*) &meter })
        addAndMakeVisible (c);

    refresh();
}

void HeaderView::refresh()
{
    if (! name.isBeingEdited())
        name.setText (track->getName(), juce::dontSendNotification);

    armButton.setToggleState (view.session.isArmed (*track), juce::dontSendNotification);
    muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);

    // Le bouton FX s'allume quand au moins un effet travaille sur la piste.
    const auto chain = Session::getChain (*track);
    effectsButton.setToggleState (std::any_of (chain.begin(), chain.end(), [] (auto e) { return Session::isEffectOn (*e); }), juce::dontSendNotification);

    if (auto p = track->getVolumePlugin())
    {
        if (! volume.isMouseButtonDown())
            volume.setValue (p->getVolumeDb(), juce::dontSendNotification);

        if (! pan.isMouseButtonDown())
            pan.setValue (p->getPan(), juce::dontSendNotification);
    }

    if (auto p = track->getLevelMeterPlugin())
        meter.setSource (&p->measurer);

    volume.setColour (juce::Slider::trackColourId, track->getColour());
    repaint();
}

void HeaderView::paint (juce::Graphics& g)
{
    const bool selected = view.getSelectedTrack() == track.get();
    const auto base = selected ? theme::selected.brighter (0.08f) : theme::panel;
    g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.05f), 0.0f, base.darker (0.12f), (float) getHeight()));
    g.fillAll();
    g.setColour (juce::Colours::white.withAlpha (selected ? 0.1f : 0.05f));
    g.fillRect (0, 0, getWidth(), 1);

    g.setColour (track->getColour().withMultipliedBrightness (selected ? 1.0f : 0.75f));
    g.fillRect (0, 0, 5, getHeight() - 1);

    // La pastille de couleur, comme une étiquette collée sur la tranche.
    const auto tag = colourButton.getBounds().toFloat().reduced (4.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (tag.expanded (1.0f), 3.5f);
    g.setColour (track->getColour());
    g.fillRoundedRectangle (tag, 3.0f);

    g.setColour (juce::Colours::black);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());
}

void HeaderView::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (12).withTrimmedRight (10).reduced (0, 8);

    auto top = r.removeFromTop (26);
    colourButton.setBounds (top.removeFromLeft (26));
    menuButton.setBounds (top.removeFromRight (30));
    name.setBounds (top.reduced (2, 0));

    r.removeFromTop (5);
    auto middle = r.removeFromTop (26);
    armButton.setBounds (middle.removeFromLeft (30));
    middle.removeFromLeft (5);
    muteButton.setBounds (middle.removeFromLeft (30));
    middle.removeFromLeft (5);
    soloButton.setBounds (middle.removeFromLeft (30));
    middle.removeFromLeft (5);
    effectsButton.setBounds (middle.removeFromLeft (36));
    pan.setBounds (middle.removeFromRight (28));
    volume.setBounds (middle.reduced (6, 0));

    r.removeFromTop (6);
    meter.setBounds (r.removeFromTop (8));
}

void HeaderView::mouseDown (const juce::MouseEvent& e)
{
    view.selectTrack (track.get());

    if (e.mods.isPopupMenu())
        showMenu();
}

void HeaderView::showMenu()
{
    juce::Component::SafePointer<HeaderView> safe (this);
    juce::PopupMenu m;

    m.addItem (U ("Renommer"), [safe] { if (safe != nullptr) safe->name.showEditor(); });
    m.addItem (U ("Changer la couleur"), [safe] { if (safe != nullptr) safe->chooseColour(); });
    m.addSeparator();
    m.addItem (U ("Supprimer la piste"), ! view.session.isRecording(), false, [safe]
    {
        // Annulable avec Ctrl+Z, donc pas besoin d'une fenêtre de confirmation.
        if (safe != nullptr)
        {
            auto& session = safe->view.session;
            te::AudioTrack::Ptr t (safe->track);
            session.edit->getUndoManager().beginNewTransaction();
            session.deleteTrack (*t);
        }
    });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton));
}

void HeaderView::chooseColour()
{
    te::AudioTrack::Ptr t (track);
    auto& session = view.session;

    auto palette = std::make_unique<ColourPalette> ([t, &session] (juce::Colour c) { session.setTrackColour (*t, c); });
    juce::CallOutBox::launchAsynchronously (std::move (palette), colourButton.getScreenBounds(), nullptr);
}

//==============================================================================
void RulerView::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    const auto lane = getLocalBounds().removeFromBottom (ArrangeView::keyLaneHeight);
    const auto times = getLocalBounds().withTrimmedBottom (lane.getHeight());
    const auto spacing = chooseTickSpacing (view.scale.pixelsPerSecond);
    const auto small = spacing / 5.0;
    const int top = view.session.isLooping() ? loopHeight + 1 : 0;          // la barre de la boucle prend le haut
    g.setFont (theme::label (13.0f));

    for (auto i = (juce::int64) std::floor (view.scale.startSeconds / small);; ++i)
    {
        const auto t = (double) i * small;
        const auto x = view.scale.toX (te::TimePosition::fromSeconds (t));

        if (x > (float) getWidth())
            break;

        const bool big = i % 5 == 0;
        g.setColour (big ? theme::dimText : theme::line.brighter (0.15f));
        g.fillRect (x, (float) times.getBottom() - (big ? 10.0f : 5.0f), 1.0f, big ? 10.0f : 5.0f);

        if (! big)
            continue;

        const auto total = juce::roundToInt (t * 100.0);
        auto label = juce::String::formatted ("%d:%02d", total / 6000, (total / 100) % 60);

        if (spacing < 1.0)
            label << "." << juce::String (total % 100).paddedLeft ('0', 2);

        g.setColour (theme::text.darker (0.2f));
        g.drawText (label, juce::roundToInt (x) + 5, top, 70, times.getHeight() - (top > 0 ? top : 5), juce::Justification::centredLeft);
    }

    if (view.session.isLooping())
    {
        const auto range = view.session.getLoop();
        const auto bar = juce::Rectangle<float>::leftTopRightBottom (view.scale.toX (range.getStart()), 1.0f, view.scale.toX (range.getEnd()), (float) loopHeight);
        const auto colour = view.session.isRecording() ? theme::dimText : theme::accent;        // en pause pendant une prise
        g.setColour (theme::groove);
        g.fillRect (0, 0, getWidth(), loopHeight + 1);
        g.setColour (colour.withAlpha (0.45f));
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (colour);

        for (auto x : { bar.getX(), bar.getRight() - 5.0f })
            g.fillRoundedRectangle (x, bar.getY(), 5.0f, bar.getHeight(), 2.0f);
    }

    // La tonalité, passage par passage. Le nom reste visible à gauche tant que son passage est à l'écran.
    g.setColour (theme::groove);
    g.fillRect (lane);

    if (view.session.edit != nullptr)
    {
        const auto steps = ProjectKey::getTimeline (*view.session.edit);
        const auto font = theme::label (12.0f, true);
        g.setFont (font);

        for (size_t i = 0; i < steps.size(); ++i)
        {
            const auto x1 = juce::jmax (0.0f, view.scale.toX (te::TimePosition::fromSeconds (steps[i].start)));
            const auto x2 = i + 1 < steps.size() ? view.scale.toX (te::TimePosition::fromSeconds (steps[i + 1].start)) : (float) getWidth();

            if (x2 <= 0.0f || x1 >= (float) getWidth())
                continue;

            const auto area = juce::Rectangle<float>::leftTopRightBottom (x1, (float) lane.getY(), juce::jmin (x2, (float) getWidth()), (float) lane.getBottom());
            g.setColour (theme::accent.withAlpha (i % 2 == 0 ? 0.13f : 0.24f));
            g.fillRect (area.reduced (0.0f, 1.0f).withTrimmedRight (1.0f));
            g.setColour (theme::accent);
            g.fillRect (area.getX(), area.getY() + 1.0f, 2.0f, area.getHeight() - 2.0f);

            // Trop étroit pour le nom entier : la forme courte, sinon rien.
            for (auto& name : { steps[i].key.getName(), steps[i].key.getShortName() })
                if (juce::GlyphArrangement::getStringWidth (font, name) + 10.0f < area.getWidth())
                {
                    g.setColour (theme::lcd);
                    g.drawText (name, area.withTrimmedLeft (7.0f), juce::Justification::centredLeft);
                    break;
                }
        }
    }

    g.setColour (juce::Colours::black);
    g.fillRect (0, lane.getY(), getWidth(), 1);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
}

RulerView::Part RulerView::getPartAt (juce::Point<int> p) const
{
    if (! view.session.isLooping() || p.y >= loopHeight + 2)
        return Part::playhead;

    const auto range = view.session.getLoop();
    const auto x1 = view.scale.toX (range.getStart()), x2 = view.scale.toX (range.getEnd());
    const auto toStart = std::abs ((float) p.x - x1), toEnd = std::abs ((float) p.x - x2);
    const auto reach = juce::jmax (4.0f, juce::jmin (9.0f, (x2 - x1) / 3.0f));

    if (juce::jmin (toStart, toEnd) <= reach)
        return toStart < toEnd ? Part::loopStart : Part::loopEnd;

    return (float) p.x > x1 && (float) p.x < x2 ? Part::wholeLoop : Part::newLoop;
}

void RulerView::mouseMove (const juce::MouseEvent& e)
{
    const auto part = getPartAt (e.getPosition());
    setMouseCursor (part == Part::loopStart || part == Part::loopEnd ? juce::MouseCursor::LeftRightResizeCursor
                     : part == Part::wholeLoop                       ? juce::MouseCursor::DraggingHandCursor
                                                                     : juce::MouseCursor::NormalCursor);
}

juce::String RulerView::getTooltip()
{
    switch (getPartAt (getMouseXYRelative()))
    {
        case Part::loopStart:
        case Part::loopEnd:     return U ("Tire pour choisir où la boucle commence et finit");
        case Part::wholeLoop:   return U ("Le passage qui se répète. Tire pour le déplacer, ou tire ses bords");
        case Part::newLoop:     return U ("Tire ici pour choisir un autre passage à répéter");
        case Part::playhead:    break;
    }

    return {};
}

void RulerView::mouseDown (const juce::MouseEvent& e)
{
    dragged = getPartAt (e.getPosition());
    grabbed = view.scale.toTime ((float) e.x).inSeconds();
    loopBefore = view.session.getLoop();

    if (dragged == Part::playhead)
        mouseDrag (e);
}

void RulerView::mouseDrag (const juce::MouseEvent& e)
{
    auto& session = view.session;

    if (session.edit == nullptr || session.isRecording())
        return;

    const auto now = view.scale.toTime ((float) e.x);

    if (dragged == Part::playhead)
        return session.edit->getTransport().setPosition (now);

    if (! e.mouseWasDraggedSinceMouseDown())
        return;

    // Les bords s'accrochent aux clips, au curseur et aux temps du beat.
    const auto snapped = [&] (double seconds)
    {
        const auto toClips = view.snap (seconds, nullptr), beat = session.getMetronome().getNearestBeat (seconds);
        return juce::jmax (0.0, toClips != seconds ? toClips : std::abs (beat - seconds) < 7.0 / view.scale.pixelsPerSecond ? beat : seconds);
    };

    auto start = loopBefore.getStart().inSeconds(), end = loopBefore.getEnd().inSeconds();

    if (dragged == Part::loopStart)
        start = juce::jmin (snapped (now.inSeconds()), end - Session::shortestLoop);
    else if (dragged == Part::loopEnd)
        end = juce::jmax (snapped (now.inSeconds()), start + Session::shortestLoop);
    else if (dragged == Part::wholeLoop)
    {
        const auto length = end - start;
        start = snapped (start + now.inSeconds() - grabbed);
        end = start + length;
    }
    else
    {
        start = snapped (juce::jmin (grabbed, now.inSeconds()));
        end = snapped (juce::jmax (grabbed, now.inSeconds()));
    }

    session.setLoop ({ te::TimePosition::fromSeconds (juce::jmax (0.0, start)), te::TimePosition::fromSeconds (juce::jmax (end, start + Session::shortestLoop)) });
    view.repaint();
}

//==============================================================================
ArrangeView::ArrangeView (Session& s) : session (s)
{
    addTrackButton.setButtonText (U ("+  Ajouter une piste"));
    addTrackButton.setWantsKeyboardFocus (false);
    addTrackButton.setMouseClickGrabsKeyboardFocus (false);
    addTrackButton.onClick = [this]
    {
        if (session.edit == nullptr || session.isRecording())
            return;

        session.edit->getUndoManager().beginNewTransaction();

        if (auto t = session.addTrack())
        {
            handleUpdateNowIfNeeded();
            selectTrack (t);
            scrollToTrack (*t);
        }
    };

    laneArea.setInterceptsMouseClicks (false, true);
    headerArea.setInterceptsMouseClicks (false, true);

    addAndMakeVisible (laneArea);
    addAndMakeVisible (headerArea);
    addAndMakeVisible (ruler);
    addAndMakeVisible (horizontal);
    addAndMakeVisible (vertical);
    headerArea.addAndMakeVisible (addTrackButton);

    horizontal.setAutoHide (false);
    horizontal.addListener (this);
    vertical.addListener (this);
    startTimerHz (60);
}

ArrangeView::~ArrangeView()
{
    projectClosing();
}

void ArrangeView::projectOpened()
{
    editState = session.edit->state;
    editState.addListener (this);
    scale = {};
    scrollY = 0;
    rebuild();

    if (auto first = session.getTracks().getFirst())
        selectTrack (first);

    zoomToFit();
}

void ArrangeView::projectClosing()
{
    cancelPendingUpdate();
    editState.removeListener (this);
    editState = {};
    selectedTrack = {};
    lanes.clear();
    headers.clear();
}

void ArrangeView::rebuild()
{
    lanes.clear();
    headers.clear();

    for (auto t : session.getTracks())
    {
        laneArea.addAndMakeVisible (lanes.add (new LaneView (*this, *t)));
        headerArea.addAndMakeVisible (headers.add (new HeaderView (*this, *t)));
    }

    resized();
}

juce::Rectangle<int> ArrangeView::getLaneBounds() const
{
    return getLocalBounds().withTrimmedLeft (headerWidth).withTrimmedTop (rulerHeight)
                           .withTrimmedBottom (scrollSize).withTrimmedRight (scrollSize);
}

void ArrangeView::resized()
{
    const auto area = getLaneBounds();
    laneArea.setBounds (area);
    headerArea.setBounds (0, rulerHeight, headerWidth, area.getHeight());
    ruler.setBounds (headerWidth, 0, area.getWidth(), rulerHeight);
    horizontal.setBounds (headerWidth, area.getBottom(), area.getWidth(), scrollSize);
    vertical.setBounds (area.getRight(), rulerHeight, scrollSize, area.getHeight());

    updateScrollBars();
    layoutRows();
}

void ArrangeView::layoutRows()
{
    int y = -scrollY;

    for (int i = 0; i < lanes.size(); ++i)
    {
        const bool visible = y + rowHeight > 0 && y < laneArea.getHeight();
        lanes[i]->setVisible (visible);
        headers[i]->setVisible (visible);

        lanes[i]->setBounds (0, y, laneArea.getWidth(), rowHeight);
        headers[i]->setBounds (0, y, headerWidth, rowHeight);

        if (visible)
        {
            lanes[i]->resized();
            lanes[i]->repaint();
        }

        y += rowHeight;
    }

    addTrackButton.setBounds (12, y + 10, headerWidth - 24, 34);
    ruler.repaint();
    repaint();
}

double ArrangeView::getVisibleSeconds() const   { return juce::jmax (1, laneArea.getWidth()) / scale.pixelsPerSecond; }

void ArrangeView::updateScrollBars()
{
    const auto contentHeight = lanes.size() * rowHeight + 60;
    scrollY = juce::jlimit (0, juce::jmax (0, contentHeight - laneArea.getHeight()), scrollY);
    vertical.setRangeLimits (0.0, juce::jmax (contentHeight, laneArea.getHeight()), juce::dontSendNotification);
    vertical.setCurrentRange (scrollY, laneArea.getHeight(), juce::dontSendNotification);

    const auto length = session.edit != nullptr ? session.edit->getLength().inSeconds() : 0.0;
    const auto total = juce::jmax (length + 30.0, scale.startSeconds + getVisibleSeconds());
    horizontal.setRangeLimits (0.0, total, juce::dontSendNotification);
    horizontal.setCurrentRange (scale.startSeconds, getVisibleSeconds(), juce::dontSendNotification);
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &vertical)
        scrollY = juce::roundToInt (start);
    else
        scale.startSeconds = start;

    layoutRows();
}

void ArrangeView::zoom (double factor, float anchorX)
{
    const auto anchor = scale.startSeconds + anchorX / scale.pixelsPerSecond;
    scale.pixelsPerSecond = juce::jlimit (0.5, 2000.0, scale.pixelsPerSecond * factor);
    scale.startSeconds = juce::jmax (0.0, anchor - anchorX / scale.pixelsPerSecond);
    updateScrollBars();
    layoutRows();
}

void ArrangeView::zoomToFit()
{
    const auto length = session.edit != nullptr ? session.edit->getLength().inSeconds() : 0.0;
    scale.startSeconds = 0.0;
    scale.pixelsPerSecond = length > 0.0 ? juce::jlimit (0.5, 200.0, laneArea.getWidth() * 0.95 / length) : 20.0;
    updateScrollBars();
    layoutRows();
}

void ArrangeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        const auto x = juce::jlimit (0, laneArea.getWidth(), e.getEventRelativeTo (&laneArea).x);
        zoom (std::pow (2.0, wheel.deltaY * 1.6), (float) x);
        return;
    }

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const auto delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        scale.startSeconds = juce::jmax (0.0, scale.startSeconds - delta * getVisibleSeconds() * 0.6);
    }
    else
    {
        scrollY -= juce::roundToInt (wheel.deltaY * 260.0f);
    }

    updateScrollBars();
    layoutRows();
}

//==============================================================================
void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    g.setColour (theme::panel.darker (0.15f));
    g.fillRect (0, 0, headerWidth, getHeight());

    auto corner = juce::Rectangle<int> (headerWidth, rulerHeight);
    theme::drawPanel (g, corner);
    g.setColour (juce::Colours::black);
    g.fillRect (corner.removeFromBottom (1));
    g.fillRect (headerWidth - 1, 0, 1, getHeight());

    const auto n = lanes.size();
    theme::drawEngraved (g, juce::String (n) + (n > 1 ? " pistes" : " piste"), corner.withTrimmedBottom (keyLaneHeight).withTrimmedLeft (14));
    g.setFont (theme::label (11.0f));
    g.setColour (theme::dimText);
    g.drawText (U ("Tonalité"), corner.removeFromBottom (keyLaneHeight).withTrimmedRight (10), juce::Justification::centredRight);
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    const auto area = getLaneBounds();

    if (session.edit != nullptr && session.edit->getLength() <= te::TimeDuration() && ! session.isRecording())
    {
        const auto below = area.withTrimmedTop (juce::jmax (0, lanes.size() * rowHeight - scrollY));

        if (below.getHeight() > 60)
        {
            g.setColour (theme::dimText);
            g.setFont (17.0f);
            g.drawText (U ("Glisse un beat ici (MP3, WAV, M4A…) ou clique sur « Importer »"),
                        below, juce::Justification::centred);
        }
    }

    if (dropPosition.x >= 0)
    {
        const auto y = area.getY() + juce::jlimit (0, lanes.size(), (dropPosition.y - area.getY() + scrollY) / rowHeight) * rowHeight - scrollY;
        g.setColour (theme::accent.withAlpha (0.16f));
        g.fillRect (area.getIntersection ({ area.getX(), y, area.getWidth(), rowHeight }));
        g.setColour (theme::accent);
        g.fillRect (juce::jmax (area.getX(), dropPosition.x), area.getY(), 2, area.getHeight());
    }

    if (session.isLooping())
    {
        // Ce qui est hors de la boucle s'assombrit un peu : on voit tout de suite ce qui va se répéter.
        const auto range = session.getLoop();
        const auto left = juce::jlimit (0, area.getWidth(), juce::roundToInt (scale.toX (range.getStart()))), right = juce::jlimit (0, area.getWidth(), juce::roundToInt (scale.toX (range.getEnd())));
        g.setColour (juce::Colours::black.withAlpha (session.isRecording() ? 0.0f : 0.28f));
        g.fillRect (area.withWidth (left));
        g.fillRect (area.withTrimmedLeft (right));
    }

    if (session.edit != nullptr)
    {
        const auto x = scale.toX (session.edit->getTransport().getPosition());

        if (x >= 0.0f && x <= (float) area.getWidth())
        {
            const auto px = (float) area.getX() + x;
            g.setColour (session.isRecording() ? theme::record : juce::Colours::white);
            g.fillRect (px - 0.75f, (float) (rulerHeight - keyLaneHeight) - 6.0f, 1.5f, (float) area.getHeight() + (float) keyLaneHeight + 6.0f);

            juce::Path marker;
            const auto tip = (float) (rulerHeight - keyLaneHeight);
            marker.addTriangle (px - 6.0f, tip - 10.0f, px + 6.0f, tip - 10.0f, px, tip);
            g.fillPath (marker);
        }
    }
}

void ArrangeView::timerCallback()
{
    if (session.edit == nullptr)
        return;

    for (auto l : lanes)
        if (l->isVisible())
            l->updateRecording();

    const auto x = scale.toX (session.edit->getTransport().getPosition());

    if (std::abs (x - lastPlayheadX) < 0.25f)
        return;

    // Pendant la lecture, l'affichage tourne la page quand le curseur sort de l'écran.
    if (session.isPlaying() && ! isMouseButtonDown (true) && (x > (float) laneArea.getWidth() || x < 0.0f))
    {
        scale.startSeconds = juce::jmax (0.0, session.edit->getTransport().getPosition().inSeconds() - getVisibleSeconds() * 0.05);
        updateScrollBars();
        layoutRows();
        lastPlayheadX = scale.toX (session.edit->getTransport().getPosition());
        return;
    }

    for (auto position : { lastPlayheadX, x })
        repaint (headerWidth + juce::roundToInt (position) - 9, 0, 18, getHeight());

    lastPlayheadX = x;
}

//==============================================================================
te::AudioTrack* ArrangeView::trackAt (int y) const
{
    const auto row = (y + scrollY) / rowHeight;
    return y + scrollY >= 0 && juce::isPositiveAndBelow (row, lanes.size()) ? &lanes[row]->getTrack() : nullptr;
}

void ArrangeView::selectTrack (te::AudioTrack* t)
{
    const auto id = t != nullptr ? t->itemID : te::EditItemID();

    if (id == selectedTrack)
        return;

    selectedTrack = id;

    for (auto h : headers)  h->repaint();
    for (auto l : lanes)    l->repaint();
}

te::AudioTrack* ArrangeView::getSelectedTrack() const
{
    for (auto l : lanes)
        if (l->getTrack().itemID == selectedTrack)
            return &l->getTrack();

    return nullptr;
}

juce::Component* ArrangeView::getTrackButton (const te::AudioTrack& t, bool armButton) const
{
    for (auto h : headers)
        if (&h->getTrack() == &t)
            return armButton ? &h->getArmButton() : &h->getEffectsButton();

    return nullptr;
}

void ArrangeView::scrollToTime (te::TimePosition time)
{
    const auto t = time.inSeconds();

    if (t >= scale.startSeconds && t < scale.startSeconds + getVisibleSeconds() * 0.95)
        return;

    scale.startSeconds = juce::jmax (0.0, t - getVisibleSeconds() * 0.1);
    updateScrollBars();
    layoutRows();
}

void ArrangeView::scrollToTrack (te::AudioTrack& t)
{
    for (int i = 0; i < lanes.size(); ++i)
    {
        if (&lanes[i]->getTrack() == &t)
        {
            const auto top = i * rowHeight;

            if (top < scrollY)
                scrollY = top;
            else if (top + rowHeight + 54 > scrollY + laneArea.getHeight())
                scrollY = top + rowHeight + 54 - laneArea.getHeight();

            updateScrollBars();
            layoutRows();
            return;
        }
    }
}

//==============================================================================
double ArrangeView::snap (double seconds, const te::Clip* ignored) const
{
    auto best = seconds, distance = 7.0 / scale.pixelsPerSecond;

    auto consider = [&] (te::TimePosition t)
    {
        if (const auto d = std::abs (t.inSeconds() - seconds); d < distance)
        {
            distance = d;
            best = t.inSeconds();
        }
    };

    consider ({});
    consider (session.edit->getTransport().getPosition());

    for (auto track : session.getTracks())
        for (auto c : track->getClips())
            if (c != ignored)
            {
                consider (c->getPosition().getStart());
                consider (c->getPosition().getEnd());
            }

    return best;
}

te::Clip::Ptr ArrangeView::getSelectedClip() const
{
    return session.edit != nullptr && ! session.isRecording() ? session.selection.getItemsOfType<te::Clip>().getFirst() : nullptr;
}

void ArrangeView::toggleLoop()
{
    if (session.edit == nullptr)
        return;

    if (! session.isLooping() && session.getLoop().getLength().inSeconds() < Session::shortestLoop)
    {
        const auto beat = 60.0 / session.getBpm(), length = session.edit->getLength().inSeconds();
        const auto start = juce::jmax (0.0, session.getMetronome().getNearestBeat (session.edit->getTransport().getPosition().inSeconds()));
        auto range = te::TimeRange (te::TimePosition::fromSeconds (start), te::TimeDuration::fromSeconds (16.0 * beat));

        if (const auto clip = getSelectedClip(); clip != nullptr)
            range = clip->getEditTimeRange();
        else if (range.getEnd().inSeconds() > length && start < length - 1.0)
            range = range.withEnd (te::TimePosition::fromSeconds (length));

        session.setLoop (range);
    }

    session.setLooping (! session.isLooping());
    repaint();
}

void ArrangeView::loop (te::TimeRange range)
{
    session.setLoop (range);
    session.setLooping (true);
    repaint();
}

void ArrangeView::splitAtPlayhead()
{
    if (session.edit == nullptr || session.isRecording())
        return;

    const auto time = session.edit->getTransport().getPosition();
    auto under = [time] (te::Clip* c) { return c != nullptr && c->getEditTimeRange().reduced (te::TimeDuration::fromSeconds (0.001)).contains (time); };
    auto clip = getSelectedClip();

    // Sans clip choisi sous le curseur, on prend celui de la piste sélectionnée.
    if (! under (clip.get()))
    {
        clip = nullptr;

        if (auto track = getSelectedTrack())
            for (auto c : track->getClips())
                if (under (c))
                    clip = c;
    }

    if (clip == nullptr)
    {
        if (onHint)
            onHint (U ("Place le curseur sur un clip, puis coupe"));

        return;
    }

    if (auto right = session.splitClip (*clip, time))
        session.selection.selectOnly (right.get());
}

void ArrangeView::duplicateSelection()
{
    if (auto clip = getSelectedClip())
        if (auto copy = session.duplicateClip (*clip))
            session.selection.selectOnly (copy.get());
}

void ArrangeView::copySelection()
{
    if (auto clip = getSelectedClip())
    {
        session.copyClip (*clip);

        if (onHint)
            onHint (U ("Clip copié : place le curseur, puis Ctrl+V"));
    }
}

void ArrangeView::paste (te::AudioTrack* track, te::TimePosition time)
{
    if (track == nullptr || ! session.hasCopiedClip() || session.isRecording())
        return;

    if (auto copy = session.pasteClip (*track, time))
        session.selection.selectOnly (copy.get());
    else if (onHint)
        onHint (U ("Pas assez de place ici : choisis un endroit vide"));
}

void ArrangeView::deleteSelection()
{
    if (session.edit == nullptr || session.isRecording())
        return;

    juce::ReferenceCountedArray<te::Clip> clips;

    for (auto c : session.selection.getItemsOfType<te::Clip>())
        clips.add (c);

    session.selection.deselectAll();
    session.deleteClips (clips);
}

void ArrangeView::refreshHeaders()
{
    for (auto h : headers)
        h->refresh();
}

//==============================================================================
bool ArrangeView::isInterestedInDragSource (const SourceDetails& d)
{
    return session.edit != nullptr && ! session.isRecording() && SoundLibrary::fromDragText (d.description.toString()) != nullptr;
}

void ArrangeView::itemDragMove (const SourceDetails& d)     { fileDragMove ({}, d.localPosition.x, d.localPosition.y); }
void ArrangeView::itemDragExit (const SourceDetails&)       { fileDragExit ({}); }

void ArrangeView::itemDropped (const SourceDetails& d)
{
    showDropTarget ({ -1, -1 });
    const auto p = laneArea.getLocalPoint (this, d.localPosition);

    if (const auto sound = SoundLibrary::fromDragText (d.description.toString()); sound != nullptr && onSoundDropped)
        onSoundDropped (*sound, trackAt (p.y), te::TimePosition::fromSeconds (snap (scale.toTime ((float) juce::jmax (0, p.x)).inSeconds(), nullptr)));
}

//==============================================================================
bool ArrangeView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (Session::canImport (juce::File (f)))
            return session.edit != nullptr && ! session.isRecording();

    return false;
}

void ArrangeView::fileDragMove (const juce::StringArray&, int x, int y)     { showDropTarget ({ x, y }); }
void ArrangeView::fileDragExit (const juce::StringArray&)                   { showDropTarget ({ -1, -1 }); }

void ArrangeView::filesDropped (const juce::StringArray& paths, int x, int y)
{
    showDropTarget ({ -1, -1 });

    juce::Array<juce::File> files;

    for (auto& p : paths)
        if (Session::canImport (juce::File (p)))
            files.add (juce::File (p));

    const auto area = getLaneBounds();
    auto time = scale.toTime ((float) juce::jmax (0, x - area.getX()));

    // Tout près du début : on cale le son exactement à zéro.
    if (time.inSeconds() * scale.pixelsPerSecond < 14.0 && scale.startSeconds == 0.0)
        time = {};

    if (onImport && ! files.isEmpty())
        onImport (files, trackAt (y - area.getY()), time);
}

//==============================================================================
void ArrangeView::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& property)
{
    if (te::Clip::isClipState (v))
    {
        needsClips = needsClips || property == te::IDs::source;
        needsLayout = true;
        triggerAsyncUpdate();
    }
    else if (te::TrackList::isTrack (v) || v.hasType (te::IDs::PLUGIN))
    {
        needsHeaders = true;

        if (property == te::IDs::colour)
            needsLayout = true;

        triggerAsyncUpdate();
    }
}

void ArrangeView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (te::TrackList::isTrack (child))         needsRebuild = true;
    else if (te::Clip::isClipState (child))     needsClips = true;
    else if (child.hasType (te::IDs::PLUGIN))   needsHeaders = true;
    else                                        return;

    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    // Les composants gardent une référence comptée sur leur piste ou leur clip : pas de pointeur mort ici.
    valueTreeChildAdded (parent, child);
}

void ArrangeView::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
{
    if (parent == editState)
    {
        needsRebuild = true;
        triggerAsyncUpdate();
    }
}

void ArrangeView::handleAsyncUpdate()
{
    if (session.edit == nullptr)
        return;

    const bool clipsChanged = std::exchange (needsClips, false), layoutChanged = std::exchange (needsLayout, false);

    if (std::exchange (needsRebuild, false))
        rebuild();
    else if (clipsChanged)
        for (auto l : lanes)
            l->rebuildClips();

    if (std::exchange (needsHeaders, false))
        refreshHeaders();

    // Tourner le bouton d'un effet arrive aussi ici : inutile de redessiner toutes les pistes pour cela.
    if (clipsChanged || layoutChanged)
    {
        updateScrollBars();
        layoutRows();
    }
}
