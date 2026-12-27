// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test de la tonalité : Posavoix.exe --selftest-tonalite <dossier>
#include "TestTools.h"
#include "EffectsPanel.h"

using namespace test;

namespace
{
    constexpr auto twoPi = juce::MathConstants<double>::twoPi;

    void addNote (juce::AudioBuffer<float>& b, double midi, double start, double length, float level)
    {
        const auto step = twoPi * 440.0 * std::pow (2.0, (midi - 69.0) / 12.0) / rate;
        const auto first = (int) (start * rate), num = juce::jmin ((int) (length * rate), b.getNumSamples() - first);

        for (int i = 0; i < num; ++i)
        {
            const auto t = i / rate, left = (num - i) / rate;
            const auto shape = level * juce::jmin (1.0, t / 0.01) * juce::jmin (1.0, left / 0.05) * std::exp (-t * 0.8);
            double v = 0.0;

            for (int h = 1; h <= 5; ++h)
                v += std::sin (step * h * i) / (h * h);

            b.addSample (0, first + i, (float) (v * shape));
        }
    }

    /** Un petit morceau sans ambiguïté : basse, accords qui affirment la tonalité, et sa gamme en mélodie. */
    void addSong (juce::AudioBuffer<float>& b, MusicalKey key, double from, double to, double detune = 0.0)
    {
        const int majorRoots[] = { 0, 5, 7, 0, 9, 2, 7, 0 }, minorRoots[] = { 0, 5, 7, 0, 8, 5, 7, 0 };
        const int majorThirds[] = { 4, 4, 4, 4, 3, 3, 4, 4 }, minorThirds[] = { 3, 3, 4, 3, 4, 3, 4, 3 };
        const int majorTune[] = { 0, 4, 7, 9, 7, 5, 4, 2 }, minorTune[] = { 0, 3, 7, 8, 7, 5, 3, 2 };
        int bar = 0;

        for (auto t = from; t < to - 0.1; t += 1.5, ++bar)
        {
            const auto length = juce::jmin (1.5, to - t);
            const auto root = key.root + (key.minor ? minorRoots : majorRoots)[bar % 8];
            const auto third = (key.minor ? minorThirds : majorThirds)[bar % 8];
            addNote (b, 36 + detune + root, t, length, 0.22f);

            for (auto n : { 0, third, 7 })
                addNote (b, 60 + detune + root % 12 + n, t, length, 0.09f);

            for (int i = 0; i < 2; ++i)
                addNote (b, 72 + detune + key.root + (key.minor ? minorTune : majorTune)[(bar * 2 + i) % 8], t + i * 0.75, juce::jmin (0.7, length), 0.08f);
        }
    }

    juce::AudioBuffer<float> makeSong (MusicalKey key, double seconds, double detune = 0.0)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        addSong (b, key, 0.0, seconds, detune);
        return b;
    }

    juce::AudioBuffer<float> makeNoise (double seconds, bool drums)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        juce::Random random (7);

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto beat = std::fmod (i / rate, 0.5);
            b.setSample (0, i, (random.nextFloat() - 0.5f) * (drums ? (float) std::exp (-beat * 30.0) : 0.3f));
        }

        return b;
    }

    /** La hauteur d'un son tenu, en demi-tons, mesurée par autocorrélation. */
    double measurePitch (const juce::AudioBuffer<float>& b, double from, double seconds)
    {
        const auto first = (int) (from * rate), num = (int) (seconds * rate);

        if (b.getNumSamples() < first + num + 400)
            return 0.0;

        const auto x = b.getReadPointer (0, first);
        const auto match = [&] (int lag) { double s = 0.0; for (int i = 0; i < num; ++i) s += x[i] * x[i + lag]; return s; };
        int best = 100;
        double most = -1.0e9;

        for (int lag = 80; lag < 300; ++lag)
            if (const auto m = match (lag); m > most * 1.001)
            {
                most = m;
                best = lag;
            }

        const auto a = match (best - 1), c = match (best + 1);
        return 69.0 + 12.0 * std::log2 (rate / (best + 0.5 * (a - c) / (a - 2.0 * most + c)) / 440.0);
    }

    /** Une seule note tenue, un peu chantée. */
    juce::AudioBuffer<float> makeVoice (double midi, double seconds)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        const auto step = twoPi * 440.0 * std::pow (2.0, (midi - 69.0) / 12.0) / rate;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            double v = 0.0;

            for (int h = 1; h <= 8; ++h)
                v += std::sin (step * h * i) / h;

            b.setSample (0, i, (float) (0.15 * v));
        }

        return b;
    }

    const char* const statusNames[] = { "sur", "notes sures", "probable", "incertain", "sans notes", "trop court", "rate" };
}

