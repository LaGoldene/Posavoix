// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "EffectsPanel.h"

namespace
{
    using Effect = juce::ReferenceCountedObjectPtr<StudioEffect>;

    void beginUndoStep (te::Plugin& e)      { e.edit.getUndoManager().beginNewTransaction(); }

    //==============================================================================
    /** Un réglage : son nom, puis un bouton rotatif, une liste ou un interrupteur. */
    class ParamView  : public juce::Component
    {
    public:
        ParamView (Effect e, int i) : effect (e), index (i), param (e->info.params[(size_t) i])
        {
            title.setText (param.name, juce::dontSendNotification);
            title.setJustificationType (juce::Justification::centred);
            title.setFont (theme::label (14.0f));
            title.setColour (juce::Label::textColourId, theme::text.darker (0.2f));
            title.setMinimumHorizontalScale (0.8f);
            title.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (title);

            if (param.kind == EffectParam::Kind::knob)          setUpKnob();
            else if (param.kind == EffectParam::Kind::choice)   setUpList();
            else                                                setUpToggle();

            refresh();
        }

        int getPreferredWidth() const       { return param.kind == EffectParam::Kind::knob ? 78 : 112; }

        void refresh()
        {
            auto value = effect->getValue (index);

            // Un autotune qui suit le projet montre la tonalité dont il se sert vraiment.
            if (index <= StudioEffect::scaleParam && effect->isFollowingKey())
                if (const auto key = ProjectKey::getKeyAt (effect->edit, effect->edit.getTransport().getPosition().inSeconds()))
                    value = index == StudioEffect::keyParam ? (float) key->root : key->minor ? 2.0f : 1.0f;

            if (! knob.isMouseButtonDown())
                knob.setValue (value, juce::dontSendNotification);

            list.setSelectedItemIndex (juce::roundToInt (value), juce::dontSendNotification);
            toggle.setToggleState (value >= 0.5f, juce::dontSendNotification);
            toggle.setButtonText (param.toText (value));
        }

        void setActive (bool active)
        {
            setEnabled (active);
            setAlpha (active ? 1.0f : 0.4f);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            title.setBounds (r.removeFromTop (18));
            knob.setBounds (r);
            list.setBounds (r.withSizeKeepingCentre (r.getWidth() - 10, 28));
            toggle.setBounds (r.withSizeKeepingCentre (64, 28));
        }

    private:
        void setUpKnob()
        {
            const auto range = param.getRange();
            knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 20);
            knob.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            knob.textFromValueFunction = [this] (double v) { return param.toText ((float) v); };
            knob.valueFromTextFunction = [this] (const juce::String& t) { return (double) param.fromText (t); };
            knob.setNormalisableRange ({ range.start, range.end, 0.0, range.skew });
            knob.setDoubleClickReturnValue (true, param.initial);
            knob.setTooltip (param.help);
            knob.setTitle (param.name);
            knob.setWantsKeyboardFocus (false);
            knob.setScrollWheelEnabled (false);     // la molette sert à faire défiler les effets
            knob.onDragStart = [this] { beginUndoStep (*effect); };
            knob.onValueChange = [this] { effect->setValue (index, (float) knob.getValue()); };
            addAndMakeVisible (knob);
        }

        void setUpList()
        {
            list.addItemList (param.choices, 1);
            list.setTooltip (param.help);
            list.setWantsKeyboardFocus (false);
            list.onChange = [this]
            {
                const auto chosen = list.getSelectedItemIndex();
                beginUndoStep (*effect);

                // Choisir une tonalité ici, c'est ne plus suivre celle du projet.
                if (index <= StudioEffect::scaleParam && effect->isFollowingKey())
                    effect->setFollowingKey (false);

                effect->setValue (index, (float) chosen);
            };
            addAndMakeVisible (list);
        }

        void setUpToggle()
        {
            toggle.setTooltip (param.help);
            toggle.setWantsKeyboardFocus (false);
            toggle.setMouseClickGrabsKeyboardFocus (false);
            toggle.onClick = [this] { beginUndoStep (*effect); effect->setValue (index, effect->getValue (index) >= 0.5f ? 0.0f : 1.0f); };
            addAndMakeVisible (toggle);
        }

