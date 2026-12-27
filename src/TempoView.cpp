// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "TempoView.h"

TempoStatus TempoStatus::get (const Session& session)
{
    if (session.edit == nullptr)
        return { U ("–"), {}, {}, theme::dimText };

    const auto& edit = *session.edit;
    const auto bpm = ProjectTempo::describe (session.getBpm());
    const auto found = ProjectTempo::getFound (edit);

    if (session.isFindingTempo())
        return { bpm, U ("Écoute…"), U ("Posavoix écoute le beat pour trouver sa vitesse."), theme::accent };

    if (ProjectTempo::getManual (edit).has_value())
        return { bpm, U ("Choisi par toi"), found.has_value() && std::abs (found->analysis.bpm - session.getBpm()) > 0.05
                                               ? U ("Ton choix passe avant l'écoute. Dans le beat, Posavoix entend ") + ProjectTempo::describe (found->analysis.bpm) + " BPM."
                                               : U ("Le métronome, le décompte et les échos suivent cette vitesse."), theme::accent };

    if (found.has_value() && found->analysis.status == TempoAnalysis::Status::sure)
        return { bpm, U ("Sûr"), U ("Trouvé dans ton beat. Le métronome, le décompte et les échos suivent cette vitesse."), theme::good };

    if (found.has_value())
        return { bpm, U ("À vérifier"), U ("Allume le métronome et écoute : il doit tomber avec le beat. S'il va deux fois trop vite ou trop lentement, essaie ÷ 2 ou × 2."), theme::solo };

    return { bpm, U ("Pas encore cherché"), U ("Importe ton beat : Posavoix trouvera sa vitesse. Tu peux aussi l'écrire, ou taper le rythme."), theme::dimText };
}

//==============================================================================
TempoDisplay::TempoDisplay() : juce::Button ("BPM")
{
    setTitle ("BPM");
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void TempoDisplay::show (const TempoStatus& s)
{
    if (s == shown)
        return;

    shown = s;
    setTooltip (U ("Vitesse du projet : ") + shown.bpm + " BPM" + (shown.certainty.isNotEmpty() ? " (" + shown.certainty + ")" : juce::String()) + U (". Clique pour vérifier ou changer."));
    repaint();
}

void TempoDisplay::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds();

    if ((highlighted && isEnabled()) || getToggleState())
    {
        g.setColour (theme::accent.withAlpha (0.13f));
        g.fillRoundedRectangle (r.toFloat(), 3.0f);
    }

    r = r.withTrimmedLeft (5);
    const auto caption = r.removeFromTop (16).withTrimmedTop (3);
    g.setFont (theme::label (10.5f, true).withExtraKerningFactor (0.06f));
    g.setColour (theme::dimText);
    g.drawText ("BPM", caption, juce::Justification::centredLeft);
    theme::drawLed (g, { (float) caption.getX() + 32.0f, (float) caption.getCentreY() }, 3.0f, shown.colour, shown.colour != theme::dimText);

    g.setFont (theme::label (21.0f, true));
    g.setColour (theme::lcd);
    g.drawFittedText (shown.bpm, r.withTrimmedBottom (2), juce::Justification::centredLeft, 1, 0.6f);
}

