// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-rythme <dossier>
#include "TestTools.h"

using namespace test;

namespace
{
    /** Un beat simple : grosse caisse, caisse claire, charley et basse. offset : le silence avant le premier temps. */
    juce::AudioBuffer<float> makeBeat (double bpm, double seconds, double offset = 0.0)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        juce::Random random (42);
        const auto beat = 60.0 / bpm;

        const auto add = [&] (double at, double length, auto wave)
        {
            const auto start = (int) (at * rate);

            for (int i = 0; i < (int) (length * rate) && start + i < b.getNumSamples(); ++i)
                b.addSample (0, start + i, (float) wave (i / rate));
        };

        for (int n = 0; offset + n * beat < seconds; ++n)
        {
            const auto t = offset + n * beat;

            if (n % 4 == 0 || n % 8 == 5)
                add (t, 0.25, [] (double x) { return 0.8 * std::exp (-x * 14.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 * x + 6.0 * (1.0 - std::exp (-x * 30.0)))); });

            if (n % 4 == 2)
                add (t, 0.2, [&] (double x) { return 0.45 * std::exp (-x * 22.0) * (random.nextDouble() * 2.0 - 1.0); });

            for (int half = 0; half < 2; ++half)
                add (t + half * beat / 2.0, 0.04, [&] (double x) { return 0.15 * std::exp (-x * 90.0) * (random.nextDouble() * 2.0 - 1.0); });

            add (t, beat * 0.9, [n] (double x) { return 0.2 * std::sin (juce::MathConstants<double>::twoPi * (n % 8 < 4 ? 55.0 : 65.4) * x) * juce::jmin (1.0, x * 200.0); });
        }

        return b;
    }

    juce::String text (double v)    { return juce::String (v, 3); }
}