        Effect effect;
        const int index;
        const EffectParam& param;
        juce::Label title;
        juce::Slider knob;
        juce::ComboBox list;
        juce::TextButton toggle;
    };

    //==============================================================================
    /** Courbe de l'égaliseur : on tire les points avec la souris. */
    class EqCurve  : public juce::Component
    {
    public:
        explicit EqCurve (Effect e) : effect (e)    { setMouseCursor (juce::MouseCursor::NormalCursor); }

        void paint (juce::Graphics& g) override
        {
            const auto area = getPlot();
            theme::drawWell (g, getLocalBounds().toFloat());
            g.setFont (theme::label (11.5f));

            for (auto [f, label] : { std::pair (50.0, "50"), std::pair (100.0, "100"), std::pair (500.0, "500"), std::pair (1000.0, "1k"),
                                     std::pair (5000.0, "5k"), std::pair (10000.0, "10k") })
            {
                g.setColour (theme::line.withAlpha (0.7f));
                g.fillRect (toX (f), area.getY(), 1.0f, area.getHeight());
                g.setColour (theme::dimText.withAlpha (0.75f));
                g.drawText (label, juce::roundToInt (toX (f)) + 3, getHeight() - 15, 40, 14, juce::Justification::centredLeft);
            }

            g.setColour (theme::line);
            g.fillRect (area.getX(), toY (0.0f), area.getWidth(), 1.0f);

            std::array<float, EqParams::count> values;

            for (int i = 0; i < EqParams::count; ++i)
                values[(size_t) i] = effect->getValue (i);

            juce::Path curve;

            for (float x = area.getX(); x <= area.getRight(); x += 2.0f)
            {
                const auto y = toY (juce::jlimit (-maxDb, maxDb, getEqResponseDb (values.data(), toFrequency (x), 48000.0)));

                if (x == area.getX())   curve.startNewSubPath (x, y);
                else                    curve.lineTo (x, y);
            }

            auto filled = curve;
            filled.lineTo (area.getRight(), toY (0.0f));
            filled.lineTo (area.getX(), toY (0.0f));
            filled.closeSubPath();
            g.setColour (theme::accent.withAlpha (0.15f));
            g.fillPath (filled);
            g.setColour (theme::accent);
            g.strokePath (curve, juce::PathStrokeType (2.0f));

            for (int n = 0; n < numNodes; ++n)
            {
                const auto p = getNodePosition (n);
                g.setColour (theme::trackColours()[nodes[n].colour].withAlpha (n == active ? 1.0f : 0.85f));
                g.fillEllipse (juce::Rectangle<float> (n == active ? 16.0f : 13.0f, n == active ? 16.0f : 13.0f).withCentre (p));
                g.setColour (theme::background);
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (juce::String (n + 1), juce::Rectangle<float> (16.0f, 16.0f).withCentre (p), juce::Justification::centred);
            }

            g.setColour (active >= 0 ? theme::text : theme::dimText);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText (describe (active), getLocalBounds().removeFromTop (18).reduced (8, 0), juce::Justification::centredLeft);
        }

        void mouseMove (const juce::MouseEvent& e) override     { setActiveNode (findNode (e.position)); }
        void mouseExit (const juce::MouseEvent&) override       { setActiveNode (-1); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            setActiveNode (findNode (e.position));

            if (active >= 0)
                beginUndoStep (*effect);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (active < 0)
                return;

            const auto& node = nodes[active];
            effect->setValue (node.frequency, (float) toFrequency (e.position.x));

            if (node.gain >= 0)
            {
                const auto db = toDb (e.position.y);
                effect->setValue (node.gain, std::abs (db) < 0.4f ? 0.0f : db);
            }

            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const auto n = findNode (e.position); n >= 0)
            {
                beginUndoStep (*effect);
                const auto& params = effect->info.params;

                for (auto i : { nodes[n].frequency, nodes[n].gain, nodes[n].width })
                    if (i >= 0)
                        effect->setValue (i, params[(size_t) i].initial);
            }
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            if (const auto n = findNode (e.position); n >= 0 && nodes[n].width >= 0)
                effect->setValue (nodes[n].width, effect->getValue (nodes[n].width) * std::pow (2.0f, wheel.deltaY * 2.0f));
            else
                Component::mouseWheelMove (e, wheel);
        }

        juce::Point<float> getNodePosition (int n) const
        {
            const auto& node = nodes[n];
            return { toX (effect->getValue (node.frequency)), toY (node.gain >= 0 ? effect->getValue (node.gain) : 0.0f) };
        }

    private:
        struct Node { int frequency, gain, width, colour; };
        static constexpr int numNodes = 5;
        static constexpr Node nodes[numNodes] { { EqParams::lowCut, -1, -1, 11 },
                                                { EqParams::lowFreq, EqParams::lowGain, -1, 1 },
                                                { EqParams::mid1Freq, EqParams::mid1Gain, EqParams::mid1Q, 3 },
                                                { EqParams::mid2Freq, EqParams::mid2Gain, EqParams::mid2Q, 4 },
                                                { EqParams::highFreq, EqParams::highGain, -1, 2 } };
        static constexpr float maxDb = 20.0f;

        juce::Rectangle<float> getPlot() const      { return getLocalBounds().toFloat().withTrimmedTop (18.0f).withTrimmedBottom (14.0f).reduced (8.0f, 0.0f); }
        float toX (double f) const                  { const auto a = getPlot(); return a.getX() + a.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
        double toFrequency (float x) const          { const auto a = getPlot(); return 20.0 * std::pow (1000.0, (double) ((x - a.getX()) / a.getWidth())); }
        float toY (float db) const                  { const auto a = getPlot(); return a.getCentreY() - db / maxDb * a.getHeight() * 0.5f; }
        float toDb (float y) const                  { const auto a = getPlot(); return (a.getCentreY() - y) / (a.getHeight() * 0.5f) * maxDb; }

        int findNode (juce::Point<float> p) const
        {
            int best = -1;
            float distance = 15.0f;

            for (int n = 0; n < numNodes; ++n)
                if (const auto d = getNodePosition (n).getDistanceFrom (p); d < distance)
                {
                    distance = d;
                    best = n;
                }

            return best;
        }

        void setActiveNode (int n)
        {
            if (std::exchange (active, n) == n)
                return;

            setMouseCursor (n >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }

        juce::String describe (int n) const
        {
            if (n < 0)
                return U ("Tire un point pour régler le son. Double-clic : remettre à zéro.");

            const auto& params = effect->info.params;
            auto show = [&] (int i) { return params[(size_t) i].toText (effect->getValue (i)); };
            const auto& node = nodes[n];

            if (node.gain < 0)
                return params[(size_t) node.frequency].name + U (" : ") + (effect->getValue (node.frequency) > 20.5f ? show (node.frequency) : U ("éteint (tire vers la droite)"));

            return params[(size_t) node.frequency].name + U (" : ") + show (node.frequency) + U (", ") + (effect->getValue (node.gain) > 0.0f ? "+" : "")
                     + show (node.gain) + (node.width >= 0 ? U (", finesse ") + show (node.width) + U (" (molette)") : juce::String());
        }

        Effect effect;
        int active = -1;
    };

    //==============================================================================
    /** Montre de combien le compresseur baisse le son. */
    class ReductionMeter  : public juce::Component,
                            public juce::SettableTooltipClient,
                            private juce::Timer
    {
    public:
        explicit ReductionMeter (Effect e) : effect (e)
        {
            setTooltip (U ("De combien le compresseur baisse le son en ce moment"));
            startTimerHz (30);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            const auto label = r.removeFromBottom (20);
            const auto bar = r.reduced (0, 2).withSizeKeepingCentre (12, r.getHeight() - 4).toFloat();
            theme::drawWell (g, bar, 2.0f);

            // Un segment par décibel et demi, allumé du haut vers le bas.
            const auto inside = bar.reduced (2.0f).withTrimmedBottom (1.0f);
            const auto step = inside.getHeight() / 16.0f;

            for (int i = 0; i < 16; ++i)
            {
                g.setColour (shown > (float) i * 1.5f + 0.4f ? theme::accent : theme::accent.withMultipliedBrightness (0.2f));
                g.fillRect (inside.getX(), inside.getY() + (float) i * step, inside.getWidth(), step - 1.0f);
            }

            g.setColour (theme::dimText);
            g.setFont (theme::label (12.5f));
            g.drawText (shown < 0.05f ? juce::String ("0 dB") : "-" + juce::String (juce::roundToInt (shown)) + " dB", label, juce::Justification::centred);
        }

    private:
        void timerCallback() override
        {
            const auto next = juce::jmax (effect->reductionDb.load(), shown * 0.85f - 0.02f);

            if (std::abs (next - shown) > 0.03f)
            {
                shown = juce::jmax (0.0f, next);
                repaint();
            }
        }

        Effect effect;
        float shown = 0.0f;
    };

    //==============================================================================
    /** Autotune : la note chantée, puis celle où la voix est posée. */
    class NoteView  : public juce::Component,
                      public juce::SettableTooltipClient,
                      private juce::Timer
    {
    public:
        explicit NoteView (Effect e) : effect (e)
        {
            setTooltip (U ("La note que tu chantes, et l'écart corrigé"));
            startTimerHz (20);
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().reduced (6, 10).toFloat();
            theme::drawWell (g, r);

            auto inside = r.reduced (8.0f, 10.0f);
            g.setColour (shown > 0 ? theme::lcd : theme::dimText.withAlpha (0.6f));
            g.setFont (theme::label (28.0f, true));
            g.drawText (shown > 0 ? getNoteName (shown) : U ("–"), inside.removeFromTop (inside.getHeight() * 0.6f), juce::Justification::centred);

            // Le trait du milieu est la bonne note ; le point montre où est ta voix, un demi-ton de chaque côté.
            const auto y = inside.getCentreY();
            g.setColour (theme::line);
            g.fillRect (inside.getX(), y - 1.0f, inside.getWidth(), 2.0f);
            g.fillRect (inside.getCentreX() - 1.0f, y - 6.0f, 2.0f, 12.0f);

            if (shown > 0)
            {
                g.setColour (theme::solo);
                g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ inside.getCentreX() + juce::jlimit (-1.0f, 1.0f, offset) * (inside.getWidth() * 0.5f - 5.0f), y }));
            }
        }

    private:
        void timerCallback() override
        {
            const auto sung = effect->sungNote.load(), target = effect->targetNote.load();
            const auto next = target > 0.0f ? juce::roundToInt (target) : 0;

            // La dernière note reste affichée une demi-seconde, sinon l'affichage clignote entre les syllabes.
            if (next == 0 && shown > 0 && ++quiet < 10)
                return;

            const auto newOffset = next > 0 ? sung - target : 0.0f;

            if (next > 0)
                quiet = 0;

            if (next != shown || std::abs (newOffset - offset) > 0.02f)
            {
                shown = next;
                offset = newOffset;
                repaint();
            }
        }

        Effect effect;
        int shown = 0, quiet = 0;
        float offset = 0.0f;
    };

    //==============================================================================
    /** Autotune : suivre la tonalité du projet, ou garder la sienne. */
    class FollowView  : public juce::Component,
                        private juce::Timer
    {
    public:
        explicit FollowView (Effect e) : effect (e)
        {
            button.setButtonText (U ("Suivre le projet"));
            button.setClickingTogglesState (false);
            button.setWantsKeyboardFocus (false);
            button.setMouseClickGrabsKeyboardFocus (false);
            button.setTooltip (U ("Allumé : l'autotune prend la tonalité du projet, et change avec elle. Éteint : il garde celle que tu choisis à côté."));
            button.onClick = [this] { beginUndoStep (*effect); effect->setFollowingKey (! effect->isFollowingKey()); };
            addAndMakeVisible (button);

            for (auto& c : choices)
            {
                c.setWantsKeyboardFocus (false);
                c.setMouseClickGrabsKeyboardFocus (false);
                addChildComponent (c);
            }

            refresh();
            startTimerHz (5);
        }

        void refresh()
        {
            const auto time = effect->edit.getTransport().getPosition().inSeconds();
            const auto key = ProjectKey::getKeyAt (effect->edit, time);
            const bool follows = effect->isFollowingKey();
            auto state = (follows ? "1" : "0") + (key.has_value() ? key->getName() : juce::String());

            // L'analyse hésite : on propose les plus probables ici, et elles restent pour qu'on puisse les comparer à l'oreille.
            std::vector<MusicalKey> wanted;

            if (const auto analysis = ProjectKey::getAnalysis (effect->edit); follows && analysis.has_value() && analysis->status == KeyAnalysis::Status::unsure)
                if (wanted = analysis->getChoices ((int) choices.size()); key.has_value()
                     && std::none_of (wanted.begin(), wanted.end(), [&] (auto k) { return k == *key || k == key->getRelative(); }))
                    wanted.clear();         // une autre, choisie sur le piano

            for (auto k : wanted)
                state << "|" << k.getName();

            if (std::exchange (shownState, state) == state)
                return;

            isAsking = ! wanted.empty();

            for (size_t i = 0; i < choices.size(); ++i)
            {
                auto& c = choices[i];
                c.setVisible (i < wanted.size());

                if (i >= wanted.size())
                    continue;

                const auto k = wanted[i];
                c.setButtonText (k.getName());
                c.setTooltip (U ("Essayer ") + k.getName() + U (" : lance la lecture, et garde celle qui sonne juste avec le beat."));
                c.setToggleState (key.has_value() && (*key == k || key->getRelative() == k), juce::dontSendNotification);
                c.onClick = [this, k] { beginUndoStep (*effect); ProjectKey::setByHand (effect->edit, { { 0.0, k } }); refresh(); };
            }

            button.setToggleState (follows, juce::dontSendNotification);
            name = key.has_value() ? key->getName() : U ("Inconnue");
            known = key.has_value();
            lit = follows && known;
            resized();
            repaint();

            if (onChange)
                onChange();
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().reduced (4, 0);
            g.setFont (theme::label (14.0f));
            g.setColour (theme::text.darker (0.2f));
            g.drawText (isAsking ? U ("Laquelle ?") : U ("Projet"), r.removeFromTop (18), juce::Justification::centred);

            if (isAsking)
            {
                if (! known)
                {
                    g.setColour (theme::solo);
                    g.setFont (juce::FontOptions (13.0f));
                    g.drawFittedText (U ("En attendant, toutes\nles notes passent"), r.removeFromBottom (30), juce::Justification::centred, 2, 1.0f);
                }

                return;
            }

            const auto screen = r.withTrimmedTop (juce::jmax (4, r.getHeight() / 2 - 42)).removeFromTop (34);
            theme::drawWell (g, screen.toFloat());
            g.setColour (lit ? theme::lcd : theme::lcd.withMultipliedAlpha (0.45f));
            g.setFont (theme::label (17.0f, true));
            g.drawFittedText (name, screen.reduced (6, 0), juce::Justification::centred, 1, 0.8f);

            if (! known)
            {
                g.setColour (theme::dimText);
                g.setFont (juce::FontOptions (14.0f));
                g.drawFittedText (U ("Choisis-la en haut,\ndans « Tonalité »"), r.removeFromBottom (30), juce::Justification::centred, 2, 1.0f);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (4, 0).withTrimmedTop (18);
            button.setBounds (r.withTrimmedTop (juce::jmax (4, r.getHeight() / 2 - 42) + 42).removeFromTop (28));
            button.setVisible (! isAsking || known);

            if (! isAsking)
                return;

            for (auto& c : choices)
            {
                r.removeFromTop (3);
                c.setBounds (r.removeFromTop (25));
            }

            button.setBounds (r.removeFromBottom (28));
        }

        std::function<void()> onChange;

    private:
        void timerCallback() override       { refresh(); }

        Effect effect;
        juce::TextButton button;
        std::array<juce::TextButton, 3> choices;
        juce::String name, shownState;
        bool known = false, lit = false, isAsking = false;
    };

    //==============================================================================
    class PowerButton  : public juce::Button
    {
    public:
        PowerButton() : juce::Button ({})
        {
            setWantsKeyboardFocus (false);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool highlighted, bool) override
        {
            const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (18.0f, 18.0f);

            if (getToggleState())
            {
                g.setGradientFill ({ theme::accent.withAlpha (0.3f), r.getCentre(), theme::accent.withAlpha (0.0f), r.getCentre().translated (13.0f, 0.0f), true });
                g.fillEllipse (r.expanded (4.0f));
            }

            g.setColour ((getToggleState() ? theme::accent : theme::dimText).withMultipliedBrightness (highlighted ? 1.2f : 1.0f));
            juce::Path p;
            p.addCentredArc (r.getCentreX(), r.getCentreY() + 0.5f, 6.0f, 6.0f, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
            p.startNewSubPath (r.getCentreX(), r.getY() + 1.0f);
            p.lineTo (r.getCentreX(), r.getCentreY() - 0.5f);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    };
}

//==============================================================================
CrossButton::CrossButton (const juce::String& tooltip) : juce::Button (tooltip)
{
    setTooltip (tooltip);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void CrossButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    if (highlighted)
    {
        g.setColour (theme::line.brighter (0.15f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f);
    }

    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 9.0f);
    g.setColour (highlighted ? theme::text : theme::dimText);
    g.drawLine ({ r.getTopLeft(), r.getBottomRight() }, 1.8f);
    g.drawLine ({ r.getTopRight(), r.getBottomLeft() }, 1.8f);
}

//==============================================================================
/** Un effet de la chaîne : marche/arrêt, nom, place, et ses réglages. */
class EffectCard  : public juce::Component
{
public:
    EffectCard (Session& s, te::Plugin& p)
        : session (s), plugin (&p), effect (dynamic_cast<StudioEffect*> (&p)), remove (U ("Enlever cet effet (Ctrl+Z pour le remettre)"))
    {
        title.setText (plugin->getName(), juce::dontSendNotification);
        title.setFont (theme::label (16.0f, true));
        title.setMinimumHorizontalScale (0.8f);
        title.setTooltip (effect != nullptr ? effect->info.description : plugin->getName() + U (", plugin VST3 de ") + plugin->getVendor());

        power.onClick = [this] { beginUndoStep (*plugin); Session::setEffectOn (*plugin, ! Session::isEffectOn (*plugin)); };

        left.setButtonText (juce::String::charToString (0x2039));
        left.setTooltip (U ("Passer cet effet plus tôt"));
        left.onClick = [this] { session.moveEffect (*plugin, -1); };
        right.setButtonText (juce::String::charToString (0x203a));
        right.setTooltip (U ("Passer cet effet plus tard"));
        right.onClick = [this] { session.moveEffect (*plugin, 1); };
        // Enlever l'effet détruit cette carte : on attend la fin du clic.
        remove.onClick = [this] { juce::MessageManager::callAsync ([e = plugin, &s = session] { if (e->getOwnerTrack() != nullptr) s.removeEffect (*e); }); };

        for (auto b : { &left, &right })
        {
            b->setWantsKeyboardFocus (false);
            b->setMouseClickGrabsKeyboardFocus (false);
            addAndMakeVisible (b);
        }

        addAndMakeVisible (remove);
        addAndMakeVisible (power);
        addAndMakeVisible (title);

        if (effect != nullptr)
            addStudioControls();
        else
            addPluginControls();

        refresh();
    }

    te::Plugin& getPlugin() const       { return *plugin; }

    int getPreferredWidth() const
    {
        if (effect == nullptr)
            return 230;

        int width = 20 + (follow != nullptr ? 134 : 0) + (curve != nullptr ? 420 : 0) + (meter != nullptr ? 44 : 0) + (noteView != nullptr ? 118 : 0) + (note.isVisible() && note.getText().isNotEmpty() ? 150 : 0);

        for (auto p : params)
            width += p->getPreferredWidth();

        return juce::jmax (width, 190);
    }

    void refresh()
    {
        const bool on = Session::isEffectOn (*plugin);
        power.setToggleState (on, juce::dontSendNotification);
        power.setTooltip (on ? U ("Éteindre cet effet") : U ("Allumer cet effet"));
        title.setColour (juce::Label::textColourId, on ? theme::text : theme::dimText);

        for (auto p : params)
        {
            p->refresh();
            p->setActive (on);
        }

        // Le bouton « Temps » ne sert que si le rythme est libre.
        if (effect != nullptr && effect->info.type == "studioDelay")
            params[1]->setActive (on && effect->getValue (0) < 0.5f);

        // Avec toutes les notes permises, la tonalité ne change rien.
        if (follow != nullptr)
        {
            params[StudioEffect::keyParam]->setActive (on && effect->getKeyInUse (effect->edit.getTransport().getPosition().inSeconds()).has_value());
            follow->setAlpha (on ? 1.0f : 0.4f);
            follow->refresh();
        }

        if (noteView != nullptr)
            noteView->setAlpha (on ? 1.0f : 0.4f);

        if (curve != nullptr)
        {
            curve->setAlpha (on ? 1.0f : 0.4f);
            curve->repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        // Un module de rack : sa façade, son bandeau et ses vis.
        const auto r = getLocalBounds().toFloat();
        const bool on = power.getToggleState();
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (r, 4.0f);
        const auto face = r.reduced (1.0f);
        g.setGradientFill (juce::ColourGradient::vertical (theme::raised.withMultipliedBrightness (1.02f), face.getY(), theme::raised.darker (0.35f), face.getBottom()));
        g.fillRoundedRectangle (face, 3.5f);

        const auto strip = face.withHeight (30.0f);
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRoundedRectangle (strip, 3.5f);
        g.setColour (on ? theme::accent.withAlpha (0.8f) : juce::Colours::black.withAlpha (0.5f));
        g.fillRect (strip.getX() + 1.0f, strip.getBottom() - 1.5f, strip.getWidth() - 2.0f, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (face.getX() + 3.0f, face.getY(), face.getWidth() - 6.0f, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 4);
        auto top = r.removeFromTop (24);
        power.setBounds (top.removeFromLeft (24));
        remove.setBounds (top.removeFromRight (24).reduced (0, 1));
        top.removeFromRight (4);
        right.setBounds (top.removeFromRight (20).reduced (0, 1));
        top.removeFromRight (2);
        left.setBounds (top.removeFromRight (20).reduced (0, 1));
        title.setBounds (top);
        r.removeFromTop (8);
        r.removeFromBottom (3);

        if (follow != nullptr)
            follow->setBounds (r.removeFromLeft (134));

        if (curve != nullptr)
            curve->setBounds (r);

        for (auto p : params)
            p->setBounds (r.removeFromLeft (p->getPreferredWidth()));

        if (meter != nullptr)
            meter->setBounds (r.removeFromLeft (44));

        if (noteView != nullptr)
            noteView->setBounds (r.removeFromLeft (118));

        if (effect == nullptr)
            open.setBounds (r.removeFromBottom (54).reduced (6, 10));

        note.setBounds (r);
    }

private:
    void addStudioControls()
    {
        const auto& type = effect->info.type;

        if (type == "studioEq")
        {
            curve = std::make_unique<EqCurve> (effect);
            addAndMakeVisible (*curve);
        }
        else
        {
            for (int i = 0; i < (int) effect->info.params.size(); ++i)
                addAndMakeVisible (params.add (new ParamView (effect, i)));
        }

        if (type == "studioCompressor")
        {
            meter = std::make_unique<ReductionMeter> (effect);
            addAndMakeVisible (*meter);
        }

        if (type == "studioAutotune")
        {
            noteView = std::make_unique<NoteView> (effect);
            addAndMakeVisible (*noteView);
            follow = std::make_unique<FollowView> (effect);
            follow->onChange = [this] { refresh(); };
            addAndMakeVisible (*follow);
        }

        if (type == "studioDenoise")
            showNote (U ("Retarde ta voix de 31 ms quand tu t'entends en direct : éteins-le pendant que tu chantes."));
    }

    void addPluginControls()
    {
        const auto external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
        const bool loaded = external != nullptr && external->getAudioPluginInstance() != nullptr;

        open.setButtonText (U ("Ouvrir les réglages"));
        open.setWantsKeyboardFocus (false);
        open.setMouseClickGrabsKeyboardFocus (false);
        open.setEnabled (loaded);
        open.onClick = [this] { plugin->showWindowExplicitly(); };
        addAndMakeVisible (open);

        // Le projet garde les réglages d'un plugin absent : ils reviennent dès qu'il est réinstallé.
        showNote (loaded ? U ("Plugin VST3\n") + plugin->getVendor()
                         : U ("Introuvable sur ce PC. Installe ce plugin, puis relance la recherche et rouvre le projet."));
    }

    void showNote (const juce::String& text)
    {
        note.setText (text, juce::dontSendNotification);
        note.setFont (juce::FontOptions (14.0f));
        note.setColour (juce::Label::textColourId, theme::dimText);
        note.setJustificationType (juce::Justification::centredLeft);
        note.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (note);
    }

    Session& session;
    te::Plugin::Ptr plugin;
    Effect effect;                      // nullptr pour un plugin VST3
    PowerButton power;
    juce::Label title, note;
    juce::TextButton left, right, open;
    CrossButton remove;
    juce::OwnedArray<ParamView> params;
    std::unique_ptr<EqCurve> curve;
    std::unique_ptr<ReductionMeter> meter;
    std::unique_ptr<NoteView> noteView;
    std::unique_ptr<FollowView> follow;
};

//==============================================================================
EffectsPanel::EffectsPanel (Session& s) : session (s), closeButton (U ("Fermer les effets (F)"))
{
    addButton.setButtonText (U ("+  Ajouter un effet"));
    addButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    addButton.setColour (juce::TextButton::textColourOffId, theme::background);
    addButton.onClick = [this] { makeAddMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton)); };
    presetButton.setButtonText ("Presets");
    presetButton.setTooltip (U ("Appliquer, enregistrer ou importer une chaîne d'effets toute prête"));
    presetButton.onClick = [this] { makePresetMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton)); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    for (auto b : { &addButton, &presetButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    addAndMakeVisible (closeButton);

    viewport.setViewedComponent (&row, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);
}

EffectsPanel::~EffectsPanel()   { setTrack (nullptr); }

void EffectsPanel::setTrack (te::AudioTrack* newTrack)
{
    if (track.get() == newTrack)
        return;

    cancelPendingUpdate();
    trackState.removeListener (this);
    cards.clear();
    track = newTrack;
    trackState = track != nullptr ? track->state : juce::ValueTree();
    trackState.addListener (this);
    viewport.setViewPosition (0, 0);
    rebuild();
}

void EffectsPanel::rebuild()
{
    needsRebuild = false;
    cards.clear();

    if (track != nullptr)
        for (auto effect : Session::getChain (*track))
            row.addAndMakeVisible (cards.add (new EffectCard (session, *effect)));

    addButton.setEnabled (track != nullptr);
    presetButton.setEnabled (track != nullptr);
    layoutCards();
    repaint();
}

void EffectsPanel::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient::vertical (theme::panel.brighter (0.05f), 0.0f, theme::background.brighter (0.03f), (float) getHeight()));
    g.fillAll();
    g.setColour (juce::Colours::black);
    g.fillRect (0, 0, getWidth(), 1);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (0, 1, getWidth(), 1);

    auto top = getLocalBounds().removeFromTop (44).reduced (16, 0);

    if (track != nullptr)
    {
        g.setColour (track->getColour());
        g.fillRoundedRectangle (top.removeFromLeft (14).withSizeKeepingCentre (14, 14).toFloat(), 2.5f);
        top.removeFromLeft (9);
    }

    g.setColour (theme::text);
    g.setFont (theme::label (17.0f, true));
    g.drawText (track != nullptr ? U ("Effets de « ") + track->getName() + U (" »") : U ("Choisis une piste pour voir ses effets"),
                top.withTrimmedRight (330), juce::Justification::centredLeft);

    if (track != nullptr && cards.isEmpty())
    {
        g.setColour (theme::dimText);
        g.setFont (16.0f);
        g.drawText (U ("Aucun effet sur cette piste. Choisis un preset ou ajoute un effet."), viewport.getBounds(), juce::Justification::centred);
    }
}

void EffectsPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (44).reduced (12, 7);
    closeButton.setBounds (top.removeFromRight (30));
    top.removeFromRight (8);
    addButton.setBounds (top.removeFromRight (160));
    top.removeFromRight (8);
    presetButton.setBounds (top.removeFromRight (92));
    viewport.setBounds (r.reduced (12, 0).withTrimmedBottom (4));
    layoutCards();
}

