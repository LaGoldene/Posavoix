// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Session.h"
#include "SoundLibrary.h"

//==============================================================================
/** Conversion temps <-> pixels, partagée par la règle, les pistes et le curseur. */
struct TimeScale
{
    double pixelsPerSecond = 40.0, startSeconds = 0.0;

    float toX (te::TimePosition t) const        { return (float) ((t.inSeconds() - startSeconds) * pixelsPerSecond); }
    te::TimePosition toTime (float x) const     { return te::TimePosition::fromSeconds (juce::jmax (0.0, startSeconds + x / pixelsPerSecond)); }
};

class ArrangeView;

//==============================================================================
/** Vu-mètre horizontal à segments : vert, jaune, puis rouge quand le son sature. */
class LevelMeter  : public juce::Component,
                    private juce::Timer
{
public:
    LevelMeter();
    ~LevelMeter() override;

    void setSource (te::LevelMeasurer*);
    float getLevelDb() const                { return levelDb; }
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;

    juce::WeakReference<te::LevelMeasurer> source;
    te::LevelMeasurer::Client client;
    float levelDb = -100.0f, peakDb = -100.0f;
    juce::uint32 clipTime = 0, peakTime = 0;
};

//==============================================================================
/** Un son posé sur une piste. On le tire pour le déplacer, par un bord pour le raccourcir,
    ou par un des deux points du haut pour faire un fondu. */
class ClipView  : public juce::Component,
                  public juce::TooltipClient,
                  private juce::ChangeListener
{
public:
    ClipView (ArrangeView&, te::WaveAudioClip&);
    ~ClipView() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
    void mouseExit (const juce::MouseEvent&) override       { repaint(); }
    juce::String getTooltip() override;

    te::WaveAudioClip& getClip() const      { return *clip; }
    void updateBounds();

private:
    enum class Zone { move, trimStart, trimEnd, fadeIn, fadeOut };

    void changeListenerCallback (juce::ChangeBroadcaster*) override     { repaint(); }
    Zone getZone (juce::Point<int>) const;
    te::ClipPosition getShownPosition() const               { return dragging ? dragPosition : clip->getPosition(); }
    double getShownFade (bool fadeIn) const;
    juce::Point<float> getFadeHandle (bool fadeIn) const;
    void showMenu (te::TimePosition clicked);

    ArrangeView& view;
    te::WaveAudioClip::Ptr clip;
    std::unique_ptr<te::SmartThumbnail> thumbnail;

    bool dragging = false;
    Zone zone = Zone::move;
    te::ClipPosition dragPosition;      // ce qui est affiché pendant qu'on tire
    double dragFadeIn = 0.0, dragFadeOut = 0.0;
    te::AudioTrack* dragTrack = nullptr;
};

//==============================================================================
/** La zone de temps d'une piste, avec ses clips. */
class LaneView  : public juce::Component
{
public:
    LaneView (ArrangeView&, te::AudioTrack&);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    void rebuildClips();
    void updateRecording();
    te::AudioTrack& getTrack() const        { return *track; }
    juce::OwnedArray<ClipView> clips;

private:
    ArrangeView& view;
    te::AudioTrack::Ptr track;
    te::RecordingThumbnailManager::Thumbnail::Ptr recordingThumb;
    bool wasRecording = false;
};

