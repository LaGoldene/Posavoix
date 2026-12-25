// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "TestTools.h"

using namespace test;
using Page = TutorialPanel::Page;

namespace
{
    /** Quelqu'un qui débute : il lit le panneau et clique seulement sur ce qui est entouré. */
    struct Beginner
    {
        Beginner (Report& r, SimulatedStudio& s, const juce::File& f)
            : report (r), studio (s), folder (f), main (s.engine), session (main.getSession()), tutorial (main.getTutorial())
        {
            main.projectsFolder = folder.getChildFile ("projets");
            main.setBounds (0, 0, 1024, 561);       // la plus petite fenêtre possible (1040 x 600), sans son cadre
            main.setVisible (true);
        }

        /** Le temps passe, et la carte son simulée tourne comme une vraie. */
        void wait (int ms = 160)
        {
            for (int n = juce::jmax (1, juce::roundToInt (ms * rate / 1000.0 / blockSize)); --n >= 0;)
            {
                juce::MidiBuffer midi;
                studio.loop.clear();
                studio.audio.processBlock (studio.loop, midi);
                pump (11);
            }
        }

        /** Le texte réellement à l'écran : seulement ce qui est visible et a de la place. */
        juce::String getShownText (juce::Component& parent)
        {
            juce::String text;

            for (auto c : parent.getChildren())
                if (c->isVisible() && ! c->getBounds().isEmpty())
                    text << (dynamic_cast<GuideText*> (c) != nullptr ? c->getTitle() + "\n" : juce::String()) << getShownText (*c);

            return text;
        }

        /** Le micro reçoit une voix (ou rien, si le niveau est nul). */
        void speak (double seconds, float level)
        {
            for (int n = juce::roundToInt (seconds * rate / blockSize); --n >= 0;)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    phase += 220.0 / rate;
                    studio.loop.setSample (0, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * phase));
                    studio.loop.setSample (1, i, 0.0f);
                }