void EffectsPanel::layoutCards()
{
    const auto height = juce::jmax (1, viewport.getHeight() - viewport.getScrollBarThickness() - 2);
    int x = 0;

    for (auto c : cards)
    {
        c->setBounds (x, 0, c->getPreferredWidth(), height);
        x += c->getWidth() + 8;
    }

    row.setSize (juce::jmax (1, x - 8), height);
}

//==============================================================================
void EffectsPanel::addAndShow (std::function<te::Plugin* (te::AudioTrack&)> add)
{
    if (track == nullptr)
        return;

    const auto added = add (*track);
    handleUpdateNowIfNeeded();

    // On montre l'effet ajouté, même si la chaîne est plus large que la fenêtre.
    for (auto card : cards)
        if (&card->getPlugin() == added)
            viewport.setViewPosition (juce::jmax (0, card->getRight() - viewport.getWidth()), 0);
}

juce::PopupMenu EffectsPanel::makeAddMenu()
{
    juce::PopupMenu m;
    const juce::Component::SafePointer<EffectsPanel> safe (this);

    for (auto& type : getEffectTypes())
        m.addItem (type.name + U ("  –  ") + type.description, [safe, id = type.type]
        {
            if (safe != nullptr)
                safe->addAndShow ([&] (te::AudioTrack& t) { return safe->session.addEffect (t, id); });
        });

    m.addSeparator();
    m.addSectionHeader (U ("Mes plugins VST3"));
    const auto effects = session.plugins.getEffects();

    auto addPlugin = [&] (juce::PopupMenu& menu, const juce::PluginDescription& d)
    {
        menu.addItem (d.name, [safe, d]
        {
            if (safe == nullptr)
                return;

            safe->addAndShow ([&] (te::AudioTrack& t) -> te::Plugin*
            {
                const auto plugin = safe->session.addPlugin (t, d);

                if (plugin == nullptr)
                    safe->say (U ("Impossible d'ouvrir ") + d.name, true);
                else
                    plugin->showWindowExplicitly();

                return plugin;
            });
        });
    };

    if (effects.size() <= 12)
    {
        for (auto& d : effects)
            addPlugin (m, d);
    }
    else
    {
        // Beaucoup de plugins : un sous-menu par fabricant.
        std::map<juce::String, juce::PopupMenu> makers;

        for (auto& d : effects)
            addPlugin (makers[d.manufacturerName.isNotEmpty() ? d.manufacturerName : U ("Autres")], d);

        for (auto& [maker, menu] : makers)
            m.addSubMenu (maker, menu);
    }

    if (session.plugins.isScanning())
    {
        m.addItem (U ("Recherche en cours…  Cliquer pour arrêter"), [safe] { if (safe != nullptr) safe->session.plugins.cancelScan(); });
        return m;
    }

    m.addItem (effects.isEmpty() ? U ("Chercher mes plugins VST3") : U ("Chercher de nouveaux plugins"),
               [safe] { if (safe != nullptr) safe->scanPlugins (PluginLibrary::getUsualFolders()); });

    m.addItem (U ("Chercher dans un autre dossier…"), [safe]
    {
        if (safe == nullptr)
            return;

        safe->chooser = std::make_unique<juce::FileChooser> (U ("Dossier qui contient des plugins VST3"));
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& c)
        {
            if (safe != nullptr && c.getResult().isDirectory())
                safe->scanPlugins (juce::FileSearchPath (c.getResult().getFullPathName().quoted()));
        });
    });

    if (const auto refused = session.plugins.getRefused(); ! refused.isEmpty())
        m.addItem (U ("Réessayer les plugins mis de côté (") + refused.joinIntoString (", ").substring (0, 60) + ")", [safe]
        {
            if (safe != nullptr)
            {
                safe->session.plugins.forgetRefused();
                safe->scanPlugins (PluginLibrary::getUsualFolders());
            }
        });

    return m;
}