int runTempoTest (const juce::File& folder)
{
    using Status = TempoAnalysis::Status;
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    report.log ("-- Trouver le BPM");
    int right = 0;
    juce::StringArray details;

    for (auto bpm : { 74.0, 92.5, 100.0, 128.0, 142.0, 160.0 })
    {
        const auto file = folder.getChildFile ("beat" + juce::String (bpm, 1) + ".wav");
        writeWav (file, makeBeat (bpm, 30.0, 0.2));
        const auto a = TempoFinder::analyse (file);
        right += a.isUsable() && std::abs (a.bpm - bpm) < 0.15 ? 1 : 0;
        details.add (juce::String (bpm, 1) + " -> " + ProjectTempo::describe (a.bpm) + (a.status == Status::sure ? "" : " ?") + " (temps a " + juce::String (a.firstBeat, 3) + ")");
    }

    report.check (right == 6, "six beats simples", details.joinIntoString (", "));

    TempoAnalysis heard;
    heard.status = Status::likely;
    heard.bpm = 71.0;
    report.check (ProjectTempo::combine (heard, 142.0).bpm == 142.0 && ProjectTempo::combine (heard, 142.0).status == Status::sure, "le nom du fichier tranche entre 71 et 142");
    report.check (ProjectTempo::combine ({}, 95.0).bpm == 95.0 && ProjectTempo::combine ({}, 95.0).status == Status::likely, "le nom seul : a verifier");
    heard.status = Status::sure;
    heard.bpm = 128.0;
    report.check (ProjectTempo::combine (heard, 90.0).bpm == 128.0 && ProjectTempo::combine (heard, {}).bpm == 128.0, "un nom trompeur ne l'emporte pas sur une ecoute sure");
    report.check (TempoFinder::fromFileName (U ("Dark trap 142 BPM Am")) == 142.0 && ! TempoFinder::fromFileName (U ("Mon beat 2026 (1)")).has_value() && ProjectTempo::describe (92.5) == "92,5" && ProjectTempo::describe (100.0) == "100", "noms de fichiers");

    SimulatedStudio studio (folder);
    MainComponent main (studio.engine);
    main.setBounds (0, 0, 1240, 760);
    auto& session = main.getSession();
    session.createProject (folder, "Rythme");
    pump (300);

    const auto import = [&] (const juce::String& name, te::AudioTrack* track, double start = 0.0) -> te::Clip::Ptr
    {
        const auto count = [&] { int n = 0; for (auto t : session.getTracks()) n += t->getClips().size(); return n; };
        const auto before = count();
        main.importFiles ({ folder.getChildFile (name) }, track, te::TimePosition::fromSeconds (start));

        for (int i = 0; i < 1000 && count() == before; ++i)
            pump (10);

        pump (100);
        return track->getClips().getLast();
    };

    /** L'écart entre un temps du beat et le battement de métronome le plus proche. */
    const auto gapAt = [&] (double time)
    {
        return session.getMetronome().getNearestBeat (time) - time;
    };

    //==========================================================================
    report.log ("-- A l'import");
    report.check (session.getBpm() == 120.0 && ! session.hasUnsavedChanges(), "projet neuf : 120, et rien de modifie");
    auto beat = session.getTracks()[0], voice = session.getTracks()[1];
    auto clip = import ("beat142.0.wav", beat);
    report.check (std::abs (session.getBpm() - 142.0) < 0.15, "le BPM du projet devient celui du beat", text (session.getBpm()));

    for (auto n : { 3, 40, 60 })
        report.check (std::abs (gapAt (0.2 + n * 60.0 / 142.0)) < 0.015, "le metronome tombe avec le beat", "temps " + juce::String (n) + ", ecart " + text (gapAt (0.2 + n * 60.0 / 142.0)) + " s");

    session.setClipPosition (*clip, { { te::TimePosition::fromSeconds (1.1), clip->getPosition().getLength() }, {} });
    pump (100);
    report.check (std::abs (gapAt (1.3 + 20 * 60.0 / 142.0)) < 0.015, "et le suit quand on deplace le clip", text (gapAt (1.3 + 20 * 60.0 / 142.0)));
    session.undo();
    pump (100);
    report.check (std::abs (gapAt (0.2 + 20 * 60.0 / 142.0)) < 0.015 && std::abs (session.getBpm() - 142.0) < 0.15, "Ctrl+Z le remet");

    //==========================================================================
    // Ce que la personne lit en haut de la fenêtre, sans avoir rien touché.
    TempoDisplay* display = nullptr;

    for (auto c : main.getChildren())
        if (auto d = dynamic_cast<TempoDisplay*> (c))
            display = d;

    const auto isShown = [&] { pump (120); return display != nullptr && display->getShown().bpm == ProjectTempo::describe (session.getBpm()); };
    report.check (isShown() && display->getShown().bpm != "120", "le BPM trouve s'affiche tout de suite en haut", display != nullptr ? display->getShown().bpm : juce::String ("absent"));

    report.log ("-- Corriger a la main");
    auto second = import ("beat100.0.wav", voice, 10.0);
    report.check (std::abs (session.getBpm() - 142.0) < 0.15, "un second son aussi long ne change rien", text (session.getBpm()));
    const auto place = second->getPosition().getStart().inSeconds();
    session.setBpm (71.0);
    report.check (session.getBpm() == 71.0 && second->getPosition().getStart().inSeconds() == place && std::abs (second->getPosition().getLength().inSeconds() - 30.0) < 0.001, "changer le BPM ne deplace pas les sons",
                  text (second->getPosition().getStart().inSeconds()) + " s");
    session.undo();
    pump (100);
    report.check (std::abs (session.getBpm() - 142.0) < 0.15 && second->getPosition().getStart().inSeconds() == place, "Ctrl+Z", text (session.getBpm()));
    session.redo();
    pump (100);
    report.check (session.getBpm() == 71.0, "retablir");

    session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (8.0));
    session.togglePlay();
    studio.run (0.5);
    pump (300);     // le moteur ne met plus la position à jour pendant 200 ms après un déplacement
    const auto before = session.edit->getTransport().getPosition().inSeconds();
    session.setBpm (140.0);
    studio.run (0.3);
    pump (300);
    const auto after = session.edit->getTransport().getPosition().inSeconds();
    report.check (session.isPlaying() && session.getBpm() == 140.0 && after - before > 0.1 && after - before < 0.6, "pendant la lecture, la musique continue au meme endroit", text (before) + " puis " + text (after));
    session.togglePlay();
    pump (50);

    session.save();
    clip = nullptr;
    second = nullptr;
    session.openProject (session.getProjectFile());
    pump (1200);
    report.check (session.getBpm() == 140.0 && ProjectTempo::getManual (*session.edit).has_value() && ! session.hasUnsavedChanges(), "garde a la reouverture, sans rien modifier", text (session.getBpm()));
    beat = session.getTracks()[0];
    voice = session.getTracks()[1];

    //==========================================================================
    report.log ("-- La bulle");
    {
        TempoView view (session);
        view.setVisible (true);
        juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds(), true, 1.5f), *folder.getChildFile ("bulle.png").createOutputStream());
        view.halfButton.onClick();
        report.check (session.getBpm() == 70.0, "diviser par deux");
        view.doubleButton.onClick();
        report.check (session.getBpm() == 140.0, "multiplier par deux");
        view.number.setText ("92,5", juce::sendNotificationSync);
        report.check (session.getBpm() == 92.5, "ecrire avec une virgule");
        view.number.setText ("abc", juce::sendNotificationSync);
        view.number.setText ("5000", juce::sendNotificationSync);
        report.check (session.getBpm() == 92.5 && view.number.getText() == "92,5", "n'importe quoi est refuse", view.number.getText());

        const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;

        for (auto t : { 0.0, 0.51, 0.99, 1.5, 2.01, 2.49 })
            view.tap (now - 2.49 + t);

        report.check (session.getBpm() == 92.5, "pendant qu'on tape, rien ne change encore");
        pump (2000);
        report.check (session.getBpm() == 120.0, "taper le rythme", text (session.getBpm()));
        report.check (view.backButton.isVisible(), "on peut revenir au BPM trouve");
        view.backButton.onClick();
        report.check (std::abs (session.getBpm() - 142.0) < 0.15, "et ca marche", text (session.getBpm()));
        juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds(), true, 1.5f), *folder.getChildFile ("bulle-sur.png").createOutputStream());
    }

    //==========================================================================
    report.log ("-- Le beat change, anciens projets");
    session.edit->getUndoManager().beginNewTransaction();
    beat->getClips().getFirst()->removeFromParent();
    pump (150);
    report.check (std::abs (session.getBpm() - 100.0) < 0.15, "beat enleve : l'autre son donne le BPM", text (session.getBpm()));
    session.undo();
    pump (150);
    report.check (std::abs (session.getBpm() - 142.0) < 0.15, "Ctrl+Z : le beat revient avec son BPM", text (session.getBpm()));

    for (auto t : { beat, voice })
        while (! t->getClips().isEmpty())
            t->getClips().getFirst()->removeFromParent();

    pump (150);
    report.check (std::abs (session.getBpm() - 142.0) < 0.15, "plus aucun son : le BPM reste, les echos ne changent pas tout seuls", text (session.getBpm()));

    // Un projet fait avec une ancienne version : pas de branche rythme.
    import ("beat128.0.wav", beat);
    session.edit->state.removeChild (session.edit->state.getChildWithName (ProjectTempo::type), nullptr);
    auto& tempos = session.edit->tempoSequence;

    tempos.getTempo (0)->state.setProperty (te::IDs::bpm, 90.0, nullptr);
    session.save();
    session.openProject (session.getProjectFile());
    pump (2500);
    report.check (session.getBpm() == 90.0 && ! ProjectTempo::getFound (*session.edit).has_value(), "un ancien projet garde son BPM");
    session.findTempo();

    for (int i = 0; i < 500 && session.isFindingTempo(); ++i)
        pump (10);

    pump (50);
    report.check (std::abs (session.getBpm() - 128.0) < 0.15, "chercher sur demande", text (session.getBpm()));
    session.setBpm (90.0);
    session.undo();
    pump (100);
    report.check (std::abs (session.getBpm() - 128.0) < 0.15 && isShown(), "puis corriger et annuler, l'affichage suit");

    // Le métronome lui-même, écouté.
    session.getTracks()[0]->setMute (true);
    session.setBpm (90.0);
    session.setMetronome (true);
    session.returnToStart();
    session.togglePlay();
    std::vector<int> clicks;
    int position = 0;

    for (int n = 0; n < (int) (4.0 * rate / blockSize); ++n)
    {
        juce::MidiBuffer midi;
        studio.loop.clear();
        studio.audio.processBlock (studio.loop, midi);

        for (int i = 0; i < blockSize; ++i, ++position)
            if (std::abs (studio.loop.getSample (0, i)) > 0.05f && (clicks.empty() || position - clicks.back() > (int) (0.2 * rate)))
                clicks.push_back (position);

        pump (1);
    }

    session.togglePlay();
    studio.loop.clear();
    const auto step = clicks.size() > 3 ? (clicks.back() - clicks[1]) / rate / (double) (clicks.size() - 2) : 0.0;
    report.check (std::abs (step - 60.0 / 90.0) < 0.01, "on entend le metronome a la bonne vitesse", juce::String (clicks.size()) + " coups, un toutes les " + text (step) + " s");
    session.setMetronome (false);
    pump (100);

    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