                juce::MidiBuffer midi;
                studio.audio.processBlock (studio.loop, midi);
                pump (2);
            }

            studio.loop.clear();
        }

        void picture (const juce::String& name)
        {
            const auto image = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
            juce::FileOutputStream out (folder.getChildFile (name + ".png"));
            juce::PNGImageFormat().writeImageToStream (image, out);
        }

        /** Vérifie l'écran : tout le texte tient, les noms cités existent, le bouton entouré est visible et rien ne le recouvre. */
        void look (const juce::String& name, bool shouldPointAtSomething = true)
        {
            wait();
            picture (name);
            const auto& c = tutorial.getContent();
            juce::StringArray problems;

            if (! tutorial.fits())
                problems.add ("texte trop long");

            const auto shown = getShownText (tutorial);
            auto text = c.intro + " " + c.note;

            for (auto& part : { c.title, c.intro, c.note })
                if (! shown.contains (part))
                    problems.add ("texte absent de l'ecran : " + part);

            for (auto& a : c.actions)
                if (! shown.contains (a.text))
                    problems.add ("action absente de l'ecran : " + a.text);

            for (auto& a : c.actions)
                text << " " << a.text;

            for (auto& quoted : getQuoted (text))
                if (! exists (quoted))
                    problems.add ("nom introuvable : " + quoted);

            if (shouldPointAtSomething)
            {
                if (c.target == nullptr || ! tutorial.getMarker().isVisible())
                    problems.add ("rien n'est entoure");
                else
                {
                    const auto area = main.getLocalArea (c.target, c.target->getLocalBounds());
                    const auto under = main.getComponentAt (area.getCentre());

                    if (tutorial.getMarker().getBounds() != area.expanded (6))
                        problems.add ("cadre a cote du bouton");

                    // Le vu-mètre laisse passer la souris : on ne vérifie que ce qui se clique.
                    if (dynamic_cast<LevelMeter*> (c.target) == nullptr && under != c.target && ! c.target->isParentOf (under))
                        problems.add ("bouton recouvert");
                }
            }
            else if (c.target != nullptr)
                problems.add ("quelque chose est entoure pour rien");

            report.check (problems.isEmpty(), name, problems.joinIntoString (", "));
        }

        /** Clique sur ce que le tutoriel entoure. */
        void clickTarget()
        {
            wait();

            if (auto b = dynamic_cast<juce::Button*> (tutorial.getContent().target))
                b->triggerClick();

            wait();
        }

        /** Prend la n-ième ligne utilisable du menu ouvert. */
        void chooseInMenu (int line)
        {
            // Sans attendre : un menu se ferme tout seul quand le logiciel n'est pas au premier plan.
            if (auto b = dynamic_cast<juce::Button*> (tutorial.getContent().target); b != nullptr && b->onClick != nullptr)
                b->onClick();

            if (auto menu = juce::Component::getCurrentlyModalComponent())
            {
                while (--line >= 0)
                    menu->keyPressed (juce::KeyPress (juce::KeyPress::downKey));

                menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
            }

            wait (300);
        }

        void next()     { tutorial.nextButton.triggerClick(); wait(); }
        void back()     { tutorial.backButton.triggerClick(); wait(); }
        bool allDone()  { wait(); return tutorial.getContent().isComplete() && tutorial.getContent().next == "Suivant"; }

        bool importSound (const juce::File& f)
        {
            const auto count = [this] { int n = 0; for (auto t : session.getTracks()) n += t->getClips().size(); return n; };
            const auto before = count();
            main.importFiles ({ f }, main.getArrange().getSelectedTrack(), {});

            for (int i = 0; i < 400 && count() == before; ++i)
                pump (20);

            return count() > before;
        }

        bool exportSong (const juce::File& f)
        {
            main.exportTo (f, false);

            for (int i = 0; i < 1500 && session.isExporting(); ++i)
                pump (20);

            wait (300);
            return f.existsAsFile();
        }

        static juce::StringArray getQuoted (const juce::String& text)
        {
            juce::StringArray names;

            for (int i = text.indexOfChar (0xab); i >= 0; i = text.indexOfChar (i + 1, 0xab))
                names.add (text.substring (i + 1, text.indexOfChar (i, 0xbb)).trim());

            return names;
        }

        /** Le nom est-il vraiment écrit quelque part dans le studio ? */
        bool exists (const juce::String& name)
        {
            juce::StringArray real { session.getProjectName(), "Mon premier morceau", "chanson.wav", folder.getFileName() };
            // Textes de Windows et de la fenêtre « Réglages audio » : vérifiés à l'écran, pas ici.
            real.addArray ({ U ("Confidentialité"), "Microphone", U ("Entrée") });
            // Le tutoriel cite aussi ses propres boutons et le titre de ses étapes.
            real.addArray ({ U ("Précédent"), U ("Passer l'étape"), "Recommencer", U ("Enregistre ta voix"), U ("Écoute-toi") });

            std::function<void (juce::Component&)> collect = [&] (juce::Component& parent)
            {
                for (auto c : parent.getChildren())
                {
                    if (c == &tutorial)
                        continue;

                    if (auto b = dynamic_cast<juce::Button*> (c))       real.addArray ({ b->getButtonText(), b->getTooltip() });
                    if (auto l = dynamic_cast<juce::Label*> (c))        real.add (l->getText());

                    collect (*c);
                }
            };

            collect (main);

            for (const auto& menu : { main.makeProjectMenu(), main.makeHelpMenu(), main.getEffects().makePresetMenu(), main.getEffects().makeAddMenu() })
                for (juce::PopupMenu::MenuItemIterator i (menu, true); i.next();)
                    real.add (i.getItem().text);

            for (auto& r : real)
                if (r.trimCharactersAtStart ("+ ").startsWith (name))
                    return true;

            return false;
        }

        Report& report;
        SimulatedStudio& studio;
        juce::File folder;
        MainComponent main;
        Session& session;
        TutorialPanel& tutorial;
        double phase = 0.0;
    };

    void closeDialog (int answer)
    {
        if (auto c = juce::Component::getCurrentlyModalComponent())
            c->exitModalState (answer);

        pump (200);
    }
}