int runKeyTest (const juce::File& folder)
{
    using Status = KeyAnalysis::Status;
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    const MusicalKey doMajor { 0, false }, laMinor { 9, true }, laMajor { 9, false }, miMinor { 4, true };
    const auto text = [] (double v) { return juce::String (v, 2); };

    auto analyse = [&] (const juce::String& name, const juce::AudioBuffer<float>& b)
    {
        const auto file = folder.getChildFile (name + ".wav");
        writeWav (file, b);
        return KeyFinder::analyse (file);
    };

    auto describe = [] (const KeyAnalysis& a)
    {
        juce::StringArray s { statusNames[(int) a.status] };

        for (auto& section : a.sections)
            s.add (juce::String (section.start, 1) + "-" + juce::String (section.end, 1) + " s : " + section.key.getName());

        return s.joinIntoString (", ");
    };

    //==========================================================================
    report.log ("-- Trouver la tonalite");
    {
        report.check (doMajor.getRelative() == laMinor && laMinor.getRelative() == doMajor && laMinor.getName() == "La mineur" && laMinor.getShortName() == "Am", "noms et relatifs");

        for (int i = 0; i < 24; ++i)
            if (! (MusicalKey::fromIndex (i).toIndex() == i && MusicalKey::fromIndex (i).getRelative().getRelative().toIndex() == i))
                report.check (false, "numero de tonalite", juce::String (i));

        int right = 0, usable = 0;
        juce::StringArray missed;

        for (auto i : { 0, 3, 7, 10, 13, 16, 21, 18 })
        {
            const auto key = MusicalKey::fromIndex (i);
            const auto a = analyse ("chanson", makeSong (key, 30.0));
            right += a.hasKey() && a.getBest() == key && ! a.changesKey() ? 1 : 0;
            usable += a.isUsable() ? 1 : 0;

            if (! a.hasKey() || a.getBest() != key)
                missed.add (key.getName() + " -> " + describe (a));
        }

        report.check (right == 8, "huit morceaux simples, majeurs et mineurs", juce::String (right) + "/8 justes, " + juce::String (usable) + " annonces sans hesiter  " + missed.joinIntoString (" ; "));

        juce::AudioBuffer<float> change (1, (int) (72.0 * rate));
        change.clear();
        addSong (change, doMajor, 0.0, 36.0);
        addSong (change, miMinor, 36.0, 72.0);
        // Mi mineur a une seule note de différence avec do majeur : le cas le plus fin. On essaie aussi un saut franc.
        juce::AudioBuffer<float> jump (1, (int) (72.0 * rate));
        jump.clear();
        addSong (jump, doMajor, 0.0, 36.0);
        addSong (jump, { 2, false }, 36.0, 72.0);
        const auto b = analyse ("saut", jump);
        report.check (b.sections.size() == 2 && b.sections[0].key == doMajor && b.sections[1].key == MusicalKey { 2, false } && std::abs (b.sections[1].start - 36.0) < 1.6,
                      "un morceau qui monte d'un ton a mi-chemin", describe (b));
        const auto a = analyse ("glisse", change);
        report.check (a.hasKey() && (a.sections.size() == 1 || (a.sections.size() == 2 && std::abs (a.sections[1].start - 36.0) < 4.0)), "deux tonalites voisines : pas de changement invente", describe (a));

        for (auto& [name, sound, expected] : { std::tuple ("batterie", makeNoise (20.0, true), Status::noNotes), std::tuple ("bruit", makeNoise (12.0, false), Status::noNotes),
                                               std::tuple ("silence", juce::AudioBuffer<float> (1, 0), Status::failed), std::tuple ("une note", makeVoice (57.0, 12.0), Status::noNotes),
                                               std::tuple ("deux secondes", makeSong (laMinor, 2.0), Status::tooShort) })
        {
            auto s = sound;

            if (s.getNumSamples() == 0)
            {
                s.setSize (1, (int) (12.0 * rate));
                s.clear();
            }

            const auto r = analyse (name, s);
            report.check (! r.hasKey() && (expected == Status::failed || r.status == expected), juce::String (name) + " : aucune tonalite inventee", describe (r));
        }

        const auto low = analyse ("desaccorde", makeSong (doMajor, 30.0, -0.35));
        report.check (low.hasKey() && low.getBest() == doMajor && low.tuningIsClear && std::abs (low.tuning + 0.35f) < 0.08f, "un morceau desaccorde garde sa tonalite", describe (low) + ", accord " + text (low.tuning));
        const auto broken = folder.getChildFile ("casse.mp3");
        broken.replaceWithText ("ceci n'est pas un son");
        report.check (KeyFinder::analyse (broken).status == Status::failed && KeyFinder::analyse (folder.getChildFile ("absent.wav")).status == Status::failed, "fichier illisible ou absent");
        int calls = 0;
        const auto stopped = KeyFinder::analyse (folder.getChildFile ("saut.wav"), [&calls] (float) { return ++calls < 3; });
        report.check (stopped.status == Status::failed && calls == 3, "l'analyse s'arrete quand on le demande");
    }

    //==========================================================================
    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        auto at = [] (double s) { return te::TimePosition::fromSeconds (s); };
        auto keyAt = [&] (double t) { const auto k = ProjectKey::getKeyAt (*session.edit, t); return k.has_value() ? k->getName() : juce::String ("rien"); };
        auto undo = [&] { session.undo(); pump (60); };
        auto place = [&] (const juce::String& name, te::AudioTrack& track, double start)
        {
            juce::File copied;
            Session::copyAudioIntoFolder (folder.getChildFile (name + ".wav"), session.getAudioFolder(), copied);
            return session.insertClip (track, copied, name, at (start));
        };

        auto findKey = [&] (const juce::File& f, bool replace = false)
        {
            session.findKey (f, replace);

            for (int i = 0; i < 1500 && session.isFindingKey(); ++i)
                pump (20);

            pump (60);
        };

        report.log ("-- La tonalite dans le projet");
        session.createProject (folder, "Tonalite");
        pump (900);
        auto beat = session.getTracks()[0], voice = session.getTracks()[1];
        report.check (ProjectKey::needsAnalysis (*session.edit) && keyAt (0.0) == "rien" && ! session.hasUnsavedChanges(), "un projet neuf n'a pas de tonalite et n'est pas marque modifie");

        auto clip = place ("saut", *beat, 10.0);
        int changes = 0, found = 0;
        session.onKeyChanged = [&] { ++changes; };
        session.onKeyFound = [&] (const KeyAnalysis&) { ++found; };
        const auto undoSteps = session.edit->getUndoManager().getUndoDescriptions().size();
        findKey (clip->getCurrentSourceFile());
        report.check (found == 1 && changes >= 1 && ProjectKey::getAnalysis (*session.edit).has_value(), "l'analyse arrive dans le projet", juce::String (changes) + " signal(s)");
        report.check (session.edit->getUndoManager().getUndoDescriptions().size() == undoSteps, "l'analyse n'ajoute rien a annuler");
        const auto usable = ProjectKey::getAnalysis (*session.edit)->isUsable();
        const auto timeline = ProjectKey::getTimeline (*session.edit);
        report.check (usable && timeline.size() == 2 && timeline[0].key == doMajor && std::abs (timeline[1].start - 46.0) < 1.6, "le changement tombe au bon endroit du projet",
                      juce::String (timeline.size()) + " etape(s)" + (timeline.size() == 2 ? ", la seconde a " + text (timeline[1].start) + " s" : juce::String()));

        const auto changeAt = timeline.size() == 2 ? timeline[1].start : 0.0;
        session.edit->getUndoManager().beginNewTransaction();
        session.setClipPosition (*clip, { { at (0.0), clip->getPosition().getLength() }, {} });
        pump (60);
        report.check (std::abs (ProjectKey::getTimeline (*session.edit).back().start - (changeAt - 10.0)) < 0.01, "deplacer le clip deplace le changement");
        undo();
        report.check (std::abs (ProjectKey::getTimeline (*session.edit).back().start - changeAt) < 0.01, "et Ctrl+Z le remet");
        session.setClipPosition (*clip, Session::getTrimmedPosition (*clip, true, at (60.0)));
        pump (60);
        report.check (ProjectKey::getTimeline (*session.edit).size() == 1 && keyAt (0.0) == U ("Ré majeur"), "couper le debut laisse la seconde tonalite", keyAt (0.0));
        undo();

        session.setKeyByHand ({ { 0.0, laMinor } });
        report.check (ProjectKey::isChosenByHand (*session.edit) && keyAt (50.0) == "La mineur", "le choix du musicien passe avant l'analyse");
        undo();
        report.check (! ProjectKey::isChosenByHand (*session.edit) && keyAt (0.0) == "Do majeur", "Ctrl+Z annule ce choix");
        session.setKeyByHand ({ { 30.0, laMajor }, { 5.0, doMajor }, { 60.0, laMajor } });
        const auto tidy = ProjectKey::getTimeline (*session.edit);
        report.check (tidy.size() == 2 && tidy[0].start == 0.0 && tidy[0].key == doMajor && tidy[1].start == 30.0, "les etapes sont rangees, sans doublon");
        report.check (! ProjectKey::needsAnalysis (*session.edit), "un choix a la main n'est jamais ecrase par un import");

        report.check (session.save().wasOk(), "sauvegarde");
        clip = nullptr;
        session.openProject (session.getProjectFile());
        pump (900);
        const auto again = ProjectKey::getTimeline (*session.edit);
        report.check (again.size() == 2 && again[1].key == laMajor && ProjectKey::getAnalysis (*session.edit)->sections.size() == 2, "tout est garde a la reouverture");
        report.check (! session.hasUnsavedChanges() && ! session.edit->getUndoManager().canUndo(), "rouvrir ne modifie rien et n'ajoute rien a annuler");
        session.setKeyByHand ({});
        report.check (keyAt (0.0) == "Do majeur", "revenir a la detection");

        // Un second son moins clair ne doit pas effacer ce qui est connu.
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        auto drums = place ("batterie", *voice, 0.0);
        findKey (drums->getCurrentSourceFile());
        report.check (keyAt (0.0) == "Do majeur", "analyser une batterie garde la tonalite connue");
        findKey (drums->getCurrentSourceFile(), true);
        report.check (keyAt (0.0) == "Do majeur", "meme quand on le demande soi-meme");
        session.setKeyByHand ({ { 0.0, laMinor } });
        findKey (dynamic_cast<te::WaveAudioClip&> (*beat->getClips().getFirst()).getCurrentSourceFile(), true);
        report.check (! ProjectKey::isChosenByHand (*session.edit) && keyAt (0.0) == "Do majeur", "relancer l'analyse remplace le choix a la main");
        undo();
        report.check (keyAt (0.0) == "La mineur", "et Ctrl+Z le rend");
        drums = nullptr;

        session.findKey (dynamic_cast<te::WaveAudioClip&> (*beat->getClips().getFirst()).getCurrentSourceFile());
        session.createProject (folder, "Autre");
        pump (400);
        report.check (! session.isFindingKey() && ! ProjectKey::getAnalysis (*session.edit).has_value(), "changer de projet arrete l'analyse en cours");

        //======================================================================
        report.log ("-- Le beat change");
        writeWav (folder.getChildFile ("sombre.wav"), makeSong ({ 6, true }, 30.0));
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        const auto findMissing = [&] { const auto f = session.findSoundToAnalyse(); if (f != juce::File()) findKey (f); return f != juce::File(); };
        auto firstBeat = place ("saut", *beat, 0.0);
        findMissing();
        report.check (keyAt (0.0) == "Do majeur" && ! findMissing(), "premier beat", keyAt (0.0));
        auto secondBeat = place ("sombre", *voice, 0.0);
        report.check (! findMissing() && keyAt (0.0) == "Do majeur", "un second son ne change rien tant que le premier est la");
        session.edit->getUndoManager().beginNewTransaction();
        firstBeat->removeFromParent();
        firstBeat = nullptr;
        pump (60);
        report.check (keyAt (0.0) == "rien", "beat enleve : son ancienne tonalite ne reste pas affichee", keyAt (0.0));
        report.check (findMissing() && keyAt (0.0) == juce::String ("Fa# mineur"), "le nouveau beat est analyse", keyAt (0.0));
        undo();
        report.check (keyAt (0.0) == "Do majeur" && ! findMissing(), "Ctrl+Z : l'ancien beat revient avec sa tonalite", keyAt (0.0));
        session.redo();
        pump (60);
        report.check (keyAt (0.0) == juce::String ("Fa# mineur") && ! findMissing(), "refaire : la nouvelle revient, sans nouvelle analyse");
        session.setKeyByHand ({ { 0.0, laMinor } });
        report.check (! ProjectKey::isChoiceOutdated (*session.edit) && ! ProjectKey::needsAnalysis (*session.edit), "choix a la main sur ce beat");
        session.edit->getUndoManager().beginNewTransaction();
        secondBeat->removeFromParent();
        secondBeat = nullptr;
        place ("glisse", *beat, 0.0);
        pump (60);
        report.check (ProjectKey::isChoiceOutdated (*session.edit) && findMissing() && keyAt (0.0) == "La mineur" && ProjectKey::getAnalysis (*session.edit).has_value(), "beat change apres un choix a la main : le choix reste, et le nouveau beat est ecoute");
        report.check (session.save().wasOk() && session.openProject (session.getProjectFile()).wasOk() && keyAt (0.0) == "La mineur" && ProjectKey::getAnalysisOf (*session.edit, "sombre.wav").has_value(), "tout est garde a la reouverture");

        // Un projet de la première version 0.6 : une seule analyse, écrite directement dans la branche.
        session.setKeyByHand ({});
        auto root = session.edit->state.getChildWithName (ProjectKey::type);
        const auto again2 = place ("saut", *session.getTracks()[1], 0.0)->getCurrentSourceFile().getFileName();
        auto kept = root.getChild (0).createCopy();       // la première analyse faite, celle de « saut »
        kept.setProperty ("fichier", again2, nullptr);
        root.removeAllChildren (nullptr);
        root.copyPropertiesFrom (kept, nullptr);

        for (auto s : kept)
            root.appendChild (s.createCopy(), nullptr);

        const auto oldKey = keyAt (0.0);
        findKey (session.getAudioFolder().getChildFile ("sombre.wav"));
        report.check (oldKey != "rien" && keyAt (0.0) == oldKey && ProjectKey::getAnalysisOf (*session.edit, again2).has_value() && ProjectKey::getAnalysisOf (*session.edit, "sombre.wav").has_value(), "l'ancienne ecriture est comprise puis rangee", oldKey);

        //======================================================================
        report.log ("-- L'autotune suit le projet");
        session.createProject (folder, "Suivi");
        pump (400);
        voice = session.getTracks()[1];
        writeWav (folder.getChildFile ("voix.wav"), makeVoice (61.0, 9.0));        // do# : hors de do majeur, dans la majeur
        place ("voix", *voice, 0.0);
        auto tune = dynamic_cast<StudioEffect*> (session.addEffect (*voice, "studioAutotune"));
        report.check (tune != nullptr && tune->isFollowingKey() && ! tune->getKeyInUse (0.0).has_value(), "un nouvel autotune suit le projet, et attend sa tonalite");
        tune->setValue (2, 0.0f);

        auto exported = [&] (const juce::String& name) { const auto f = folder.getChildFile (name + ".wav"); exportAndWait (session, f); return load (f); };
        const auto free = exported ("libre");
        report.check (std::abs (measurePitch (free, 2.0, 0.5) - 61.0) < 0.1, "sans tonalite connue, toutes les notes sont permises", text (measurePitch (free, 2.0, 0.5)));

        session.setKeyByHand ({ { 0.0, doMajor }, { 5.0, laMajor } });
        pump (60);
        const auto followed = exported ("suivi");
        const auto first = measurePitch (followed, 2.0, 0.5), second = measurePitch (followed, 7.0, 0.5);
        report.check ((std::abs (first - 60.0) < 0.15 || std::abs (first - 62.0) < 0.15) && std::abs (second - 61.0) < 0.15, "l'export change de gamme en meme temps que le morceau",
                      "do# chante : " + text (first) + " en do majeur, puis " + text (second) + " en la majeur");
        const auto before = measurePitch (followed, 4.4, 0.4), after = measurePitch (followed, 5.15, 0.4);
        report.check (std::abs (before - first) < 0.15 && std::abs (after - 61.0) < 0.15, "le changement est a sa place", text (before) + " juste avant, " + text (after) + " juste apres");

        undo();
        pump (60);
        const auto undone = exported ("annule");
        report.check (std::abs (measurePitch (undone, 2.0, 0.5) - 61.0) < 0.1, "Ctrl+Z sur la tonalite s'entend aussi");
        session.redo();
        pump (60);
        session.edit->getUndoManager().beginNewTransaction();
        tune->setFollowingKey (false);
        report.check (! tune->isFollowingKey() && tune->getKeyInUse (8.0) == doMajor, "ne plus suivre garde la tonalite en cours", tune->getKeyInUse (8.0)->getName());
        undo();
        report.check (tune->isFollowingKey(), "Ctrl+Z le fait suivre a nouveau");

        //======================================================================
        report.log ("-- L'analyse hesite");
        {
            session.setKeyByHand ({});
            KeyAnalysis hesitates;
            hesitates.status = KeyAnalysis::Status::unsure;
            hesitates.chances[(size_t) laMinor.toIndex()] = 0.34f;
            hesitates.chances[(size_t) doMajor.toIndex()] = 0.30f;
            hesitates.chances[(size_t) laMajor.toIndex()] = 0.20f;
            hesitates.chances[(size_t) miMinor.toIndex()] = 0.10f;
            hesitates.sections = { { 0.0, 9.0, laMinor, hesitates.chances } };
            hesitates.seconds = 9.0;
            const auto choices = hesitates.getChoices (3);
            report.check (choices.size() == 3 && choices[0] == laMinor && choices[1] == laMajor && choices[2] == miMinor, "trois propositions, jamais deux fois les memes notes");
            ProjectKey::setAnalysis (*session.edit, hesitates, voice->getClips().getFirst()->getCurrentSourceFile().getFileName(), true);
            pump (60);
            report.check (! tune->getKeyInUse (0.0).has_value() && std::abs (measurePitch (exported ("hesite"), 2.0, 0.5) - 61.0) < 0.1, "rien n'est impose : toutes les notes passent encore");

            EffectsPanel panel (session);
            panel.setBounds (0, 0, 1000, EffectsPanel::preferredHeight);
            panel.setTrack (voice);
            pump (300);
            const auto picture = [&] (const juce::String& name)
            {
                pump (300);
                juce::PNGImageFormat().writeImageToStream (panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.5f), *folder.getChildFile (name + ".png").createOutputStream());
            };
            std::function<juce::Button* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& wanted) -> juce::Button*
            {
                for (auto child : c.getChildren())
                {
                    if (auto b = dynamic_cast<juce::Button*> (child); b != nullptr && b->isVisible() && b->getButtonText() == wanted)
                        return b;

                    if (auto b = find (*child, wanted))
                        return b;
                }

                return nullptr;
            };

            picture ("hesite");
            auto button = find (panel, laMajor.getName());
            report.check (button != nullptr && find (panel, laMinor.getName()) != nullptr && find (panel, miMinor.getName()) != nullptr && find (panel, doMajor.getName()) == nullptr, "l'autotune propose les plus probables");

            for (auto [key, note] : { std::pair (laMinor, 60.0), std::pair (laMajor, 61.0) })
            {
                if (auto b = find (panel, key.getName()))
                    b->onClick();

                pump (300);
                const auto pitch = measurePitch (exported ("choisi"), 2.0, 0.5);
                report.check (tune->getKeyInUse (0.0) == key && find (panel, key.getName())->getToggleState() && (std::abs (pitch - note) < 0.15 || (note == 60.0 && std::abs (pitch - 62.0) < 0.15)),
                              "un clic, et on l'entend tout de suite", key.getName().removeCharacters (juce::String::fromUTF8 ("é")) + " : do# chante " + text (pitch));
            }

            picture ("choisie");
            undo();
            undo();
            pump (300);
            report.check (! tune->getKeyInUse (0.0).has_value() && ! find (panel, laMajor.getName())->getToggleState(), "Ctrl+Z enleve le choix");
            session.setKeyByHand ({ { 0.0, { 6, false } } });
            pump (300);
            report.check (find (panel, laMinor.getName()) == nullptr, "une autre, prise sur le piano : plus de question");
            panel.setTrack (nullptr);
            session.edit->state.removeChild (session.edit->state.getChildWithName (ProjectKey::type), nullptr);
            pump (60);
        }

        //======================================================================
        report.log ("-- Presets et anciens projets");
        const auto effects = Session::getTrackEffects (*voice);
        report.check (! effects[0]["settings"].hasProperty ("key") && ! effects[0]["settings"].hasProperty ("scale") && effects[0]["settings"].hasProperty ("speed"), "un preset qui suit le projet ne contient pas de tonalite");
        session.applyPreset (*voice, PresetLibrary::getFactoryPresets()[2].effects);
        report.check (Session::getEffects (*voice).getFirst()->isFollowingKey(), "un preset sans tonalite suit le projet");
        session.applyPreset (*voice, juce::JSON::parse (R"([ { "type": "studioAutotune", "settings": { "key": 2, "scale": 1, "speed": 10, "amount": 100 } } ])"));
        auto fixed = Session::getEffects (*voice).getFirst();
        report.check (! fixed->isFollowingKey() && fixed->getKeyInUse (0.0) == MusicalKey { 2, false }, "un ancien preset avec tonalite garde la sienne");
        session.applyPreset (*voice, PresetLibrary::getFactoryPresets()[2].effects);
        fixed = Session::getEffects (*voice).getFirst();
        report.check (! fixed->isFollowingKey() && fixed->getKeyInUse (0.0) == MusicalKey { 2, false }, "changer de preset garde la tonalite reglee sur la piste");
        const auto old = Session::getTrackEffects (*voice);
        report.check ((int) old[0]["settings"]["key"] == 2 && (int) old[0]["settings"]["scale"] == 1, "un autotune regle a la main donne un preset avec sa tonalite");
        session.makeAutotunesFollowKey();
        report.check (fixed->isFollowingKey() && session.getAutotunes().size() == 1, "un clic fait suivre tous les autotunes");
        undo();
        report.check (! fixed->isFollowingKey(), "en un seul Ctrl+Z");

        // Un projet fait avec Posavoix 0.5.1 : pas de branche tonalité, et un autotune qui ne connaît pas « suivre ».
        fixed->state.removeProperty (StudioEffect::followProp, nullptr);
        session.edit->state.removeChild (session.edit->state.getChildWithName (ProjectKey::type), nullptr);
        const auto oldSound = exported ("ancien-avant");
        session.save();
        session.openProject (session.getProjectFile());
        pump (900);
        voice = session.getTracks()[1];
        fixed = Session::getEffects (*voice).getFirst();
        report.check (! session.hasUnsavedChanges() && ! session.edit->getUndoManager().canUndo() && ! session.isFindingKey(), "ouvrir un ancien projet ne change rien et ne lance aucune analyse");
        report.check (! fixed->isFollowingKey() && fixed->getKeyInUse (0.0) == MusicalKey { 2, false }, "son autotune garde ses reglages");
        session.setKeyByHand ({ { 0.0, { 6, false } } });
        pump (60);
        const auto oldAgain = exported ("ancien-apres");
        float worst = oldSound.getNumSamples() == oldAgain.getNumSamples() && oldSound.getNumSamples() > 0 ? 0.0f : 99.0f;

        for (int i = 0; i < juce::jmin (oldSound.getNumSamples(), oldAgain.getNumSamples()); ++i)
            worst = juce::jmax (worst, std::abs (oldSound.getSample (0, i) - oldAgain.getSample (0, i)));

        report.check (worst < 1.0e-6f, "et sonne pareil, meme si le projet a une tonalite", "ecart " + juce::String (worst, 7));

        // Un fichier abîmé ou écrit par une version future.
        auto state = session.edit->state.getOrCreateChildWithName (ProjectKey::type, nullptr);

        for (auto bad : { "0=99", "abc", "=", "0=-1 nan=4", "1e400=3", "0=5=6 ===", "" })
        {
            state.setProperty ("manuel", bad, nullptr);
            state.setProperty ("resultat", "inconnu", nullptr);

            for (auto& step : ProjectKey::getTimeline (*session.edit))
                if (! juce::isPositiveAndBelow (step.key.root, 12) || ! std::isfinite (step.start))
                    report.check (false, "tonalite abimee", bad);
        }

        report.check (true, "une tonalite abimee dans le fichier ne casse rien");
        session.onKeyChanged = nullptr;
        session.onKeyFound = nullptr;
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
