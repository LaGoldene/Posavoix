// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest <dossier>
//                    Posavoix.exe --selftest-ui <dossier>   (interface, avec images)
// Il utilise une carte son simulée (aucun son, aucun micro réel) et n'écrit que dans <dossier>.
#include "TestTools.h"

using namespace test;

//==============================================================================
int runSelfTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    {
        SimulatedStudio studio (folder);
        auto& engine = studio.engine;
        auto runAudio = [&] (double seconds) { studio.run (seconds); };

        Session session (engine);
        const auto projects = folder.getChildFile ("Projets");
        projects.createDirectory();

        //======================================================================
        report.log ("-- Projet et pistes");
        report.check (session.createProject (projects, "Test").wasOk(), "creation d'un projet");
        report.check (session.getTracks().size() == 2, "deux pistes au depart");
        report.check (session.createProject (projects, "Test").failed(), "refus d'ecraser un projet existant");

        auto beat = session.getTracks()[0];
        auto voice = session.getTracks()[1];
        session.setTrackName (*voice, U ("Voix été ♥"));
        session.setTrackColour (*voice, juce::Colour (0xff123456));
        session.setTrackName (*beat, "   ");
        report.check (beat->getName() == "Beat", "un nom vide est ignore");

        //======================================================================
        report.log ("-- Import");
        const auto clicksFile = folder.getChildFile ("clacs.wav");
        writeWav (clicksFile, makeClicks (6));

        juce::File copied;
        report.check (Session::copyAudioIntoFolder (clicksFile, session.getAudioFolder(), copied).wasOk()
                        && copied.isAChildOf (session.getAudioFolder()), "le son est copie dans le projet");
        auto clip = session.insertClip (*beat, copied, "clacs", {});
        report.check (clip != nullptr && std::abs (session.edit->getLength().inSeconds() - 6.0) < 0.01, "clip pose, bonne duree",
                      juce::String (session.edit->getLength().inSeconds(), 3) + " s");
        clip = nullptr;     // un clip ne doit jamais survivre à son projet

        const auto broken = folder.getChildFile ("casse.mp3");
        broken.replaceWithText ("ceci n'est pas un mp3");
        juce::File ignored;
        report.check (Session::copyAudioIntoFolder (broken, session.getAudioFolder(), ignored).failed(), "un fichier abime est refuse");

        if (const auto ogg = juce::File::getCurrentWorkingDirectory().getChildFile (".deps/tracktion_engine/examples/DemoRunner/resources/edm_song.ogg");
            ogg.existsAsFile())
        {
            juce::File converted;
            const auto ok = Session::copyAudioIntoFolder (ogg, session.getAudioFolder(), converted).wasOk();
            report.check (ok && converted.hasFileExtension ("wav") && load (converted).getMagnitude (0, 44100) > 0.0f, "conversion OGG vers WAV");
        }

        //======================================================================
        report.log ("-- Enregistrement");
        // Le renvoi ajoute un bloc de retard inconnu de la carte son : il sert a tester la correction manuelle.
        session.setLatencyOffsetMs (1000.0 * blockSize / rate);
        session.refreshInputs();
        pump (100);
        report.check (session.getSelectedInput() != nullptr, "micro simule detecte");
        report.check (session.toggleRecord().failed(), "refus d'enregistrer sans piste armee");

        session.setArmed (*beat, true);
        session.setArmed (*voice, true);
        report.check (session.isArmed (*voice) && ! session.isArmed (*beat), "une seule piste armee a la fois");

        runAudio (0.3);
        session.returnToStart();
        report.check (session.toggleRecord().wasOk() && session.isRecording(), "l'enregistrement demarre");
        runAudio (4.6);
        report.check (session.toggleRecord().wasOk() && ! session.isRecording(), "l'enregistrement s'arrete et le projet est sauve");
        pump (200);

        auto take = dynamic_cast<te::WaveAudioClip*> (voice->getClips().getFirst());
        report.check (take != nullptr, "la prise apparait sur la piste");

        if (take != nullptr)
        {
            const auto takeFile = take->getAudioFile().getFile();
            report.check (takeFile.isAChildOf (session.getAudioFolder()), "la prise est rangee dans le projet", takeFile.getFileName());
            report.check (take->getName().contains ("prise 1"), "la prise a un nom en francais", take->getName());

            const auto recorded = load (takeFile);
            const auto start = take->getPosition().getStart().inSeconds() - take->getPosition().getOffset().inSeconds();
            const auto first = findFirstAbove (recorded, 0.2f);
            const auto errorMs = (start + first / rate - 1.0) * 1000.0;
            report.check (first >= 0 && std::abs (errorMs) < 1.0, "voix alignee sur le beat", "ecart " + juce::String (errorMs, 3) + " ms");

            const auto third = findFirstAbove (recorded, 0.2f, first + (int) rate + 20000);
            report.check (std::abs ((third - first) - 2 * (int) rate) <= 2, "aucune coupure pendant la prise",
                          juce::String (third - first) + " echantillons");
        }

        // Refaire le début : la nouvelle prise remplace l'ancienne à cet endroit, sans superposer les deux voix.
        const auto firstLength = voice->getClips().getFirst()->getPosition().getLength().inSeconds();
        session.returnToStart();
        runAudio (0.1);
        session.toggleRecord();
        runAudio (2.0);
        session.toggleRecord();
        pump (200);

        const auto& takes = voice->getClips();
        report.check (takes.size() == 2 && ! takes[0]->getEditTimeRange().overlaps (takes[1]->getEditTimeRange()),
                      "une nouvelle prise remplace l'ancienne", juce::String (takes.size()) + " clips");
        session.undo();
        pump (100);
        report.check (takes.size() == 1 && std::abs (takes.getFirst()->getPosition().getLength().inSeconds() - firstLength) < 0.001,
                      "Ctrl+Z rend l'ancienne prise");

        //======================================================================
        report.log ("-- Export");
        const auto both = folder.getChildFile ("mix.wav"), muted = folder.getChildFile ("muet.wav");
        const auto exported = exportAndWait (session, both);
        const auto mix = load (both);
        report.check (exported.wasOk() && mix.getNumChannels() == 2, "export WAV stereo", exported.getErrorMessage());
        report.check (std::abs (mix.getNumSamples() - 6 * (int) rate) < 100, "duree de l'export", juce::String (mix.getNumSamples() / rate, 3) + " s");
        report.check (mix.getNumSamples() > 0 && std::abs (findFirstAbove (mix, 0.2f) - (int) rate) < 45, "le son est au bon endroit dans l'export");

        beat->setMute (true);
        voice->setMute (true);
        exportAndWait (session, muted);
        const auto silent = load (muted);
        report.check (silent.getNumSamples() == 0 || silent.getMagnitude (0, silent.getNumSamples()) < 0.0001f, "les pistes muettes ne sont pas exportees");
        beat->setMute (false);
        voice->setMute (false);

        session.setMetronome (true);
        beat->setMute (true);
        voice->setMute (true);
        exportAndWait (session, muted);
        const auto noClick = load (muted);
        report.check (noClick.getNumSamples() == 0 || noClick.getMagnitude (0, noClick.getNumSamples()) < 0.0001f, "le metronome n'est pas exporte");
        session.setMetronome (false);
        beat->setMute (false);
        voice->setMute (false);

        //======================================================================
        report.log ("-- Annuler");
        session.edit->getUndoManager().beginNewTransaction();
        session.deleteTrack (*session.getTracks()[1]);
        const auto afterDelete = session.getTracks().size();
        session.undo();
        report.check (afterDelete == 1 && session.getTracks().size() == 2 && session.getTracks()[1]->getClips().size() == 1,
                      "suppression d'une piste puis annulation");

        //======================================================================
        report.log ("-- Sauvegarde, deplacement, reouverture");
        report.check (session.save().wasOk() && ! session.hasUnsavedChanges(), "sauvegarde");
        const auto original = session.getProjectFile();
        session.close();

        const auto moved = projects.getChildFile ("Deplace");
        // Le moteur lit les sons en arrière-plan et peut en garder un ouvert encore 2 à 4 secondes.
        const auto closedAt = juce::Time::getMillisecondCounterHiRes();
        bool folderMoved = original.getParentDirectory().moveFileTo (moved);

        while (! folderMoved && juce::Time::getMillisecondCounterHiRes() - closedAt < 6000.0)
        {
            pump (50);
            folderMoved = original.getParentDirectory().moveFileTo (moved);
        }

        report.check (folderMoved, "dossier du projet deplace apres sa fermeture",
                      "libre au bout de " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - closedAt)) + " ms");
        report.check (session.openProject (moved.getChildFile (original.getFileName())).wasOk(), "reouverture");

        const auto tracks = session.getTracks();
        report.check (tracks.size() == 2 && tracks[1]->getName() == U ("Voix été ♥"), "nom de piste conserve");
        report.check (tracks.size() == 2 && tracks[1]->getColour() == juce::Colour (0xff123456), "couleur conservee");

        bool allFound = true;
        int numClips = 0;

        for (auto t : tracks)
            for (auto c : t->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    ++numClips;
                    allFound = allFound && w->getAudioFile().getFile().existsAsFile() && w->getAudioFile().getFile().isAChildOf (moved);
                }

        report.check (allFound && numClips == 2, "sons retrouves apres deplacement", juce::String (numClips) + " clips");

        report.check (session.saveCopyAs ("Copie").wasOk() && session.getProjectName() == "Copie" && moved.isDirectory(), "copie du projet");

        const auto bad = folder.getChildFile ("abime.studio");
        bad.replaceWithText ("nimporte quoi");
        report.check (session.openProject (bad).failed() && session.getProjectName() == "Copie", "un projet abime ne remplace pas le projet ouvert");

        //======================================================================
        report.log ("-- Beaucoup de pistes");
        const auto startTime = juce::Time::getMillisecondCounterHiRes();

        while (session.getTracks().size() < 450)
            if (session.addTrack() == nullptr)
                break;

        report.check (session.getTracks().size() == 450, "450 pistes, au-dela de la limite de 400 du moteur",
                      juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - startTime)) + " ms");

        session.close();
        engine.getDeviceManager().closeDevices();
    }

    {
        // Le logiciel s'appelait « Studio Musique » jusqu'à la version 0.3 : rien ne doit être perdu ni déplacé.
        const auto pc = folder.getChildFile ("ancien-nom");
        const auto oldSettings = pc.getChildFile ("Studio Musique").getChildFile ("Settings.xml");
        const auto newSettings = pc.getChildFile ("Posavoix").getChildFile ("Settings.xml");
        report.check (Session::getProjectsFolder (pc) == pc.getChildFile ("Posavoix"), "PC neuf : dossier Posavoix");
        Session::keepOldSettings (pc);
        report.check (! newSettings.exists(), "PC neuf : pas de reglages a reprendre");

        oldSettings.create();
        oldSettings.replaceWithText ("ancien");
        report.check (Session::getProjectsFolder (pc) == pc.getChildFile ("Studio Musique"), "ancien dossier de projets : garde a sa place");
        Session::keepOldSettings (pc);
        report.check (newSettings.loadFileAsString() == "ancien" && oldSettings.existsAsFile(), "les anciens reglages sont recopies");
        newSettings.replaceWithText ("nouveau");
        Session::keepOldSettings (pc);
        report.check (newSettings.loadFileAsString() == "nouveau", "les nouveaux reglages ne sont jamais ecrases");
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}

