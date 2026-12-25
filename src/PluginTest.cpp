// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test des presets et des plugins VST3 : Posavoix.exe --selftest-plugins <dossier>
// Les plugins d'essai (tests/plugins-essai) doivent être dans « plugins-essai » à côté du dossier :
// « normaux » contient Essai Gain et Essai Plante, « lent » contient Essai Lent.
#include "TestTools.h"

using namespace test;

namespace
{
    juce::StringArray describe (const te::AudioTrack& track)
    {
        juce::StringArray names;

        for (auto p : Session::getChain (track))
            names.add (p->getName() + (Session::isEffectOn (*p) ? "" : " (off)"));

        return names;
    }

    juce::AudioProcessorParameter* gainOf (te::Plugin* p)
    {
        auto external = dynamic_cast<te::ExternalPlugin*> (p);
        auto instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;
        return instance != nullptr ? instance->getParameters().getFirst() : nullptr;
    }

    PluginLibrary::Result scanAndWait (Session& s, const juce::File& folder, int cancelAfterMs = -1)
    {
        std::optional<PluginLibrary::Result> result;
        s.plugins.startScan (juce::FileSearchPath (folder.getFullPathName().quoted()), [&] (PluginLibrary::Result r) { result = r; });
        const auto began = juce::Time::getMillisecondCounter();

        while (! result && juce::Time::getMillisecondCounter() - began < 40000)
        {
            pump (20);

            if (cancelAfterMs >= 0 && juce::Time::getMillisecondCounter() - began > (juce::uint32) cancelAfterMs)
                s.plugins.cancelScan();
        }

        return result.value_or (PluginLibrary::Result { -1, -1, {}, false });
    }
}