//==============================================================================
/** L'en-tête d'une piste : nom, couleur, boutons, volume. */
class HeaderView  : public juce::Component
{
public:
    HeaderView (ArrangeView&, te::AudioTrack&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    void refresh();
    void showMenu();
    void chooseColour();
    te::AudioTrack& getTrack() const        { return *track; }
    juce::Component& getArmButton()         { return armButton; }
    juce::Component& getEffectsButton()     { return effectsButton; }

private:
    ArrangeView& view;
    te::AudioTrack::Ptr track;
    juce::Label name;
    juce::TextButton colourButton, armButton, muteButton { "M" }, soloButton { "S" }, effectsButton { "FX" }, menuButton;
    juce::Slider volume, pan;
    LevelMeter meter;
};

//==============================================================================
class RulerView  : public juce::Component,
                   public juce::TooltipClient
{
public:
    explicit RulerView (ArrangeView& v) : view (v) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    static constexpr int loopHeight = 12;           // la barre de la boucle, en haut de la règle

private:
    enum class Part { playhead, loopStart, loopEnd, wholeLoop, newLoop };
    Part getPartAt (juce::Point<int>) const;

    ArrangeView& view;
    Part dragged = Part::playhead;
    double grabbed = 0.0;                           // l'instant attrapé
    te::TimeRange loopBefore;
};

//==============================================================================
/** Toute la zone de travail : en-têtes à gauche, temps à droite. */
class ArrangeView  : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget,
                     private juce::ScrollBar::Listener,
                     private te::ValueTreeAllEventListener,
                     private juce::AsyncUpdater,
                     private juce::Timer
{
public:
    explicit ArrangeView (Session&);
    ~ArrangeView() override;

    void projectOpened();
    /** Un fichier son est revenu, ou parti : redessine les formes d'onde. */
    void refreshWaves()                     { needsClips = true; triggerAsyncUpdate(); }
    void projectClosing();

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    // Un son tiré depuis le panneau « Sons ».
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    void zoom (double factor, float anchorX);
    void zoomToFit();
    void scrollToTrack (te::AudioTrack&);
    void selectTrack (te::AudioTrack*);
    te::AudioTrack* getSelectedTrack() const;
    void refreshHeaders();
    /** La piste sous cette hauteur (coordonnées de la zone des pistes), ou nullptr. */
    te::AudioTrack* trackAt (int laneAreaY) const;
    /** Rapproche un instant du début, du curseur ou du bord d'un autre clip, s'il en est tout près. */
    double snap (double seconds, const te::Clip* ignored) const;
    /** Allume ou éteint la boucle. La première fois, sur le clip choisi, sinon sur quatre mesures à partir du curseur. */
    void toggleLoop();
    void loop (te::TimeRange);
    /** Montre où un son va arriver (coordonnées de cette vue), ou {-1, -1} pour ne rien montrer. */
    void showDropTarget (juce::Point<int> p)    { dropPosition = p; repaint(); }

    // Montage du clip sélectionné.
    void splitAtPlayhead();
    /** Fait défiler jusqu'à cet instant s'il n'est pas à l'écran. */
    void scrollToTime (te::TimePosition);
    void duplicateSelection();
    void copySelection();
    void deleteSelection();
    void paste (te::AudioTrack*, te::TimePosition);
    int getNumRows() const                  { return lanes.size(); }

    // Pour montrer un bouton pendant le tutoriel.
    juce::Component* getTrackButton (const te::AudioTrack&, bool armButton) const;     // sinon, le bouton FX
    juce::Component& getAddTrackButton()    { return addTrackButton; }

    std::function<void (juce::Array<juce::File>, te::AudioTrack*, te::TimePosition)> onImport;
    std::function<void (const Sound&, te::AudioTrack*, te::TimePosition)> onSoundDropped;
    std::function<void (te::AudioTrack&)> onShowEffects;
    std::function<void (te::WaveAudioClip&)> onFindSound;       // le fichier de ce clip n'est plus là
    std::function<void()> onLoopChanged;            // depuis le menu d'un clip
    std::function<void (juce::String)> onHint;      // explique pourquoi une action n'a rien fait

    Session& session;
    TimeScale scale;
    juce::Component laneArea;

    static constexpr int headerWidth = 292, rowHeight = 92, rulerHeight = 46, scrollSize = 12;
    static constexpr int keyLaneHeight = 17;        // la bande des tonalités, en bas de la règle

private:
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;

    te::Clip::Ptr getSelectedClip() const;
    void rebuild();
    void layoutRows();
    void updateScrollBars();
    double getVisibleSeconds() const;
    juce::Rectangle<int> getLaneBounds() const;

    juce::ValueTree editState;
    juce::Component headerArea;
    RulerView ruler { *this };
    juce::OwnedArray<LaneView> lanes;
    juce::OwnedArray<HeaderView> headers;
    juce::ScrollBar horizontal { false }, vertical { true };
    juce::TextButton addTrackButton;
    juce::Point<int> dropPosition { -1, -1 };
    te::EditItemID selectedTrack;
    int scrollY = 0;
    float lastPlayheadX = -1.0f;
    bool needsRebuild = false, needsClips = false, needsLayout = false, needsHeaders = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangeView)
};
