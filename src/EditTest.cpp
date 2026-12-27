// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test du montage et des effets dans un vrai projet : Posavoix.exe --selftest-montage <dossier>
#include "TestTools.h"

using namespace test;

int runEditTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        session.createProject (folder, "Montage");
        pump (900);
        report.check (! session.hasUnsavedChanges(), "un projet neuf n'est pas marque modifie");
        report.check (! session.edit->getUndoManager().canUndo(), "un projet neuf n'a rien a annuler");

        auto beat = session.getTracks()[0], voice = session.getTracks()[1];
        auto at = [] (double s) { return te::TimePosition::fromSeconds (s); };
        auto startOf = [] (te::Clip::Ptr c) { return c->getPosition().getStart().inSeconds(); };
        auto endOf = [] (te::Clip::Ptr c) { return c->getPosition().getEnd().inSeconds(); };
        auto offsetOf = [] (te::Clip::Ptr c) { return c->getPosition().getOffset().inSeconds(); };
        auto near = [] (double a, double b, double tolerance = 1.0e-4) { return std::abs (a - b) < tolerance; };
        auto text = [] (double v, int digits = 3) { return juce::String (v, digits); };
        auto exported = [&] (const juce::String& name) { const auto f = folder.getChildFile (name + ".wav"); exportAndWait (session, f); return load (f); };
        auto undo = [&] { session.undo(); pump (60); };
        auto describe = [&] (te::AudioTrack& t)
        {
            juce::StringArray s;

            for (auto c : t.getClips())
                s.add (text (startOf (c), 2) + "-" + text (endOf (c), 2) + "@" + text (offsetOf (c), 2));

            return s.joinIntoString (" | ");
        };

        auto difference = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from = 0)
        {
            float worst = a.getNumSamples() > from && b.getNumSamples() > from ? 0.0f : 99.0f;

            for (int i = from; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                worst = juce::jmax (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));

            return worst;
        };

        // Un son continu (deux notes) : la moindre coupure ratée s'entendrait et se mesure.
        juce::AudioBuffer<float> notes (1, (int) rate * 6);

        for (int i = 0; i < notes.getNumSamples(); ++i)
            notes.setSample (0, i, 0.3f * (float) (std::sin (i * 0.031) + std::sin (i * 0.0471)));

        const auto source = folder.getChildFile ("notes.wav"), clicksFile = folder.getChildFile ("clacs.wav");
        writeWav (source, notes);
        writeWav (clicksFile, makeClicks (6));
        juce::File copied, copiedClicks;
        Session::copyAudioIntoFolder (source, session.getAudioFolder(), copied);
        Session::copyAudioIntoFolder (clicksFile, session.getAudioFolder(), copiedClicks);

        //======================================================================
        report.log ("-- Montage");
        te::Clip::Ptr clip (session.insertClip (*voice, copied, "notes", at (1.0)).get());
        const auto before = exported ("avant");

        auto right = session.splitClip (*clip, at (3.0));
        report.check (right != nullptr && near (endOf (clip), 3.0) && near (startOf (right), 3.0) && near (offsetOf (right), 2.0) && near (endOf (right), 7.0),
                      "couper un clip en deux");
        report.check (session.splitClip (*clip, at (5.0)) == nullptr, "couper hors du clip ne fait rien");
        const auto split = exported ("coupe");
        report.check (split.getNumSamples() == before.getNumSamples() && difference (before, split) < 1.0e-4f, "la coupe ne s'entend pas", "ecart " + text (difference (before, split), 6));

        // Supprimer la partie gauche : la droite doit commencer en douceur, sans « clic ».
        juce::ReferenceCountedArray<te::Clip> doomed;
        doomed.add (clip);
        session.deleteClips (doomed);
        doomed.clear();
        clip = nullptr;
        report.check (voice->getClips().size() == 1 && near (dynamic_cast<te::WaveAudioClip&> (*right).getFadeIn().inSeconds(), 0.003, 1.0e-6), "un bord coupe net recoit un petit fondu");
        undo();
        report.check (voice->getClips().size() == 2, "un Ctrl+Z rend le morceau supprime");
        undo();
        report.check (voice->getClips().size() == 1 && near (endOf (voice->getClips().getFirst()), 7.0), "un autre Ctrl+Z annule la coupe", describe (*voice));
        right = nullptr;

        clip = voice->getClips().getFirst();
        auto& wave = dynamic_cast<te::WaveAudioClip&> (*clip);
        session.setClipPosition (*clip, Session::getTrimmedPosition (wave, true, at (2.0)));
        report.check (near (startOf (clip), 2.0) && near (offsetOf (clip), 1.0) && near (endOf (clip), 7.0), "raccourcir par la gauche", describe (*voice));
        session.setClipPosition (*clip, Session::getTrimmedPosition (wave, false, at (5.0)));
        report.check (near (endOf (clip), 5.0) && near (offsetOf (clip), 1.0), "raccourcir par la droite");
        const auto trimmed = exported ("raccourci");
        float worst = 0.0f;

        for (int i = (int) (2.1 * rate); i < (int) (4.9 * rate); ++i)
            worst = juce::jmax (worst, std::abs (trimmed.getSample (0, i) - before.getSample (0, i)));

        report.check (worst < 1.0e-4f, "le reste du son n'a pas bouge", "ecart " + text (worst, 6));
        const auto widest = Session::getTrimmedPosition (wave, false, at (60.0)), earliest = Session::getTrimmedPosition (wave, true, at (0.0));
        report.check (near (widest.getEnd().inSeconds(), 7.0) && near (earliest.getStart().inSeconds(), 1.0), "impossible de rallonger plus que l'enregistrement");
        report.check (Session::getTrimmedPosition (wave, true, at (60.0)).getLength().inSeconds() > 0.049, "un clip garde toujours une longueur minimale");

        auto twin = session.duplicateClip (*clip);
        report.check (twin != nullptr && near (startOf (twin), 5.0) && near (endOf (twin), 8.0) && near (offsetOf (twin), 1.0), "dupliquer a la suite");
        auto third = session.duplicateClip (*clip);
        report.check (third != nullptr && near (startOf (third), 8.0), "dupliquer encore : premiere place libre");
        session.copyClip (*clip);
        report.check (session.pasteClip (*voice, at (6.0)) == nullptr && voice->getClips().size() == 3, "coller sur une place prise est refuse");
        auto pasted = session.pasteClip (*beat, at (0.5));
        report.check (pasted != nullptr && pasted->getClipTrack() == beat && near (startOf (pasted), 0.5) && near (endOf (pasted), 3.5), "coller sur une autre piste");
        report.check (pasted->itemID != clip->itemID && twin->itemID != clip->itemID && twin->itemID != third->itemID, "chaque copie est independante");

        wave.setFadeIn (te::TimeDuration::fromSeconds (1.0));
        beat->setMute (true);
        const auto faded = exported ("fondu");
        const auto quiet = faded.getRMSLevel (0, (int) (2.0 * rate), 4410), middle = faded.getRMSLevel (0, (int) (2.45 * rate), 4410), full = faded.getRMSLevel (0, (int) (3.2 * rate), 4410);
        report.check (quiet < full * 0.12f && middle > full * 0.35f && middle < full * 0.65f, "fondu d'entree", text (quiet / full, 2) + " / " + text (middle / full, 2) + " / 1");
        beat->setMute (false);

        report.check (session.save().wasOk(), "sauvegarde");
        clip = twin = third = pasted = nullptr;
        session.openProject (session.getProjectFile());
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        report.check (voice->getClips().size() == 3 && beat->getClips().size() == 1 && near (offsetOf (voice->getClips()[1]), 1.0)
                        && near (dynamic_cast<te::WaveAudioClip&> (*voice->getClips()[0]).getFadeIn().inSeconds(), 1.0), "le montage est garde a la reouverture");

        //======================================================================
        report.log ("-- Effets dans un projet");
        session.createProject (folder, "Effets");
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        session.insertClip (*beat, copiedClicks, "clacs", {});

        auto reverb = session.addEffect (*voice, "studioReverb");
        auto denoise = session.addEffect (*voice, "studioDenoise");
        auto eq = session.addEffect (*voice, "studioEq");
        report.check (Session::getEffects (*voice) == juce::Array<StudioEffect*> { denoise, eq, reverb }, "les effets se rangent dans l'ordre conseille");
        report.check (voice->pluginList.indexOf (reverb) < voice->pluginList.indexOf (voice->getVolumePlugin()), "les effets passent avant le volume de la piste");
        session.moveEffect (*eq, 1);
        report.check (Session::getEffects (*voice) == juce::Array<StudioEffect*> { denoise, reverb, eq }, "deplacer un effet");
        session.moveEffect (*eq, 1);
        report.check (Session::getEffects (*voice).getLast() == eq && voice->pluginList.indexOf (eq) < voice->pluginList.indexOf (voice->getVolumePlugin()), "un effet ne sort pas de la chaine");
        undo();
        report.check (Session::getEffects (*voice) == juce::Array<StudioEffect*> { denoise, eq, reverb }, "annuler le deplacement");

        session.edit->getUndoManager().beginNewTransaction();
        eq->setValue (EqParams::lowGain, 7.5f);
        session.edit->getUndoManager().beginNewTransaction();
        eq->setOn (false);
        undo();
        const bool onAgain = eq->isOn() && std::abs (eq->getValue (EqParams::lowGain) - 7.5f) < 0.01f;
        undo();
        report.check (onAgain && std::abs (eq->getValue (EqParams::lowGain)) < 0.01f, "annuler un reglage et un arret", juce::String (onAgain ? "marche remise" : "marche perdue") + ", " + text (eq->getValue (EqParams::lowGain)) + " dB");

        session.removeEffect (*eq);
        const auto removed = Session::getEffects (*voice).size();
        undo();
        report.check (removed == 2 && Session::getEffects (*voice).size() == 3 && Session::getEffects (*voice)[1]->info.type == "studioEq", "annuler une suppression");

        Session::getEffects (*voice)[2]->setValue (0, 4.25f);
        Session::getEffects (*voice)[1]->setOn (false);
        session.save();
        session.openProject (session.getProjectFile());
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        const auto reopened = Session::getEffects (*voice);
        report.check (reopened.size() == 3 && std::abs (reopened[2]->getValue (0) - 4.25f) < 0.01f && ! reopened[1]->isOn() && reopened[0]->isOn(),
                      "effets et reglages gardes a la reouverture");

        for (auto e : reopened)
            session.removeEffect (*e);

        // Fin de la réverbération dans l'export.
        const auto dry = exported ("sans-reverb");
        auto tail = session.addEffect (*beat, "studioReverb");
        tail->setValue (0, 3.0f);
        const auto wet = exported ("avec-reverb");
        report.check (wet.getNumSamples() > dry.getNumSamples() + (int) (2.0 * rate) && wet.getMagnitude (dry.getNumSamples(), 4410) > 0.0005f, "l'export garde la fin de la reverb",
                      text (dry.getNumSamples() / rate, 2) + " s puis " + text (wet.getNumSamples() / rate, 2) + " s");
        report.check (std::abs (findFirstAbove (wet, 0.2f) - findFirstAbove (dry, 0.2f)) <= 1, "la reverb ne decale pas le son");
        tail->setOn (false);
        const auto off = exported ("reverb-eteinte");
        report.check (off.getNumSamples() == dry.getNumSamples() && difference (dry, off) < 1.0e-5f, "effet eteint : export identique");
        session.removeEffect (*tail);

        // L'anti-bruit retarde le son de 31 ms : le moteur doit tout remettre en face.
        auto cleaner = session.addEffect (*beat, "studioDenoise");
        cleaner->setValue (0, 0.0f);
        session.insertClip (*voice, copiedClicks, "clacs", {});
        beat->getVolumePlugin()->setPan (-1.0f);
        voice->getVolumePlugin()->setPan (1.0f);
        const auto aligned = exported ("aligne");
        juce::AudioBuffer<float> other (1, aligned.getNumSamples());
        other.copyFrom (0, 0, aligned, 1, 0, aligned.getNumSamples());
        const auto leftClick = findFirstAbove (aligned, 0.2f), rightClick = findFirstAbove (other, 0.2f);
        report.check (leftClick > 0 && std::abs (leftClick - rightClick) <= 1 && std::abs (rightClick - findFirstAbove (dry, 0.2f)) <= 1, "anti-bruit : les pistes restent alignees dans l'export",
                      juce::String (leftClick) + " / " + juce::String (rightClick) + " / " + juce::String (findFirstAbove (dry, 0.2f)));

        juce::ReferenceCountedArray<te::Clip> old;
        old.add (voice->getClips().getFirst());
        session.deleteClips (old);
        old.clear();
        beat->getVolumePlugin()->setPan (0.0f);
        voice->getVolumePlugin()->setPan (0.0f);

        // Même essai pour une prise : l'anti-bruit sur la piste de la voix, puis aussi sur le beat.
        session.setLatencyOffsetMs (1000.0 * blockSize / rate);
        session.refreshInputs();
        pump (100);

        for (const bool onBeat : { false, true })
        {
            cleaner->setOn (onBeat);

            if (Session::getEffects (*voice).isEmpty())
                session.addEffect (*voice, "studioDenoise");

            session.setArmed (*voice, true);
            studio.run (0.3);
            session.returnToStart();
            studio.run (0.1);       // la carte son doit avoir le temps de suivre, comme en vrai
            session.toggleRecord();
            studio.run (2.4);
            session.toggleRecord();
            pump (200);

            auto take = dynamic_cast<te::WaveAudioClip*> (voice->getClips().getFirst());
            const auto name = onBeat ? juce::String ("prise alignee avec l'anti-bruit partout") : juce::String ("prise alignee avec l'anti-bruit sur la voix");

            if (take == nullptr)
            {
                report.check (false, name, "pas de prise");
                continue;
            }

            const auto recorded = load (take->getAudioFile().getFile());
            const auto first = findFirstAbove (recorded, 0.2f);
            const auto errorMs = (startOf (take) - offsetOf (take) + first / rate - 1.0) * 1000.0;
            report.check (first >= 0 && std::abs (errorMs) < 1.0, name, "ecart " + text (errorMs) + " ms, " + describe (*voice) + ", clac a " + text (first / rate) + " s, fichier " + take->getAudioFile().getFile().getFileName() + " de " + text (recorded.getNumSamples() / rate) + " s");
            old.add (take);
            session.deleteClips (old);
            old.clear();
        }

        // Allumer et éteindre pendant la lecture ne doit pas l'arrêter.
        session.returnToStart();
        session.togglePlay();
        studio.run (0.5);
        cleaner->setOn (false);
        studio.run (0.3);
        cleaner->setOn (true);
        studio.run (0.3);
        report.check (session.isPlaying() && session.edit->getTransport().getPosition().inSeconds() > 0.7, "allumer un effet pendant la lecture ne la coupe pas",
                      text (session.edit->getTransport().getPosition().inSeconds(), 2) + " s");
        session.togglePlay();

        // Un seul Ctrl+Z, même longtemps après : le moteur ne doit pas ajouter d'étapes invisibles.
        session.createProject (folder, "Annuler");
        voice = session.getTracks()[1];
        auto& um = session.edit->getUndoManager();
        auto chain = [&] { juce::String types; for (auto e : Session::getEffects (*voice)) types << e->info.type << " "; return types.trim(); };
        pump (1000);
        session.addEffect (*voice, "studioDenoise");
        pump (1500);
        report.check (um.getUndoDescriptions().size() == 1, "ajouter un effet : une seule etape a annuler", juce::String (um.getUndoDescriptions().size()));
        const auto stepsBefore = um.getUndoDescriptions().size();
        session.applyPreset (*voice, juce::JSON::parse (R"([{"type":"studioReverb","on":true,"settings":{"mix":20}}])"));
        pump (1500);
        report.check (um.getUndoDescriptions().size() == stepsBefore + 1, "preset incomplet : une seule etape a annuler", juce::String (um.getUndoDescriptions().size() - stepsBefore));
        const auto applied = chain();
        undo();
        report.check (applied == "studioReverb" && chain() == "studioDenoise", "un seul Ctrl+Z retire le preset et rend les anciens effets", applied + " -> " + chain());

        session.addEffect (*voice, "studioReverb");
        const auto first = chain();
        session.moveEffect (*Session::getEffects (*voice)[1], -1);
        const auto swapped = chain();
        undo();
        report.check (swapped == "studioReverb studioDenoise" && chain() == first, "un seul Ctrl+Z remet deux effets dans l'ordre", swapped + " -> " + chain());

        // Le moteur range le fichier du projet un instant après l'arrivée d'un clip, parfois une fois que la personne a déjà fait autre chose.
        {
            const auto stays = session.insertClip (*voice, source, "reste", at (20.0));
            juce::ReferenceCountedArray<te::Clip> doomed;
            doomed.add (session.insertClip (*voice, source, "notes", at (0.0)).get());
            pump (500);
            session.deleteClips (doomed);
            um.beginNewTransaction();
            const auto place = voice->state.indexOf (stays->state);
            voice->state.moveChild (place, place == 0 ? 1 : 0, &um);
        }

        const auto stepsAfter = um.getUndoDescriptions().size();
        undo();
        report.check (voice->getClips().size() == 2, "un seul Ctrl+Z rend le clip, meme si le moteur a range le fichier entre-temps", juce::String (stepsAfter) + " -> " + juce::String (um.getUndoDescriptions().size()) + " etapes");

        session.close();
        studio.engine.getDeviceManager().closeDevices();
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