void EffectsPanel::scanPlugins (const juce::FileSearchPath& folders)
{
    const juce::Component::SafePointer<EffectsPanel> safe (this);

    session.plugins.startScan (folders, [safe] (PluginLibrary::Result r)
    {
        if (safe == nullptr)
            return;

        safe->stopTimer();

        if (! r.refused.isEmpty())
            safe->say (r.refused.joinIntoString (", ") + (r.refused.size() > 1 ? U (" : mis de côté, ils plantent ou sont abîmés") : U (" : mis de côté, il plante ou il est abîmé")), true);
        else if (r.cancelled)
            safe->say (U ("Recherche arrêtée"));
        else if (r.numFound == 0)
            safe->say (U ("Aucun effet VST3 trouvé sur ce PC"));
        else if (r.numNew == 0)
            safe->say (U ("Aucun nouveau plugin"));
        else
            safe->say (juce::String (r.numNew) + (r.numNew > 1 ? U (" plugins ajoutés au menu « Ajouter un effet »") : U (" plugin ajouté au menu « Ajouter un effet »")));
    });

    say (U ("Recherche des plugins…"));
    startTimerHz (4);
}

void EffectsPanel::timerCallback()
{
    if (! session.plugins.isScanning())
        return;

    if (const auto name = session.plugins.getCurrentName(); name.isNotEmpty())
        say (U ("Recherche des plugins : ") + juce::String (juce::roundToInt (session.plugins.getProgress() * 100.0f)) + U (" %, ")
               + juce::File::createFileWithoutCheckingPath (name).getFileNameWithoutExtension());
}