//==============================================================================
TempoView::TempoView (Session& s) : session (s)
{
    setWantsKeyboardFocus (true);
    setTitle (U ("BPM du projet"));

    number.setEditable (true, true, false);
    number.setFont (theme::label (34.0f, true));
    number.setColour (juce::Label::textColourId, theme::lcd);
    number.setBorderSize ({});
    number.setTooltip (U ("Clique pour écrire le BPM"));
    number.onTextChange = [this]
    {
        if (const auto value = number.getText().replaceCharacter (',', '.').getDoubleValue(); value > 0.0)
            choose (value);

        lastState.clear();
        refresh();
    };

    halfButton.setButtonText (U ("÷ 2"));
    halfButton.setTooltip (U ("Deux fois plus lent"));
    halfButton.onClick = [this] { choose (session.getBpm() / 2.0); };
    doubleButton.setButtonText (U ("× 2"));
    doubleButton.setTooltip (U ("Deux fois plus rapide"));
    doubleButton.onClick = [this] { choose (session.getBpm() * 2.0); };
    tapButton.setTooltip (U ("Clique ici en rythme avec ta musique, au moins quatre fois"));
    tapButton.setTriggeredOnMouseDown (true);
    tapButton.onClick = [this] { tap (juce::Time::getMillisecondCounterHiRes() * 0.001); };
    searchButton.setTooltip (U ("Écouter le plus long son importé. Le résultat remplace le BPM du projet."));
    searchButton.onClick = [this] { search(); };
    backButton.setButtonText (U ("Revenir au BPM trouvé"));
    backButton.setTooltip (U ("Oublier ton choix et reprendre ce que Posavoix a entendu"));
    backButton.onClick = [this] { session.setBpm ({}); refresh(); };

    addAndMakeVisible (number);
    addAndMakeVisible (explanation);

    for (auto b : { &halfButton, &doubleButton, &tapButton, &searchButton, &backButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    refresh();
    startTimerHz (10);
}

TempoView::~TempoView()     { finishTapping(); }

void TempoView::choose (double bpm)
{
    if (bpm < ProjectTempo::slowest - 0.001 || bpm > ProjectTempo::fastest + 0.001)
        return;

    session.setBpm (bpm);
    refresh();
}

void TempoView::tap (double now)
{
    // Après une pause, on recommence à compter.
    if (! taps.empty() && now - taps.back() > 2.2)
        taps.clear();

    taps.push_back (now);
    refresh();
}

/** Le BPM des coups donnés : la pente de la droite qui passe au plus près, moins sensible à un coup de travers qu'une simple moyenne. */
static std::optional<double> getTappedBpm (const std::vector<double>& taps)
{
    const auto n = (double) taps.size();

    if (taps.size() < 4)
        return {};

    double sumT = 0.0, sumIT = 0.0;

    for (size_t i = 0; i < taps.size(); ++i)
    {
        sumT += taps[i];
        sumIT += (double) i * taps[i];
    }

    const auto beat = (12.0 * sumIT - 6.0 * (n - 1.0) * sumT) / (n * (n * n - 1.0));
    return beat > 0.19 && beat < 2.1 ? std::optional (std::round (60.0 / beat)) : std::nullopt;
}

void TempoView::finishTapping()
{
    const auto bpm = getTappedBpm (taps);
    taps.clear();

    if (bpm.has_value() && session.edit != nullptr)
        session.setBpm (*bpm);
}

void TempoView::search()
{
    session.findTempo();
    refresh();
}

void TempoView::timerCallback()
{
    if (! taps.empty() && juce::Time::getMillisecondCounterHiRes() * 0.001 - taps.back() > 1.6)
        finishTapping();

    refresh();
}

bool TempoView::keyPressed (const juce::KeyPress& key)      { return onKey && onKey (key); }

void TempoView::refresh()
{
    if (session.edit == nullptr)
        return;

    status = TempoStatus::get (session);
    const auto tapped = getTappedBpm (taps);
    const auto found = ProjectTempo::getFound (*session.edit);
    const bool manual = ProjectTempo::getManual (*session.edit).has_value(), busy = session.isFindingTempo(), canChange = ! session.isRecording() && ! session.isExporting();
    const auto state = status.bpm + status.certainty + status.explanation + "|" + juce::String (taps.size()) + "|" + juce::String ((int) manual) + juce::String ((int) busy) + juce::String ((int) canChange)
                         + juce::String ((int) found.has_value()) + "|" + juce::String ((int) session.canFindTempo());

    if (std::exchange (lastState, state) == state)
        return;

    if (! number.isBeingEdited())
        number.setText (tapped.has_value() ? ProjectTempo::describe (*tapped) : status.bpm, juce::dontSendNotification);

    explanation.setText (! canChange    ? U ("Le BPM ne peut pas changer pendant une prise : ta voix ne serait plus en face du beat.")
                         : ! taps.empty() ? (tapped.has_value() ? U ("Continue en rythme, puis arrête-toi : ce BPM sera choisi.") : U ("Continue de cliquer en rythme : ") + juce::String (4 - (int) taps.size()) + U (" fois encore."))
                                          : status.explanation, 15.5f, false, theme::text.darker (0.15f));

    tapButton.setButtonText (taps.empty() ? U ("Taper le rythme") : U ("Tape ! ") + juce::String (taps.size()));
    searchButton.setButtonText (busy ? U ("Écoute…") : found.has_value() ? U ("Chercher à nouveau") : U ("Chercher dans le beat"));
    number.setEnabled (canChange);
    halfButton.setEnabled (canChange && session.getBpm() / 2.0 >= ProjectTempo::slowest);
    doubleButton.setEnabled (canChange && session.getBpm() * 2.0 <= ProjectTempo::fastest);
    tapButton.setEnabled (canChange);
    searchButton.setEnabled (canChange && ! busy && session.canFindTempo());
    backButton.setVisible (manual && found.has_value());
    backButton.setEnabled (canChange);
    layOut();
    repaint();
}

void TempoView::layOut()
{
    auto r = juce::Rectangle<int> (preferredWidth, 1000).reduced (4, 2);
    screen = r.removeFromTop (74);
    number.setBounds (screen.reduced (14, 7).withTrimmedTop (16).withWidth (120));
    r.removeFromTop (8);
    explanation.setBounds (r.removeFromTop (explanation.getHeightFor (r.getWidth() - 4)).reduced (2, 0));
    r.removeFromTop (10);
    auto row = r.removeFromTop (30);
    halfButton.setBounds (row.removeFromLeft (56));
    row.removeFromLeft (6);
    doubleButton.setBounds (row.removeFromLeft (56));
    row.removeFromLeft (6);
    tapButton.setBounds (row);
    r.removeFromTop (8);
    searchButton.setBounds (r.removeFromTop (30));

    if (backButton.isVisible())
    {
        r.removeFromTop (8);
        backButton.setBounds (r.removeFromTop (30));
    }

    setSize (preferredWidth, r.getY() + 2);
}

void TempoView::paint (juce::Graphics& g)
{
    theme::drawWell (g, screen.toFloat());
    auto top = screen.reduced (14, 7).removeFromTop (16);
    g.setFont (theme::label (11.0f, true).withExtraKerningFactor (0.06f));
    g.setColour (theme::dimText);
    g.drawText (U ("BPM : BATTEMENTS PAR MINUTE"), top, juce::Justification::centredLeft);
    auto side = screen.reduced (14, 7).withTrimmedTop (16).withTrimmedLeft (130);
    g.setFont (theme::label (15.0f, true));
    const auto width = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), status.certainty);
    g.setColour (status.colour);
    g.drawText (status.certainty, side, juce::Justification::centredRight);
    theme::drawLed (g, { (float) (side.getRight() - width) - 10.0f, (float) side.getCentreY() }, 3.5f, status.colour, status.colour != theme::dimText);
}