//==============================================================================
int runInterfaceTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));
    juce::FileLogger log (folder.getChildFile ("journal.txt"), {});
    juce::Logger::setCurrentLogger (&log);
    const juce::ScopeGuard noLog { [] { juce::Logger::setCurrentLogger (nullptr); } };

    {
        SimulatedStudio studio (folder);
        MainComponent main (studio.engine);
        main.setBounds (0, 0, 1240, 760);
        main.setVisible (true);     // sans fenêtre : seulement pour retrouver un composant sous la souris
        auto& session = main.getSession();

        auto savePicture = [&] (juce::Component& c, const juce::String& name)
        {
            const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
            juce::FileOutputStream out (folder.getChildFile (name + ".png"));
            juce::PNGImageFormat().writeImageToStream (image, out);
        };

        auto snapshot = [&] (juce::Component& c, const juce::String& name)
        {
            pump (120);
            savePicture (c, name);
        };

        auto press = [&] (int code, int mods = 0) { return main.keyPressed (juce::KeyPress (code, mods, 0)); };
        constexpr int ctrl = juce::ModifierKeys::commandModifier;

        auto importSound = [&] (const juce::File& f, te::AudioTrack* t, double start)
        {
            int clips = 0;
            for (auto track : session.getTracks())  clips += track->getClips().size();

            main.importFiles ({ f }, t, te::TimePosition::fromSeconds (start));

            for (int i = 0; i < 400; ++i)
            {
                pump (20);
                int now = 0;
                for (auto track : session.getTracks())  now += track->getClips().size();
                if (now > clips) return true;
            }

            return false;
        };

        report.check (session.createProject (folder, U ("Ma première chanson")).wasOk(), "creation du projet");
        report.check (main.getArrange().getNumRows() == 2, "deux pistes affichees");
        snapshot (main, "1-vide");

        const auto song = juce::File::getCurrentWorkingDirectory()
                              .getChildFile (".deps/tracktion_engine/examples/DemoRunner/resources/edm_song.ogg");
        const auto clicks = folder.getChildFile ("clacs.wav");
        writeWav (clicks, makeClicks (20));
        const auto beat = song.existsAsFile() ? song : clicks;

        report.check (importSound (beat, session.getTracks()[0], 0.0) && session.getTracks().size() == 2, "import sur la piste choisie");
        report.check (importSound (clicks, session.getTracks()[0], 0.0) && session.getTracks().size() == 3, "place deja prise : nouvelle piste");

        if (const auto mp3 = folder.getSiblingFile ("selftest-son.mp3"); mp3.existsAsFile())
            report.check (importSound (mp3, nullptr, 2.0), "import d'un MP3");

        pump (300);
        report.check (main.getArrange().getNumRows() == session.getTracks().size(), "l'affichage suit le projet");

        // Enregistrer avec la touche R sur la piste selectionnee.
        auto voice = session.getTracks()[1];
        main.getArrange().selectTrack (voice);
        report.check (press ('R') && session.isRecording() && session.isArmed (*voice), "R enregistre sur la piste selectionnee");
        studio.run (4.0);
        snapshot (main, "2-enregistrement");
        press ('R');
        pump (300);
        report.check (! session.isRecording() && voice->getClips().size() == 1, "R arrete, la prise est la");
        report.check (! session.hasUnsavedChanges(), "sauvegarde automatique apres la prise");

        session.setTrackName (*voice, U ("Voix refrain très très longue pour voir"));
        session.setTrackColour (*session.getTracks()[2], theme::trackColours()[2]);
        session.getTracks()[2]->setMute (true);
        session.selection.selectOnly (voice->getClips().getFirst());
        snapshot (main, "3-apres-prise");

        press (juce::KeyPress::deleteKey);
        pump (100);
        const auto afterDelete = voice->getClips().size();
        press ('Z', ctrl);
        pump (100);
        report.check (afterDelete == 0 && voice->getClips().size() == 1, "Suppr efface le clip, Ctrl+Z le remet");

        press (juce::KeyPress::homeKey);
        press (juce::KeyPress::spaceKey);
        studio.run (1.0);
        pump (300);
        const auto position = session.edit->getTransport().getPosition().inSeconds();
        report.check (session.isPlaying() && position > 0.5, "Espace lance la lecture", juce::String (position, 2) + " s");
        press (juce::KeyPress::spaceKey);
        report.check (! session.isPlaying(), "Espace arrete la lecture");

        main.getArrange().zoom (6.0, 100.0f);
        snapshot (main, "4-zoom");
        main.getArrange().zoomToFit();

        for (int i = 0; i < 9; ++i)
            session.addTrack();

        pump (200);

        // Glisser un clip : 5 secondes plus loin, et sur une piste vide.
        auto findClipView = [&] (te::Clip* wanted) -> ClipView*
        {
            for (auto child : main.getArrange().laneArea.getChildren())
                if (auto lane = dynamic_cast<LaneView*> (child))
                    for (auto c : lane->clips)
                        if (&c->getClip() == wanted)
                            return c;

            return nullptr;
        };

        // Tire un clip avec une souris simulée : "down" est le point saisi, "delta" le chemin parcouru.
        auto dragClip = [&] (te::Clip* c, juce::Point<float> down, juce::Point<float> delta)
        {
            auto view = findClipView (c);

            if (view == nullptr)
                return;

            auto event = [&] (juce::Point<float> pos)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier,
                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, juce::Time::getCurrentTime(), down,
                                         juce::Time::getCurrentTime(), 1, true);
            };

            view->mouseDown (event (down));
            view->mouseDrag (event (down + delta * 0.5f));
            view->mouseDrag (event (down + delta));
            view->mouseUp (event (down + delta));
            pump (200);
        };

        te::Clip::Ptr moved (voice->getClips().getFirst());
        auto target = session.getTracks()[4];
        const auto oldStart = moved->getPosition().getStart().inSeconds();

        dragClip (moved.get(), { 10.0f, 30.0f }, { (float) (5.0 * main.getArrange().scale.pixelsPerSecond), 3.0f * ArrangeView::rowHeight });
        const auto newStart = moved->getPosition().getStart().inSeconds();
        report.check (moved->getClipTrack() == target && std::abs (newStart - oldStart - 5.0) < 0.1 && findClipView (moved.get()) != nullptr,
                      "glisser un clip vers une autre piste", juce::String (oldStart, 2) + " s -> " + juce::String (newStart, 2) + " s");
        press ('Z', ctrl);
        pump (200);
        report.check (voice->getClips().size() == 1 && target->getClips().isEmpty()
                        && std::abs (voice->getClips().getFirst()->getPosition().getStart().inSeconds() - oldStart) < 0.001,
                      "un seul Ctrl+Z remet le clip a sa place");
        moved = nullptr;

        // Clic droit : le menu du clip, puis son volume.
        if (auto view = findClipView (session.getTracks()[0]->getClips().getFirst()))
        {
            const juce::Point<float> p (60.0f, 40.0f);
            view->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::rightButtonModifier,
                                               1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false));

            // Sans attendre : un menu se ferme tout seul quand le logiciel n'est pas au premier plan.
            if (auto menu = juce::Component::getCurrentlyModalComponent())
            {
                savePicture (*menu, "12-menu-clip");

                for (int i = 0; i < 5; ++i)     // « Volume de ce clip… » est la cinquième ligne
                    menu->keyPressed (juce::KeyPress (juce::KeyPress::downKey));

                menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                pump (60);
            }

            auto bubble = dynamic_cast<juce::CallOutBox*> (juce::Component::getCurrentlyModalComponent());
            report.check (bubble != nullptr, "clic droit : le menu ouvre le volume du clip");

            if (bubble != nullptr)
            {
                savePicture (*bubble, "13-volume-clip");
                bubble->dismiss();
                pump (100);
            }
        }

        // Montage au clavier et à la souris, sur la prise de voix.
        main.getArrange().selectTrack (voice);
        session.selection.selectOnly (voice->getClips().getFirst());
        const auto oldEnd = voice->getClips().getFirst()->getPosition().getEnd().inSeconds();
        main.getArrange().scale.pixelsPerSecond = 100.0;
        main.getArrange().resized();
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (oldStart + 2.0));
        press ('S');
        pump (200);
        const auto& pieces = voice->getClips();
        report.check (pieces.size() == 2 && std::abs (pieces[1]->getPosition().getStart().inSeconds() - oldStart - 2.0) < 0.001
                        && session.selection.isSelected (pieces[1]), "S coupe le clip au curseur");

        dragClip (pieces[1], { (float) findClipView (pieces[1])->getWidth() - 2.0f, 40.0f }, { -80.0f, 0.0f });
        report.check (std::abs (pieces[1]->getPosition().getEnd().inSeconds() - (oldEnd - 0.8)) < 0.02, "tirer le bord droit raccourcit le clip",
                      juce::String (oldEnd, 2) + " s -> " + juce::String (pieces[1]->getPosition().getEnd().inSeconds(), 2) + " s");

        dragClip (pieces[0], { 2.0f, 40.0f }, { 50.0f, 0.0f });
        report.check (std::abs (pieces[0]->getPosition().getStart().inSeconds() - (oldStart + 0.5)) < 0.02
                        && std::abs (pieces[0]->getPosition().getEnd().inSeconds() - (oldStart + 2.0)) < 0.001, "tirer le bord gauche raccourcit le clip");

        dragClip (pieces[0], { 9.0f, 8.0f }, { 51.0f, 0.0f });
        report.check (std::abs (dynamic_cast<te::WaveAudioClip&> (*pieces[0]).getFadeIn().inSeconds() - 0.51) < 0.03, "tirer le point du haut fait un fondu",
                      juce::String (dynamic_cast<te::WaveAudioClip&> (*pieces[0]).getFadeIn().inSeconds(), 2) + " s");

        session.selection.selectOnly (pieces[1]);
        press ('D', ctrl);
        pump (200);
        report.check (pieces.size() == 3 && std::abs (pieces[2]->getPosition().getStart().inSeconds() - (oldEnd - 0.8)) < 0.02, "Ctrl+D duplique a la suite");

        press ('C', ctrl);
        main.getArrange().selectTrack (target);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (12.0));
        press ('V', ctrl);
        pump (200);
        report.check (target->getClips().size() == 1 && std::abs (target->getClips().getFirst()->getPosition().getStart().inSeconds() - 12.0) < 0.001,
                      "Ctrl+C puis Ctrl+V colle au curseur, sur la piste choisie");
        snapshot (main, "8-montage");

        for (int i = 0; i < 6; ++i)
        {
            press ('Z', ctrl);
            pump (60);
        }

        report.check (pieces.size() == 1 && target->getClips().isEmpty() && std::abs (pieces[0]->getPosition().getEnd().inSeconds() - oldEnd) < 0.001,
                      "six Ctrl+Z annulent tout le montage", juce::String (pieces.size()) + " clip(s)");
        main.getArrange().zoomToFit();

        // Le panneau d'effets.
        main.getArrange().selectTrack (voice);
        press ('F');
        pump (100);
        report.check (main.getEffects().isVisible() && main.getEffects().getNumCards() == 0, "F ouvre les effets de la piste");
        snapshot (main, "9-effets-vide");

        for (auto type : { "studioDenoise", "studioEq", "studioCompressor", "studioDelay", "studioReverb" })
            session.addEffect (*voice, type);

        auto eq = Session::getEffects (*voice)[1];
        eq->setValue (EqParams::lowCut, 90.0f);
        eq->setValue (EqParams::mid1Gain, -5.0f);
        eq->setValue (EqParams::mid2Gain, 4.0f);
        eq->setValue (EqParams::highGain, 6.0f);
        Session::getEffects (*voice)[4]->setOn (false);
        pump (200);
        report.check (main.getEffects().getNumCards() == 5, "le panneau montre les cinq effets");
        snapshot (main, "10-effets");
        // Tirer un point de l'égaliseur puis un bouton, avec une souris simulée.
        auto dragAt = [&] (juce::Point<int> inMain, juce::Point<float> delta)
        {
            auto c = main.getComponentAt (inMain);
            const auto down = c->getLocalPoint (&main, inMain).toFloat();
            auto event = [&] (juce::Point<float> pos)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier,
                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, true);
            };
            c->mouseDown (event (down));
            c->mouseDrag (event (down + delta * 0.5f));
            c->mouseDrag (event (down + delta));
            c->mouseUp (event (down + delta));
            pump (100);
        };

        dragAt ({ 573, 609 }, { 0.0f, -25.0f });
        const auto draggedGain = eq->getValue (EqParams::mid2Gain);
        press ('Z', ctrl);
        pump (100);
        report.check (draggedGain > 8.0f && std::abs (eq->getValue (EqParams::mid2Gain) - 4.0f) < 0.01f, "tirer un point de l'egaliseur, puis annuler",
                      "4 dB -> " + juce::String (draggedGain, 1) + " dB -> " + juce::String (eq->getValue (EqParams::mid2Gain), 1) + " dB");

        auto compressor = Session::getEffects (*voice)[2];
        dragAt ({ 755, 617 }, { 0.0f, 40.0f });
        const auto draggedThreshold = compressor->getValue (0);
        press ('Z', ctrl);
        pump (100);
        report.check (draggedThreshold < -25.0f && std::abs (compressor->getValue (0) + 20.0f) < 0.01f, "tourner un bouton, puis annuler",
                      "-20 dB -> " + juce::String (draggedThreshold, 1) + " dB -> " + juce::String (compressor->getValue (0), 1) + " dB");
        main.setBounds (0, 0, 2200, 900);
        snapshot (main, "11-effets-large");
        main.setBounds (0, 0, 1240, 760);

        session.removeEffect (*eq);
        pump (100);
        const auto cardsLeft = main.getEffects().getNumCards();
        press ('Z', ctrl);
        pump (100);
        report.check (cardsLeft == 4 && main.getEffects().getNumCards() == 5, "le panneau suit l'annulation");

        // Autotune et presets.
        session.presets.folder = folder.getChildFile ("Presets");
        main.getEffects().applyPreset (PresetLibrary::getFactoryPresets()[2]);
        pump (100);
        auto tune = Session::getEffects (*voice).getFirst();
        report.check (main.getEffects().getNumCards() == 5 && tune->info.type == "studioAutotune", "appliquer un preset remplace les cartes", juce::String (main.getEffects().getNumCards()) + " cartes");
        tune->sungNote = 57.3f;
        tune->targetNote = 57.0f;
        pump (150);
        snapshot (main, "12-autotune");
        main.getEffects().saveAsPreset ("Ma voix");
        const auto received = folder.getChildFile ("recu.studiopreset");
        const bool savedPreset = session.presets.exists ("Ma voix") && session.presets.getSaved()[0].file.copyFileTo (received);
        press ('Z', ctrl);
        pump (100);
        report.check (savedPreset && main.getEffects().getNumCards() == 5 && Session::getEffects (*voice).getFirst()->info.type == "studioDenoise", "un Ctrl+Z remet les effets d'avant le preset");
        session.presets.getSaved()[0].file.deleteFile();
        report.check (main.getEffects().isInterestedInFileDrag ({ received.getFullPathName() }) && ! main.getEffects().isInterestedInFileDrag ({ clicks.getFullPathName() }), "le panneau accepte un preset, pas un son");
        main.getEffects().filesDropped ({ received.getFullPathName() }, 10, 10);
        pump (100);
        report.check (session.presets.exists ("Ma voix") && Session::getEffects (*voice).getFirst()->info.type == "studioAutotune", "deposer un preset recu l'applique et le range");
        press ('Z', ctrl);
        pump (100);
        report.check (main.getEffects().makePresetMenu().getNumItems() > 12 && main.getEffects().makeAddMenu().getNumItems() > 8, "les menus se construisent");

        // La liste des raccourcis, ouverte par F1 ou par le menu « Aide ».
        {
            const auto helpMenu = main.makeHelpMenu();
            juce::StringArray help;

            for (juce::PopupMenu::MenuItemIterator i (helpMenu); i.next();)
                help.add (i.getItem().text);

            report.check (help.size() == 2 && help[0] == "Tutoriel" && help[1].startsWith ("Raccourcis"), "Aide : le tutoriel et les raccourcis", help.joinIntoString (", "));

            std::vector<juce::KeyPress> keys;
            juce::StringArray doubles;

            for (auto& s : main.getShortcuts())
                for (auto& k : s.presses)
                {
                    if (std::find (keys.begin(), keys.end(), k) != keys.end())
                        doubles.add (k.getTextDescription());

                    keys.push_back (k);
                }

            report.check (keys.size() == 23 && doubles.isEmpty(), "raccourcis : une seule action par touche", juce::String (keys.size()) + " touches, doubles : " + doubles.joinIntoString (", "));

            press (juce::KeyPress::F1Key);
            pump (100);
            auto window = main.getShortcutsWindow();
            report.check (window != nullptr && window->isVisible(), "F1 montre les raccourcis");

            if (window != nullptr)
            {
                snapshot (*window, "15-raccourcis");
                const bool wasPlaying = session.edit->getTransport().isPlaying();
                const bool taken = window->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                pump (50);
                report.check (taken && session.edit->getTransport().isPlaying() != wasPlaying, "les touches marchent aussi depuis la liste");
                press (juce::KeyPress::spaceKey);

                // Étroite ou large : chaque texte tient dans la fenêtre et n'en touche pas un autre.
                for (int width : { 900, 480 })
                {
                    window->setSize (width, 500);
                    pump (50);
                    auto& view = window->getView();
                    int problems = 0;

                    for (auto a : view.getChildren())
                    {
                        problems += view.getLocalBounds().contains (a->getBounds()) ? 0 : 1;

                        for (auto b : view.getChildren())
                            problems += a < b && a->getBounds().intersects (b->getBounds()) ? 1 : 0;
                    }

                    report.check (view.getNumChildComponents() > 60 && problems == 0, "liste des raccourcis en " + juce::String (width) + " de large", juce::String (problems) + " textes mal places");
                    snapshot (*window, "15-raccourcis-" + juce::String (width));
                }

                window->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                report.check (! window->isVisible(), "Echap ferme la liste");
                press (juce::KeyPress::F1Key);
                press (juce::KeyPress::F1Key);
                report.check (! window->isVisible(), "F1 la montre puis la cache");
            }
        }

        // Le panneau « Sons ».
        {
            auto& panel = main.getSounds();
            press ('B');
            pump (100);
            report.check (panel.isVisible() && panel.getShown().size() == SoundLibrary::getSounds().size(), "B ouvre les sons", juce::String (panel.getShown().size()) + " sons");
            panel.setSearch ("sirene");
            const auto found = panel.getShown().size();
            panel.setSearch ({});
            panel.setCategory ("impacts");
            const auto impacts = panel.getShown().size();
            panel.setCategory ("favoris");
            const auto none = panel.getShown().size();
            snapshot (main, "16-sons-favoris-vide");
            panel.setCategory ({});
            panel.select (3, false);
            panel.toggleFavourite (*panel.getSelected());
            panel.setCategory ("favoris");
            const auto one = panel.getShown().size();
            report.check (found >= 2 && impacts == 7 && none == 0 && one == 1, "chercher, trier par famille, garder en favori",
                          juce::String (found) + " / " + juce::String (impacts) + " / " + juce::String (none) + " / " + juce::String (one));
            panel.setCategory ({});
            panel.select (3, true);
            const bool listening = main.getPlayer().isPlaying();
            snapshot (main, "16-sons");
            main.getPlayer().stop();
            const auto clipsBefore = [&] { int n = 0; for (auto t : session.getTracks()) n += t->getClips().size(); return n; };
            const auto numBefore = clipsBefore();
            session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (30.0));
            panel.addButton.onClick();
            pump (150);
            report.check (listening && clipsBefore() == numBefore + 1, "ecouter un son, puis le poser au curseur");
            main.getArrange().scrollToTime (te::TimePosition::fromSeconds (500.0));
            const auto away = main.getArrange().scale.startSeconds;
            press (juce::KeyPress::homeKey);
            report.check (away > 100.0 && main.getArrange().scale.startSeconds == 0.0, "Debut ramene l'ecran au debut du morceau");
            session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (30.0));
            press ('Z', ctrl);
            pump (100);
            // Tirer un son du panneau jusqu'à une piste vide.
            {
                auto& arrange = main.getArrange();
                const auto wanted = session.getTracks()[5];
                arrange.scrollToTrack (*session.getTracks()[0]);
                const juce::Point<int> where (ArrangeView::headerWidth + juce::roundToInt (20.0 * arrange.scale.pixelsPerSecond), ArrangeView::rulerHeight + 3 * ArrangeView::rowHeight + 20);
                juce::DragAndDropTarget::SourceDetails sound (SoundLibrary::toDragText (*SoundLibrary::find ("clap")), &panel, where), other ("autre chose", &panel, where);
                arrange.scrollToTrack (*wanted);
                const auto dropped = [&] { for (auto t : session.getTracks()) for (auto c : t->getClips()) if (SoundLibrary::isFromLibrary (*c) && c->getName() == "Clap") return c; return (te::Clip*) nullptr; };
                const bool interested = arrange.isInterestedInDragSource (sound) && ! arrange.isInterestedInDragSource (other);
                arrange.itemDropped (sound);
                pump (100);
                report.check (interested && dropped() != nullptr && std::abs (dropped()->getPosition().getStart().inSeconds() - 20.0) < 0.6, "tirer un son du panneau vers les pistes",
                              dropped() != nullptr ? dropped()->getTrack()->getName() + " a " + juce::String (dropped()->getPosition().getStart().inSeconds(), 2) + " s" : juce::String());
                press ('Z', ctrl);
                pump (60);
                arrange.scrollToTrack (*session.getTracks()[0]);
            }

            session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (12.0));

            for (auto [w, h] : { std::pair (1040, 600), std::pair (1920, 1000) })
            {
                main.setBounds (0, 0, w, h);
                pump (100);
                report.check (panel.getRight() <= main.getWidth() && panel.getX() > 640 && panel.getBottom() <= main.getHeight(), "le panneau « Sons » tient en " + juce::String (w), panel.getBounds().toString());
                snapshot (main, "16-sons-" + juce::String (w));
            }

            main.setBounds (0, 0, 1240, 760);
            press ('B');
            report.check (! panel.isVisible(), "B le referme");
        }

        // La bulle de la tonalité.
        {
            press ('T');
            const bool opened = main.getKeyView() != nullptr;
            press ('T');
            pump (300);
            report.check (opened && main.getKeyView() == nullptr, "T ouvre la tonalite, et la referme");

            // JUCE ferme les bulles d'un programme en arrière-plan, comme l'est ce contrôle : on en construit une à part.
            studio.run (0.1);      // laisse l'écoute du son s'éteindre
            KeyView key (session, main.getPlayer());
            juce::CallOutBox box (key, { 860, 10, 100, 46 }, &main);
            box.setVisible (true);

            auto picture = [&] (const juce::String& name)
            {
                pump (400);
                savePicture (box, name);
                int outside = 0;

                for (auto c : key.getChildren())
                    outside += ! c->isVisible() || key.getLocalBounds().contains (c->getBounds()) ? 0 : 1;

                report.check (outside == 0 && box.getBottom() <= main.getHeight(), "la bulle est entiere : " + name, box.getBounds().toString());
            };

            picture ("17-tonalite-avant");
            session.findKey (dynamic_cast<te::WaveAudioClip&> (*session.getTracks()[0]->getClips().getFirst()).getCurrentSourceFile());
            picture ("17-tonalite-cherche");

            for (int i = 0; i < 1500 && session.isFindingKey(); ++i)
                pump (20);

            picture ("17-tonalite-trouvee");
            session.setKeyByHand ({ { 0.0, { 9, true } }, { 40.0, { 0, false } } });
            picture ("17-tonalite-a-la-main");
            snapshot (main, "17-tonalite-pistes");
            report.check (main.getKeyDisplay().getTitle().isNotEmpty() || main.getKeyDisplay().getTooltip().isNotEmpty(), "l'afficheur se lit aussi sans l'ecran", main.getKeyDisplay().getTitle());
            press ('Z', ctrl);
            main.getArrange().scrollToTrack (*session.getTracks()[0]);
            pump (60);
        }

        // Un plugin VST3 dans le panneau, avec sa fenêtre.
        if (const auto samples = folder.getSiblingFile ("plugins-essai").getChildFile ("normaux"); samples.isDirectory())
        {
            main.getEffects().scanPlugins (juce::FileSearchPath (samples.getFullPathName().quoted()));

            const auto began = juce::Time::getMillisecondCounter();

            while (session.plugins.isScanning() && juce::Time::getMillisecondCounter() - began < 40000)
                pump (20);

            pump (100);
            log.logMessage ("recherche : " + juce::String (juce::Time::getMillisecondCounter() - began) + " ms, encore en cours : " + juce::String ((int) session.plugins.isScanning()));
            const auto known = session.plugins.getEffects();
            auto plugin = known.isEmpty() ? nullptr : session.addPlugin (*voice, known[0]);
            pump (100);
            report.check (plugin != nullptr && main.getEffects().getNumCards() == 6, "un plugin VST3 a sa carte dans le panneau",
                          juce::String (known.size()) + " connu(s), " + juce::String (main.getEffects().getNumCards()) + " cartes, refuses : " + session.plugins.getRefused().joinIntoString (", "));

            if (plugin != nullptr)
            {
                plugin->showWindowExplicitly();
                pump (300);
                auto window = plugin->windowState->pluginWindow.get();
                report.check (window != nullptr && window->isVisible() && window->getWidth() > 100, "sa fenetre s'ouvre", window != nullptr ? window->getBounds().toString() : juce::String());

                if (window != nullptr)
                    snapshot (*window, "13-fenetre-plugin");

                const bool wasPlaying = session.edit->getTransport().isPlaying();
                const bool taken = window != nullptr && window->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                pump (50);
                report.check (taken && session.edit->getTransport().isPlaying() != wasPlaying, "Espace lance la lecture depuis la fenetre du plugin");
                press (juce::KeyPress::spaceKey);
                pump (50);
                main.setBounds (0, 0, 2200, 900);
                snapshot (main, "14-plugin-vst3");
                main.setBounds (0, 0, 1240, 760);
                session.removeEffect (*plugin);
                pump (100);
                report.check (plugin->windowState->pluginWindow == nullptr && main.getEffects().getNumCards() == 5, "enlever le plugin ferme sa fenetre");
            }
        }
        else
        {
            report.check (false, "plugins d'essai introuvables", samples.getFullPathName());
        }

        main.getArrange().selectTrack (session.getTracks()[0]);
        pump (150);
        report.check (main.getEffects().getNumCards() == 0, "le panneau suit la piste choisie");
        main.getArrange().selectTrack (voice);
        pump (150);

        // Deposer un fichier depuis l'explorateur, sur la piste vide.
        const auto dropX = ArrangeView::headerWidth + juce::roundToInt (3.0 * main.getArrange().scale.pixelsPerSecond);
        main.getArrange().filesDropped ({ clicks.getFullPathName() }, dropX, ArrangeView::rulerHeight + 4 * ArrangeView::rowHeight + 20);

        for (int i = 0; i < 200 && target->getClips().isEmpty(); ++i)
            pump (20);

        report.check (target->getClips().size() == 1 && std::abs (target->getClips().getFirst()->getPosition().getStart().inSeconds() - 3.0) < 0.1,
                      "deposer un fichier sur une piste");

        main.setBounds (0, 0, 1040, 600);
        main.getArrange().scrollToTrack (*session.getTracks().getLast());
        snapshot (main, "5-petite-fenetre");

        report.check (press ('S', ctrl) && ! session.hasUnsavedChanges(), "Ctrl+S sauvegarde");

        auto waitForExport = [&]
        {
            for (int i = 0; i < 1500 && session.isExporting(); ++i)
                pump (20);

            pump (200);
        };

        const auto exported = folder.getChildFile ("chanson.wav");
        main.exportTo (exported, false);
        snapshot (*juce::Component::getCurrentlyModalComponent(), "6-export");
        waitForExport();
        report.check (load (exported).getNumSamples() > 0 && juce::Component::getCurrentlyModalComponent() == nullptr,
                      "export : fichier cree, fenetre refermee");

        const auto cancelledFile = folder.getChildFile ("annule.wav");
        main.exportTo (cancelledFile, false);
        pump (30);
        session.cancelExport();
        waitForExport();
        report.check (! session.isExporting() && ! cancelledFile.exists(), "export annule : pas de fichier a moitie ecrit");

        report.check (juce::Component::getCurrentlyModalComponent() == nullptr, "annuler n'est pas une erreur");
        main.exportTo (session.getAudioFolder().getChildFile ("clacs.wav"), false);
        pump (30);
        report.check (juce::Component::getCurrentlyModalComponent() != nullptr, "les erreurs sont affichees");
        snapshot (*juce::Component::getCurrentlyModalComponent(), "7-message");
        juce::Component::getCurrentlyModalComponent()->exitModalState (0);
        pump (50);

        main.exportTo (cancelledFile, false);
        pump (30);
        bool closed = false;
        main.confirmThen ([&closed] { closed = true; });
        waitForExport();
        report.check (closed && ! session.isExporting() && ! cancelledFile.exists(), "fermer pendant un export ne bloque pas");
        main.setBounds (0, 0, 1240, 760);

        const auto file = session.getProjectFile();
        report.check (session.openProject (file).wasOk() && main.getArrange().getNumRows() == session.getTracks().size(), "reouverture dans la fenetre");
        pump (900);
        report.check (! session.hasUnsavedChanges(), "un projet juste ouvert n'est pas marque modifie");
        report.check (session.createProject (folder, "Vide").wasOk(), "nouveau projet a la suite");
        pump (900);
        report.check (! session.hasUnsavedChanges() && main.getEffects().getNumCards() == 0, "un projet neuf n'est pas marque modifie");

        // Un seul Ctrl+Z après un preset, même en ayant attendu : aucune étape invisible ne doit s'ajouter.
        main.showEffects (true);
        auto chain = [&] { juce::String types; for (auto e : Session::getEffects (*session.getTracks()[1])) types << e->info.type << " "; return types.trim(); };
        session.addEffect (*session.getTracks()[1], "studioDenoise");
        report.check (session.save().wasOk() && session.openProject (session.getProjectFile()).wasOk() && chain() == "studioDenoise", "projet avec un effet, rouvert");
        main.getArrange().selectTrack (session.getTracks()[1]);
        pump (900);
        Preset incomplete;
        incomplete.name = "Incomplet";
        incomplete.effects = juce::JSON::parse (R"([{"type":"studioReverb","on":true,"settings":{"mix":20}}])");
        main.getEffects().applyPreset (incomplete);
        pump (3000);
        report.check (chain() == "studioReverb" && session.edit->getUndoManager().getUndoDescriptions().size() == 1, "un preset, une seule etape a annuler", juce::String (session.edit->getUndoManager().getUndoDescriptions().size()));
        press ('Z', ctrl);
        report.check (chain() == "studioDenoise" && ! session.edit->getUndoManager().canUndo(), "un seul Ctrl+Z rend les anciens effets", chain());
        press ('Y', ctrl);
        report.check (chain() == "studioReverb", "Ctrl+Y remet le preset", chain());

        // Un vrai petit morceau, pour l'image du README.
        session.createProject (folder, U ("Premier morceau"));
        main.showEffects (false);
        auto tracks = session.getTracks();
        importSound (beat, tracks[0], 0.0);
        juce::Random random (3);
        juce::AudioBuffer<float> sung (1, (int) (rate * 58.0));
        sung.clear();

        for (double t = 0.4; t < 57.0;)
        {
            const auto length = 0.15 + 0.5 * random.nextDouble(), level = 0.25 + 0.5 * random.nextDouble(), f = 180.0 + 120.0 * random.nextDouble();

            for (int i = 0; i < (int) (length * rate) && (int) (t * rate) + i < sung.getNumSamples(); ++i)
                sung.setSample (0, (int) (t * rate) + i, (float) (level * std::sin (i * f * 0.0001425) * std::sin (juce::MathConstants<double>::pi * i / (length * rate)) * (0.6 + 0.4 * random.nextDouble())));

            t += length + (random.nextInt (5) == 0 ? 1.4 : 0.05 + 0.1 * random.nextDouble());
        }

        const auto voiceFile = folder.getChildFile ("Couplet.wav");
        writeWav (voiceFile, sung);
        importSound (voiceFile, tracks[1], 12.0);
        const auto choir = session.addTrack (U ("Refrain"));
        session.splitClip (*tracks[1]->getClips().getFirst(), te::TimePosition::fromSeconds (44.0));
        session.setClipPosition (*tracks[1]->getClips()[1], tracks[1]->getClips()[1]->getPosition(), choir);

        for (auto [id, start] : { std::pair ("montee-longue", 2.5), std::pair ("impact-cinema", 12.0), std::pair ("montee-synthe", 38.8), std::pair ("impact-cinema", 44.0), std::pair ("descente-souffle", 70.0) })
        {
            te::Clip::Ptr added;
            SoundLibrary::addTo (session, *SoundLibrary::find (id), nullptr, te::TimePosition::fromSeconds (start), added);
        }

        session.setKeyByHand ({ { 0.0, { 9, true } }, { 44.0, { 0, false } } });
        main.setBounds (0, 0, 1440, 860);
        main.getArrange().zoomToFit();
        main.getArrange().selectTrack (tracks[1]);
        main.showEffects (true);
        main.getEffects().applyPreset (PresetLibrary::getFactoryPresets()[2]);
        main.showSounds (true);
        main.getSounds().select (8, false);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (44.0));
        main.getArrange().zoomToFit();
        pump (1500);
        Session::getEffects (*tracks[1]).getFirst()->sungNote = 57.2f;
        Session::getEffects (*tracks[1]).getFirst()->targetNote = 57.0f;
        snapshot (main, "18-vitrine");
        report.check (session.getTracks().size() == 4 && main.getEffects().getNumCards() >= 4, "un petit morceau complet", juce::String (session.getTracks().size()) + " pistes");
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