//==============================================================================
juce::PopupMenu EffectsPanel::makePresetMenu()
{
    juce::PopupMenu m;
    const juce::Component::SafePointer<EffectsPanel> safe (this);
    const auto saved = session.presets.getSaved();

    m.addItem (U ("Bibliothèque en ligne…"), [safe] { if (safe != nullptr && safe->onShowLibrary) safe->onShowLibrary(); });
    m.addItem (U ("Partager en ligne les effets de cette piste…"), ! cards.isEmpty(), false, [safe]
    {
        if (safe != nullptr && safe->track != nullptr && safe->onPublish)
            safe->onPublish ({ safe->track->getName(), {}, Session::getTrackEffects (*safe->track), {} });
    });
    m.addSectionHeader (U ("Prêts à l'emploi"));

    for (auto& p : PresetLibrary::getFactoryPresets())
        m.addItem (p.name + U ("  –  ") + p.description, [safe, p] { if (safe != nullptr) safe->applyPreset (p); });

    m.addSectionHeader (U ("Mes presets"));

    if (saved.empty())
        m.addItem (U ("Aucun pour l'instant"), false, false, nullptr);

    for (auto& p : saved)
        m.addItem (p.name, [safe, p] { if (safe != nullptr) safe->applyPreset (p); });

    m.addSeparator();
    m.addItem (U ("Enregistrer les effets de cette piste…"), ! cards.isEmpty(), false, [safe]
    {
        if (safe != nullptr && safe->onAskName)
            safe->onAskName (U ("Nouveau preset"), U ("Nom du preset :"), safe->track != nullptr ? safe->track->getName() : juce::String(),
                             [safe] (juce::String name) { if (safe != nullptr) safe->saveAsPreset (name); });
    });

    m.addItem (U ("Importer un preset reçu…"), [safe]
    {
        if (safe == nullptr)
            return;

        safe->chooser = std::make_unique<juce::FileChooser> (U ("Importer un preset"), juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"),
                                                             juce::String ("*") + PresetLibrary::fileExtension);
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& c)
        {
            if (safe != nullptr && c.getResult().existsAsFile())
                safe->importPreset (c.getResult());
        });
    });

    if (! saved.empty())
    {
        juce::PopupMenu manage;

        for (auto& p : saved)
        {
            juce::PopupMenu one;

            one.addItem (U ("Renommer…"), [safe, p]
            {
                if (safe != nullptr && safe->onAskName)
                    safe->onAskName (U ("Renommer le preset"), U ("Nouveau nom :"), p.name, [safe, p] (juce::String name)
                    {
                        if (safe != nullptr)
                            if (auto r = safe->session.presets.rename (p, name); r.failed())
                                safe->say (r.getErrorMessage(), true);
                    });
            });

            one.addItem (U ("Envoyer à quelqu'un"), [safe, p]
            {
                p.file.revealToUser();

                if (safe != nullptr)
                    safe->say (U ("Envoie ce fichier : il s'ouvre avec « Importer un preset reçu »"));
            });

            one.addItem (U ("Mettre à la corbeille"), [safe, p]
            {
                const bool done = p.file.moveToTrash();

                if (safe != nullptr)
                    safe->say (done ? U ("Preset mis à la corbeille : ") + p.name : U ("Impossible de supprimer ce preset"), ! done);
            });

            manage.addSubMenu (p.name, one);
        }

        m.addSubMenu (U ("Gérer mes presets"), manage);
    }

    return m;
}