//==============================================================================
int runTutorialTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));
    juce::FileLogger log (folder.getChildFile ("journal.txt"), {});
    juce::Logger::setCurrentLogger (&log);
    const juce::ScopeGuard noLog { [] { juce::Logger::setCurrentLogger (nullptr); } };

    const auto music = folder.getChildFile ("musique.wav");
    writeWav (music, makeClicks (6));

    // 1. Tout le parcours, dans la plus petite fenêtre, en cliquant seulement sur ce qui est entouré.
    {
        const auto pc = folder.getChildFile ("debutant");
        pc.createDirectory();
        SimulatedStudio studio (pc);
        juce::File tutorialProject, leftProject;

        {
            Beginner me (report, studio, pc);
            auto& t = me.tutorial;
            me.main.openInitialProject ({});
            report.check (t.getPage() == Page::offer && t.isVisible() && juce::Component::getCurrentlyModalComponent() == nullptr, "premier lancement : le tutoriel se propose, sans bloquer");
            me.look ("01-accueil", false);
            report.check (me.main.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)) && me.session.isPlaying(), "le studio marche pendant la proposition");
            me.main.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
            me.session.returnToStart();

            const auto freshProject = me.session.getProjectFile();
            me.next();
            tutorialProject = me.session.getProjectFile();
            report.check (t.getPage() == Page::steps && t.getStep() == 0 && tutorialProject == freshProject, "Commencer : le projet neuf et vide du premier lancement suffit");

            me.look ("02-micro");
            report.check (dynamic_cast<LevelMeter*> (t.getContent().target) != nullptr && ! me.allDone(), "micro : rien n'est coche tant qu'il n'entend rien");
            me.speak (1.0, 0.2f);
            report.check (me.allDone(), "micro : parler coche l'etape");
            me.look ("03-micro-ok", false);
            me.next();

            me.look ("04-musique");
            report.check (t.getContent().next == U ("Passer l'étape") && me.importSound (music) && me.allDone(), "musique : l'import coche l'etape");
            report.check (me.session.getTracks()[0]->getClips().size() == 1, "la musique est sur la premiere piste");
            me.next();

            me.look ("05-voix-piste");
            report.check (t.getMarker().getX() < ArrangeView::headerWidth, "voix : le rond rouge de la piste est entoure");
            me.clickTarget();
            auto voice = me.session.getTracks()[1];
            report.check (me.session.isArmed (*voice) && t.getContent().actions[0].done, "voix : la bonne piste est prete, pas celle de la musique");
            me.look ("06-voix-pret");
            me.clickTarget();
            report.check (me.session.isRecording(), "voix : le bouton entoure lance l'enregistrement");
            me.speak (2.5, 0.2f);
            me.look ("07-voix-en-cours");
            me.clickTarget();
            report.check (! me.session.isRecording() && voice->getClips().size() == 1 && me.allDone(), "voix : recliquer arrete et coche l'etape");
            report.check (me.session.getTracks()[0]->getClips().size() == 1, "la musique est intacte");
            me.look ("08-voix-faite", false);
            me.next();

            me.look ("09-ecoute-debut");
            me.clickTarget();
            me.look ("10-ecoute-lecture");
            me.clickTarget();
            studio.run (0.5);
            const auto heard = me.session.edit->getTransport().getPosition().inSeconds();
            report.check (me.session.isPlaying() && heard > 0.2 && heard < 1.5 && me.allDone(), "ecoute : la lecture part bien du debut", juce::String (heard, 2) + " s");
            me.main.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
            me.next();

            me.look ("11-preset-fx");
            me.clickTarget();
            report.check (me.main.getEffects().isVisible() && me.main.getArrange().getSelectedTrack() == voice, "preset : FX ouvre les effets de la voix");
            me.look ("12-preset-menu");
            me.chooseInMenu (2);        // « Bibliothèque en ligne… », puis « Voix claire » (partager est grisé)
            report.check (Session::getEffects (*voice).size() == 3 && t.getContent().actions[1].done, "preset : Voix claire est appliquee", juce::String (Session::getEffects (*voice).size()) + " effets");
            me.look ("13-preset-reecoute");

            for (int i = 0; i < 2 && ! me.session.isPlaying(); ++i)
                me.clickTarget();

            studio.run (0.3);
            report.check (me.allDone(), "preset : la reecoute coche l'etape");
            me.main.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
            me.next();

            me.look ("14-effet");
            me.chooseInMenu (5);
            juce::StringArray types;

            for (auto e : Session::getEffects (*voice))
                types.add (e->info.type);

            report.check (me.allDone() && types.size() == 4 && types.contains ("studioDelay"), "effet : Delay est ajoute", types.joinIntoString (" "));
            me.look ("15-effet-ajoute", false);
            me.next();

            me.look ("16-annuler");
            me.clickTarget();
            report.check (me.allDone() && Session::getEffects (*voice).size() == 3, "annuler : un clic enleve le dernier effet, et lui seul");
            me.look ("17-annule", false);
            me.next();

            me.look ("18-export");
            t.songExported (juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("chanson.wav"));
            me.wait();
            report.log ("       (dossier montre pour la musique : " + t.getContent().note + ")");
            t.songExported ({});
            me.wait();
            report.check (me.exportSong (pc.getChildFile ("chanson.wav")) && me.allDone(), "export : le fichier coche l'etape");
            me.look ("19-export-fait", false);
            me.next();
            report.check (t.getPage() == Page::end && load (pc.getChildFile ("chanson.wav")).getNumSamples() > 0, "fin : le morceau existe");
            me.look ("20-fin", false);
            me.next();
            report.check (! t.isOpen() && ! t.isVisible() && ! t.getMarker().isVisible(), "Fermer rend toute la place au studio");
            report.check (me.session.save().wasOk(), "projet garde");
        }

        // 2. Il ne se propose plus, mais on le retrouve. Puis on le quitte en plein milieu.
        {
            Beginner me (report, studio, pc);
            auto& t = me.tutorial;
            me.main.openInitialProject ({});
            report.check (! t.isOpen() && me.session.getProjectFile() == tutorialProject, "deuxieme lancement : il ne se propose plus");

            const auto before = tutorialProject.loadFileAsString();
            t.open();
            me.look ("21-rouvert", false);
            report.check (t.getPage() == Page::offer && t.getContent().note.contains (me.session.getProjectName()), "Aide : il se rouvre et parle du projet en cours");
            me.next();
            leftProject = me.session.getProjectFile();
            report.check (leftProject != tutorialProject && leftProject.getFileNameWithoutExtension() == "Mon premier morceau", "un projet qui a du contenu : le tutoriel en cree un autre", leftProject.getFileName());
            report.check (tutorialProject.loadFileAsString() == before, "l'ancien projet n'a pas change d'un octet");

            me.next();
            me.next();
            me.clickTarget();
            me.clickTarget();
            me.speak (1.0, 0.0f);
            me.clickTarget();
            report.check (t.getStep() == TutorialPanel::recordStep && t.getContent().isComplete() && t.getContent().warning, "prise silencieuse : il previent");
            me.look ("22-prise-silencieuse", false);
            me.next();

            // Un autre projet s'ouvre pendant le tutoriel.
            report.check (me.session.openProject (tutorialProject).wasOk(), "ouvrir un autre projet pendant le tutoriel");
            me.look ("23-autre-projet", false);
            report.check (t.getContent().next == U ("Y retourner"), "il attend dans son projet");
            me.next();
            report.check (me.session.getProjectFile() == leftProject && t.getPage() == Page::steps && t.getStep() == TutorialPanel::listenStep, "Y retourner rouvre le bon projet, a la bonne etape");
        }

        {
            Beginner me (report, studio, pc);
            auto& t = me.tutorial;
            me.main.openInitialProject ({});
            report.check (t.getPage() == Page::resume, "quitte en plein milieu : il propose de reprendre");
            me.look ("24-reprendre", false);
            me.next();
            report.check (t.getStep() == TutorialPanel::listenStep && me.session.getProjectFile() == leftProject, "Reprendre : meme etape, meme projet");
            me.next();
            me.look ("25-apres-reprise");
            report.check (t.getContent().actions[0].text.contains (me.session.getTracks()[1]->getName()), "il se souvient de la piste de la voix");

            // Après une réouverture, il n'y a plus rien à annuler.
            me.next();
            me.next();
            me.wait();
            report.check (t.getContent().warning && t.getStep() == TutorialPanel::undoStep, "rien a annuler : il l'explique");
            me.look ("26-rien-a-annuler", false == t.getContent().actions.empty());

            t.close();
            t.open();
            report.check (t.getPage() == Page::resume, "ferme puis rouvert : il propose de reprendre");
            me.back();
            me.next();
            report.check (t.getStep() == 0 && me.session.getProjectName() == "Mon premier morceau 2" && leftProject.existsAsFile(), "Recommencer : nouveau projet, rien n'est efface", me.session.getProjectName());

            // Le même projet encore vide est réutilisé, sans remplir le disque de projets vides.
            const auto blank = me.session.getProjectFile();
            t.close();
            t.open();
            me.back();
            me.next();
            report.check (me.session.getProjectFile() == blank, "un projet encore vide est reutilise");

            // Tout passer, sans rien faire.
            for (int i = 0; i < TutorialPanel::numSteps; ++i)
            {
                if (i > TutorialPanel::recordStep)
                    report.check (t.getContent().warning, "projet vide, etape " + juce::String (i + 1) + " : il le dit");

                me.look ("30-vide-etape-" + juce::String (i + 1), t.getContent().target != nullptr);
                me.next();
            }

            report.check (t.getPage() == Page::end && blank.existsAsFile(), "passer toutes les etapes ne plante pas");
            me.look ("31-fin-sans-export", false);
            t.close();
        }

        // Le projet du tutoriel a été supprimé entre-temps.
        {
            Beginner me (report, studio, pc);
            auto& t = me.tutorial;
            me.main.openInitialProject ({});
            t.open();
            me.next();
            const auto gone = me.session.getProjectFile();
            report.check (me.session.openProject (tutorialProject).wasOk(), "retour au premier projet");
            pump (300);
            gone.getParentDirectory().deleteRecursively();
            me.wait();
            me.next();
            report.check (t.getPage() == Page::offer, "projet du tutoriel supprime : il repart de l'accueil");
        }
    }

    // 3. Une personne qui a déjà un projet, avec des changements pas encore enregistrés.
    {
        const auto pc = folder.getChildFile ("habitue");
        pc.createDirectory();
        SimulatedStudio studio (pc);
        Beginner me (report, studio, pc);
        auto& t = me.tutorial;
        report.check (me.session.createProject (me.main.projectsFolder, "Mon album").wasOk() && me.importSound (music) && me.session.save().wasOk(), "un projet existant");
        const auto album = me.session.getProjectFile();
        const auto before = album.loadFileAsString();
        me.main.openInitialProject (album);
        me.look ("40-projet-existant", false);
        report.check (t.getPage() == Page::offer && me.session.getProjectFile() == album, "premier lancement avec un projet : il se propose a cote");

        me.session.addTrack ("Pas encore enregistrée");
        me.next();
        report.check (juce::Component::getCurrentlyModalComponent() != nullptr && me.session.getProjectFile() == album, "changements pas enregistres : il demande d'abord");
        closeDialog (0);
        report.check (t.getPage() == Page::offer && me.session.getProjectFile() == album && me.session.getTracks().size() == 3, "Annuler : rien ne bouge");
        me.back();
        report.check (! t.isOpen() && me.session.getProjectFile() == album && album.loadFileAsString() == before, "Plus tard : le panneau se ferme, le projet est intact");
        me.main.openInitialProject (album);
        report.check (! t.isOpen(), "apres Plus tard, il ne se propose plus");

        // Pendant une prise, il n'ouvre pas de projet par-dessus.
        t.open();
        me.session.setArmed (*me.session.getTracks()[1], true);
        report.check (me.session.toggleRecord().wasOk(), "enregistrement en cours");
        me.speak (0.5, 0.2f);
        me.next();
        report.check (me.session.isRecording() && me.session.getProjectFile() == album, "Commencer pendant une prise : la prise continue");
        me.session.toggleRecord();
        me.wait();

        // Préparer la piste de la musique au lieu de la bonne : la musique serait remplacée.
        me.next();
        me.next();
        report.check (me.importSound (music), "musique importee");
        me.next();
        me.session.setArmed (*me.session.getTracks()[0], true);
        me.wait();
        report.check (t.getContent().warning && ! t.getContent().actions[0].done, "mauvaise piste : il previent avant d'effacer la musique");
        me.look ("41-mauvaise-piste");
        me.clickTarget();
        report.check (me.session.isArmed (*me.session.getTracks()[1]) && ! t.getContent().warning, "le bouton entoure remet la bonne piste");

        // Toutes les pistes sont prises, et les noms sont très longs.
        me.session.setArmed (*me.session.getTracks()[1], false);
        me.main.getArrange().selectTrack (me.session.getTracks()[1]);
        report.check (me.importSound (music), "toutes les pistes sont prises");
        me.look ("42-ajouter-une-piste");
        me.clickTarget();
        report.check (me.session.getTracks().size() == 3 && t.getContent().actions.size() == 3, "le bouton entoure ajoute une piste");
        me.session.setTrackName (*me.session.getTracks()[2], U ("Voix du refrain, très très longue, pour voir si le panneau tient toujours"));
        me.wait();
        me.picture ("43-nom-long");
        report.check (t.getMarker().isVisible(), "un nom tres long ne casse rien", t.fits() ? "tient" : "defile");

        // La bibliothèque en ligne, fermée puis ouverte.
        t.goToStep (TutorialPanel::presetStep);
        me.main.getOnlineLibrary().address = {};
        me.wait();
        report.check (t.getContent().note.contains (U ("pas encore ouverte")), "bibliotheque fermee : il le dit");
        me.main.getOnlineLibrary().address = "https://exemple.invalid";
        me.wait();
        report.check (t.getContent().note.contains (U ("des autres")), "bibliotheque ouverte : il la montre");

        // Dans la plus petite fenêtre, aucun bouton n'en touche un autre.
        {
            juce::Array<juce::Component*> buttons;
            juce::StringArray overlaps;

            for (auto c : me.main.getChildren())
                if (c->isVisible() && (dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::Label*> (c) != nullptr) && ! c->getBounds().isEmpty())
                    buttons.add (c);

            for (auto a : buttons)
                for (auto b : buttons)
                    if (a < b && a->getY() < 66 && b->getY() < 66 && a->getBounds().intersects (b->getBounds()))
                        overlaps.add (a->getBounds().toString() + " / " + b->getBounds().toString());

            report.check (overlaps.isEmpty(), "petite fenetre : les boutons du haut ne se touchent pas", overlaps.joinIntoString (", "));
        }

        // Silence prolongé devant le micro.
        t.goToStep (TutorialPanel::micStep);
        me.wait (8300);
        report.check (t.getContent().warning && dynamic_cast<juce::ComboBox*> (t.getContent().target) != nullptr, "micro muet : il montre la liste des micros");
        me.look ("44-micro-muet");

        me.main.setBounds (0, 0, 1240, 760);
        me.look ("45-fenetre-normale");
    }

    // 4. Sans micro.
    {
        const auto pc = folder.getChildFile ("sans-micro");
        pc.createDirectory();
        SimulatedStudio studio (pc, 0);
        Beginner me (report, studio, pc);
        auto& t = me.tutorial;
        me.main.openInitialProject ({});
        report.check (me.session.getSelectedInput() == nullptr, "aucun micro branche");
        me.next();
        me.look ("50-sans-micro");
        report.check (t.getContent().note.contains (U ("Pas de micro")), "sans micro : il explique quoi faire");
        me.next();
        me.next();
        me.look ("51-sans-micro-voix");
        report.check (me.importSound (music) && me.allDone(), "sans micro : un son importe remplace la voix");
        me.next();
        me.look ("52-sans-micro-ecoute", t.getContent().target != nullptr);

        while (t.getPage() == Page::steps && t.getStep() < TutorialPanel::exportStep)
            me.next();

        report.check (me.exportSong (pc.getChildFile ("chanson.wav")) && me.allDone(), "sans micro : on arrive quand meme au fichier final");
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