//==============================================================================
int runPluginTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    // Le moteur explique ici ce qui se passe pendant la recherche de plugins.
    juce::FileLogger log (folder.getChildFile ("journal.txt"), {});
    juce::Logger::setCurrentLogger (&log);
    const juce::ScopeGuard noLog { [] { juce::Logger::setCurrentLogger (nullptr); } };

    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        session.presets.folder = folder.getChildFile ("Presets");
        session.createProject (folder, "Plugins");
        auto beat = session.getTracks()[0], voice = session.getTracks()[1];
        auto& um = session.edit->getUndoManager();

        //======================================================================
        report.log ("-- Presets fournis");
        {
            juce::StringArray wrong, loudness;
            const auto speech = load (folder.getSiblingFile ("selftest-voix.wav"));

            for (auto& preset : PresetLibrary::getFactoryPresets())
            {
                const auto list = preset.effects.getArray();

                if (list == nullptr || list->isEmpty())
                {
                    wrong.add (preset.name + " vide");
                    continue;
                }

                for (auto& e : *list)
                {
                    const auto info = findEffectType (e["type"].toString());
                    const auto settings = e["settings"].getDynamicObject();

                    if (info == nullptr || settings == nullptr)
                    {
                        wrong.add (preset.name + " : " + e["type"].toString());
                        continue;
                    }

                    for (auto& s : settings->getProperties())
                    {
                        const auto p = std::find_if (info->params.begin(), info->params.end(), [&] (auto& x) { return x.id == s.name.toString(); });

                        if (p == info->params.end() || (float) s.value < p->minimum || (float) s.value > p->maximum)
                            wrong.add (preset.name + " : " + s.name.toString());
                    }
                }

                if (! session.applyPreset (*voice, preset.effects).isEmpty() || Session::getChain (*voice).size() != list->size())
                    wrong.add (preset.name + " mal applique");

                // Le volume doit rester proche de celui de la voix d'origine, sans saturer.
                if (speech.getNumSamples() > 0)
                {
                    juce::AudioBuffer<float> b (2, speech.getNumSamples());
                    b.copyFrom (0, 0, speech, 0, 0, speech.getNumSamples());
                    b.copyFrom (1, 0, speech, 0, 0, speech.getNumSamples());
                    b.applyGain (0.5f / speech.getMagnitude (0, speech.getNumSamples()));
                    const auto before = b.getRMSLevel (0, 0, b.getNumSamples());

                    for (auto effect : Session::getEffects (*voice))
                    {
                        effect->baseClassInitialise ({ {}, 48000.0, 512 });

                        for (int done = 0; done < b.getNumSamples(); done += 512)
                        {
                            const auto num = juce::jmin (512, b.getNumSamples() - done);
                            effect->applyToBuffer ({ &b, juce::AudioChannelSet::stereo(), done, num, nullptr, 0.0,
                                                     { te::TimePosition::fromSamples (done, 48000.0), te::TimeDuration::fromSamples (num, 48000.0) }, true, false, false, false });
                        }

                        effect->baseClassDeinitialise();
                    }

                    const auto change = juce::Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples()) / before);
                    const auto peak = b.getMagnitude (0, b.getNumSamples());
                    loudness.add (preset.name + " " + juce::String (change, 1) + " dB, crete " + juce::String (peak, 2));

                    if (std::abs (change) > 7.0f || peak > 1.0f)
                        wrong.add (preset.name + " : volume");
                }
            }

            report.check (wrong.isEmpty(), "les " + juce::String ((int) PresetLibrary::getFactoryPresets().size()) + " presets fournis sont valides", wrong.joinIntoString (", "));
            report.log ("       " + loudness.joinIntoString (" | "));
        }

        //======================================================================
        report.log ("-- Presets enregistres");
        {
            session.applyPreset (*voice, PresetLibrary::getFactoryPresets()[2].effects);
            auto tune = Session::getEffects (*voice)[0];
            tune->setValue (0, 9.0f);
            tune->setValue (1, 2.0f);
            session.applyPreset (*voice, PresetLibrary::getFactoryPresets()[3].effects);
            tune = Session::getEffects (*voice)[0];
            report.check (tune->getValue (0) == 9.0f && tune->getValue (1) == 2.0f && tune->getValue (2) == 0.0f, "changer de preset garde la tonalite de l'autotune");

            um.beginNewTransaction();
            Session::getEffects (*voice)[1]->setValue (0, 222.0f);
            Session::getEffects (*voice)[2]->setOn (false);
            const auto expected = juce::JSON::toString (Session::getTrackEffects (*voice));
            const auto names = describe (*voice);
            report.check (session.presets.save (U ("Été : ma voix / n°1 ?"), Session::getTrackEffects (*voice)).wasOk(), "enregistrer un preset, meme avec un nom difficile");
            const auto saved = session.presets.getSaved();
            report.check (saved.size() == 1 && saved[0].name == U ("Été : ma voix / n°1 ?") && saved[0].file.isAChildOf (session.presets.folder), "il apparait dans la liste avec son vrai nom",
                          saved.empty() ? juce::String() : saved[0].file.getFileName());

            session.applyPreset (*beat, PresetLibrary::getFactoryPresets()[0].effects);
            const auto beatBefore = juce::JSON::toString (Session::getTrackEffects (*beat));
            session.applyPreset (*beat, saved[0].effects);
            report.check (juce::JSON::toString (Session::getTrackEffects (*beat)) == expected && describe (*beat) == names, "applique sur une autre piste : memes effets, memes reglages",
                          describe (*beat).joinIntoString (", "));
            um.undo();
            report.check (juce::JSON::toString (Session::getTrackEffects (*beat)) == beatBefore, "un seul Ctrl+Z remet les anciens effets");
            um.redo();
            report.check (juce::JSON::toString (Session::getTrackEffects (*beat)) == expected, "Ctrl+Y remet le preset");

            // Recevoir le preset de quelqu'un d'autre.
            const auto received = folder.getChildFile ("recu").getChildFile ("autre-nom.studiopreset");
            received.getParentDirectory().createDirectory();
            saved[0].file.copyFileTo (received);
            Preset p;
            session.presets.importFile (received, p);
            report.check (session.presets.getSaved().size() == 1 && p.name == saved[0].name, "importer deux fois le meme preset ne le double pas");
            received.replaceWithText (received.loadFileAsString().replace ("222", "111"));
            session.presets.importFile (received, p);
            report.check (session.presets.getSaved().size() == 2 && p.name.endsWith (" 2"), "un preset different avec le meme nom recoit un numero", p.name);
            report.check (session.presets.rename (p, saved[0].name).failed() && session.presets.rename (p, "Refrain").wasOk() && session.presets.exists ("Refrain")
                            && session.presets.getSaved().size() == 2, "renommer, sans ecraser un autre preset");
            report.check (session.presets.save ("  ", Session::getTrackEffects (*voice)).failed(), "un nom vide est refuse");
            session.presets.save ("..\\..\\dehors", Session::getTrackEffects (*voice));
            report.check (session.presets.getSaved().size() == 3 && ! folder.getSiblingFile ("dehors.studiopreset").exists() && ! folder.getChildFile ("dehors.studiopreset").exists(),
                          "un nom piege reste dans le dossier des presets");

            // Fichiers abimes ou piegés.
            const auto bad = folder.getChildFile ("recu").getChildFile ("mauvais.studiopreset");
            juce::StringArray accepted;

            for (auto text : { "", "bonjour", "{}", "[1,2,3]", R"({"format":"studio-musique-preset","version":1,"name":"x"})",
                               R"({"format":"studio-musique-preset","version":1,"name":"x","effects":[]})", R"({"format":"studio-musique-preset","version":1,"name":"x","effects":[5]})",
                               R"({"format":"studio-musique-preset","version":99,"name":"x","effects":[{"type":"studioEq"}]})", R"({"format":"autre","effects":[{"type":"studioEq"}]})" })
            {
                bad.replaceWithText (text);

                if (PresetLibrary::read (bad, p).wasOk())
                    accepted.add (text);
            }

            report.check (accepted.isEmpty(), "les fichiers abimes sont refuses", accepted.joinIntoString (" "));

            bad.replaceWithText (R"({"format":"studio-musique-preset","version":1,"name":"x","effects":[
                {"type":"studioReverb","settings":{"decay":999999,"mix":-50,"tone":"abc","inconnu":3}}, {"type":"effetDuFutur"}, {"type":"studioEq","settings":7} ]})");
            const bool readable = PresetLibrary::read (bad, p).wasOk();
            bad.replaceWithText (juce::String::repeatedString ("[", 400000));
            report.check (PresetLibrary::read (bad, p).failed(), "fichier piege (400 000 crochets) : refuse sans planter");
            juce::var json;
            report.check (PresetLibrary::parse (R"({"a":"[[[[[[[[[[[[[[[[[[[[\\\"[[","b":[1]})", json).wasOk() && (int) json["b"][0] == 1, "des crochets dans un texte ne genent pas");
            const auto missing = session.applyPreset (*beat, p.effects);
            const auto effects = Session::getEffects (*beat);
            report.check (readable && missing == juce::StringArray ("effetDuFutur") && effects.size() == 2 && effects[0]->getValue (0) == 10.0f && effects[0]->getValue (3) == 0.0f
                            && std::abs (effects[0]->getValue (2) - 6500.0f) < 1.0f, "valeurs impossibles bornees, effet inconnu signale",
                          "duree " + juce::String (effects[0]->getValue (0)) + " s, melange " + juce::String (effects[0]->getValue (3)) + " %");
        }

        //======================================================================
        report.log ("-- Plugins VST3");
        const auto samples = folder.getSiblingFile ("plugins-essai");

        if (! samples.getChildFile ("normaux").isDirectory())
        {
            report.check (false, "plugins d'essai introuvables", samples.getFullPathName());
        }
        else
        {
            const auto stopped = scanAndWait (session, samples.getChildFile ("lent"), 700);
            report.check (stopped.cancelled && stopped.numFound == 0 && session.plugins.getRefused().isEmpty(), "arreter la recherche ne met pas le plugin de cote",
                          "arretee " + juce::String ((int) stopped.cancelled) + ", trouves " + juce::String (stopped.numFound) + ", refuses " + session.plugins.getRefused().joinIntoString (","));

            const auto began = juce::Time::getMillisecondCounter();
            const auto found = scanAndWait (session, samples.getChildFile ("normaux"));
            report.check (found.numFound == 1 && found.numNew == 1 && found.refused == juce::StringArray ("Essai Plante"), "un plugin qui plante est mis de cote, l'autre est trouve",
                          juce::String (found.numFound) + " trouve, refuse : " + found.refused.joinIntoString (", "));
            const auto took = juce::Time::getMillisecondCounter() - began;
            report.check (took < 10000, "un plugin qui plante ne fait pas attendre", juce::String (took) + " ms pour deux plugins");
            const auto again = scanAndWait (session, samples.getChildFile ("normaux"));
            report.check (again.numNew == 0 && again.refused.isEmpty() && again.numFound == 1, "deuxieme recherche : rien de nouveau");

            if (const auto known = session.plugins.getEffects(); known.size() == 1)
            {
                for (auto t : { beat, voice })
                    for (auto p : Session::getChain (*t))
                        session.removeEffect (*p);

                const auto clicks = folder.getChildFile ("clacs.wav");
                writeWav (clicks, makeClicks (5));
                juce::File inProject;
                Session::copyAudioIntoFolder (clicks, session.getAudioFolder(), inProject);
                session.insertClip (*voice, inProject, "clacs", {});

                auto measure = [&] (const juce::String& name)
                {
                    const auto f = folder.getChildFile (name + ".wav");
                    exportAndWait (session, f);
                    const auto b = load (f);
                    const auto first = findFirstAbove (b, 0.5f * b.getMagnitude (0, b.getNumSamples()));     // la moitié du pic, quel que soit le volume
                    return std::pair (first, b.getMagnitude (juce::jmax (0, first), juce::jmin (400, b.getNumSamples() - juce::jmax (0, first))));
                };

                const auto plain = measure ("sans-plugin");
                auto plugin = session.addPlugin (*voice, known[0]);
                report.check (plugin != nullptr && gainOf (plugin) != nullptr, "le plugin s'ouvre sur la piste", describe (*voice).joinIntoString (", "));

                if (plugin != nullptr && gainOf (plugin) != nullptr)
                {
                    const auto with = measure ("avec-plugin");
                    report.check (std::abs (with.first - plain.first) <= 1 && std::abs (with.second / plain.second - 0.5f) < 0.01f, "il traite le son, et son retard est corrige",
                                  "volume x" + juce::String (with.second / plain.second, 3) + ", ecart " + juce::String (with.first - plain.first) + " echantillon(s)");

                    um.beginNewTransaction();
                    Session::setEffectOn (*plugin, false);
                    const auto off = measure ("plugin-eteint");
                    report.check (std::abs (off.first - plain.first) <= 1 && std::abs (off.second / plain.second - 1.0f) < 0.01f, "eteint, le son passe intact et reste cale");
                    um.undo();
                    report.check (Session::isEffectOn (*plugin), "Ctrl+Z le rallume");

                    std::unique_ptr<juce::Component> editor (plugin->createEditor());
                    report.check (editor != nullptr && editor->getWidth() > 50, "sa fenetre de reglages existe", editor != nullptr ? editor->getBounds().toString() : juce::String());
                    editor.reset();

                    session.save();
                    pump (300);
                    const bool cleanBefore = ! session.hasUnsavedChanges();
                    gainOf (plugin)->setValueNotifyingHost (0.75f);     // de 0 a 2 : volume x1,5
                    studio.run (0.3);
                    pump (1500);
                    report.check (cleanBefore && session.hasUnsavedChanges(), "tourner un bouton du plugin marque le projet a enregistrer");

                    // Enlever puis annuler : le plugin revient avec ses reglages.
                    session.removeEffect (*plugin);
                    const auto empty = Session::getChain (*voice).size();
                    um.undo();
                    pump (100);
                    auto back = Session::getChain (*voice).getFirst();
                    report.check (empty == 0 && gainOf (back) != nullptr && std::abs (gainOf (back)->getValue() - 0.75f) < 0.001f, "enleve puis Ctrl+Z : il revient avec ses reglages");

                    // Preset qui contient un plugin.
                    session.presets.save ("Avec VST3", Session::getTrackEffects (*voice));
                    Preset p;
                    const auto file = session.presets.folder.getChildFile ("Avec VST3.studiopreset");
                    const bool read = PresetLibrary::read (file, p).wasOk();
                    const auto missing = session.applyPreset (*beat, p.effects);
                    const auto copy = Session::getChain (*beat).getFirst();
                    report.check (read && missing.isEmpty() && copy != back && gainOf (copy) != nullptr && std::abs (gainOf (copy)->getValue() - 0.75f) < 0.001f,
                                  "un preset retient les reglages du plugin");

                    // Le même preset chez quelqu'un qui n'a pas ce plugin.
                    const auto id = p.effects[0]["id"].toString();
                    const auto otherPath = juce::JSON::parse (juce::JSON::toString (p.effects).replace (id, "VST3-Essai Gain-1-2"));
                    report.check (session.applyPreset (*beat, otherPath).isEmpty() && gainOf (Session::getChain (*beat).getFirst()) != nullptr, "plugin installe dans un autre dossier : retrouve par son nom");
                    const auto elsewhere = juce::JSON::parse (juce::JSON::toString (otherPath).replace ("Essai Gain", "Super Reverb"));
                    const auto before = describe (*beat);
                    const auto absent = session.applyPreset (*beat, elsewhere);
                    report.check (absent == juce::StringArray ("Super Reverb") && describe (*beat) == before, "plugin absent : on le dit, et la piste n'est pas videe", absent.joinIntoString (", "));

                    // Enregistrer, fermer, rouvrir.
                    session.save();
                    const auto project = session.getProjectFile();
                    session.openProject (project);
                    beat = session.getTracks()[0];
                    voice = session.getTracks()[1];
                    const auto reopened = Session::getChain (*voice).getFirst();
                    report.check (gainOf (reopened) != nullptr && std::abs (gainOf (reopened)->getValue() - 0.75f) < 0.001f, "projet rouvert : plugin et reglages retrouves");
                    bool marked = false;

                    for (int i = 0; i < 25; ++i)
                    {
                        pump (100);
                        marked = marked || session.hasUnsavedChanges();
                    }

                    report.check (! marked, "un projet juste rouvert n'est pas marque modifie, meme avec un plugin");

                    // Plugin desinstalle : le projet s'ouvre quand meme et garde ses reglages.
                    session.save();
                    session.close();
                    studio.engine.getPluginManager().knownPluginList.clear();
                    const bool opened = session.openProject (project).wasOk();
                    const auto lost = Session::getChain (*session.getTracks()[1]).getFirst();
                    const auto lostExport = measure ("plugin-absent");
                    report.check (opened && lost != nullptr && gainOf (lost) == nullptr && lostExport.first >= 0, "plugin desinstalle : le projet s'ouvre et s'exporte quand meme");
                    session.save();
                    scanAndWait (session, samples.getChildFile ("normaux"));
                    session.openProject (project);
                    const auto returned = Session::getChain (*session.getTracks()[1]).getFirst();
                    report.check (gainOf (returned) != nullptr && std::abs (gainOf (returned)->getValue() - 0.75f) < 0.001f, "plugin reinstalle : ses reglages reviennent",
                                  gainOf (returned) != nullptr ? juce::String (gainOf (returned)->getValue(), 3) : juce::String ("absent"));
                }
            }
        }

        session.close();
        pump (200);
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