void EffectsPanel::applyPreset (const Preset& preset)
{
    if (track == nullptr)
        return;

    const auto missing = session.applyPreset (*track, preset.effects);
    viewport.setViewPosition (0, 0);

    // Ce que l'autotune du preset va faire de la tonalité, pour ne pas chanter faux sans le savoir.
    juce::String about = U (" » appliqué (Ctrl+Z pour revenir)");

    for (auto e : Session::getEffects (*track))
        if (e->canFollowKey())
        {
            const auto project = ProjectKey::getKeyAt (*session.edit, session.edit->getTransport().getPosition().inSeconds());
            const auto used = e->getKeyInUse (session.edit->getTransport().getPosition().inSeconds());

            if (e->isFollowingKey() && project.has_value())
                about = U (" » appliqué. L'autotune suit ton projet : ") + project->getName() + ".";
            else if (! used.has_value())
                about = e->isFollowingKey() ? U (" » appliqué. Choisis la tonalité du morceau, en haut.") : U (" » appliqué. Choisis la gamme de ton beat dans Autotune.");
            else if (project.has_value() && *used != *project && *used != project->getRelative())
                about = U (" » appliqué. Son autotune est en ") + used->getName() + U (", ton projet en ") + project->getName() + U (" : allume « Suivre le projet ».");
        }

    if (missing.isEmpty())
        say (U ("Preset « ") + preset.name + about);
    else
        say (U ("Il manque sur ce PC : ") + missing.joinIntoString (", "), true);
}

void EffectsPanel::saveAsPreset (const juce::String& name)
{
    if (track == nullptr || cards.isEmpty())
        return;

    auto finish = [safe = juce::Component::SafePointer<EffectsPanel> (this), effects = Session::getTrackEffects (*track), name]
    {
        if (safe == nullptr)
            return;

        if (auto r = safe->session.presets.save (name, effects); r.failed())
            safe->say (r.getErrorMessage(), true);
        else
            safe->say (U ("Preset enregistré : ") + name.trim());
    };

    if (! session.presets.exists (name))
        return finish();

    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Preset déjà utilisé"),
                                                                                 U ("Remplacer le preset « ") + name.trim() + U (" » ?"),
                                                                                 U ("Remplacer"), U ("Annuler"), this),
                                  [finish] (int button) { if (button == 1) finish(); });
}

void EffectsPanel::importPreset (const juce::File& file)
{
    Preset preset;

    if (auto r = session.presets.importFile (file, preset); r.failed())
        return say (r.getErrorMessage(), true);

    applyPreset (preset);
}

bool EffectsPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return track != nullptr && files.size() == 1 && files[0].endsWithIgnoreCase (PresetLibrary::fileExtension);
}

void EffectsPanel::filesDropped (const juce::StringArray& files, int, int)
{
    setDropping (false);
    importPreset (juce::File (files[0]));
}

void EffectsPanel::setDropping (bool d)
{
    dropping = d;
    repaint();
}

void EffectsPanel::paintOverChildren (juce::Graphics& g)
{
    if (dropping)
    {
        g.setColour (theme::accent);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (3.0f), 4.0f, 2.0f);
    }
}

//==============================================================================
void EffectsPanel::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&)
{
    if (v == trackState || v.hasType (te::IDs::PLUGIN))
        triggerAsyncUpdate();
}

void EffectsPanel::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (child.hasType (te::IDs::PLUGIN))
    {
        needsRebuild = true;
        triggerAsyncUpdate();
    }
}

void EffectsPanel::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)     { valueTreeChildAdded (parent, child); }

void EffectsPanel::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
{
    if (parent == trackState)
    {
        needsRebuild = true;
        triggerAsyncUpdate();
    }
}

void EffectsPanel::handleAsyncUpdate()
{
    if (needsRebuild)
        return rebuild();

    for (auto c : cards)
        c->refresh();

    repaint();
}
