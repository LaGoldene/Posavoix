// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
// Test de la bibliothèque en ligne contre le serveur d'essai (serveur/tests/local.mjs), jamais contre la vraie.
#include "TestTools.h"

using namespace test;

int runOnlineTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));
    const auto address = juce::SystemStats::getEnvironmentVariable ("STUDIO_BIBLIOTHEQUE", {});

    if (! address.startsWith ("http://127.0.0.1:"))
    {
        report.check (false, "STUDIO_BIBLIOTHEQUE doit donner l'adresse du serveur d'essai sur ce PC");
        return 1;
    }

    {
        SimulatedStudio studio (folder);
        MainComponent main (studio.engine);
        main.setBounds (0, 0, 1240, 760);
        main.setVisible (true);
        auto& session = main.getSession();
        auto& online = main.getOnlineLibrary();
        auto& settings = studio.engine.getPropertyStorage().getPropertiesFile();

        auto wait = [] (std::function<bool()> done, int ms = 8000)
        {
            const auto began = juce::Time::getMillisecondCounter();

            while (! done() && juce::Time::getMillisecondCounter() - began < (juce::uint32) ms)
                pump (10);

            return done();
        };

        auto snapshot = [&] (juce::Component& c, const juce::String& name)
        {
            pump (120);
            juce::FileOutputStream out (folder.getChildFile (name + ".png"));
            juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), out);
        };

        // Une demande et sa réponse : « ok » ou le message d'erreur.
        auto publish = [&] (OnlineLibrary& from, const Preset& p, const juce::String& author, const juce::String& category)
        {
            juce::String answer;
            from.publish (p, author, category, [&] (juce::Result r, juce::String) { answer = r.wasOk() ? "ok" : r.getErrorMessage(); });
            wait ([&] { return answer.isNotEmpty(); });
            return answer;
        };

        // Un autre visiteur, sans passer par le studio.
        auto reportAs = [&] (const juce::String& id, const juce::String& ip)
        {
            int status = 0;
            auto stream = juce::URL (address + "/v1/presets/" + id + "/report").withPOSTData (R"({"reason":"essai"})")
                              .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withExtraHeaders ("x-essai-ip: " + ip).withStatusCode (&status));
            return stream != nullptr && status == 200;
        };

        report.check (session.createProject (folder, "Essai en ligne").wasOk(), "creation du projet");
        session.presets.folder = folder.getChildFile ("Presets");
        auto voice = session.getTracks()[0];
        main.getArrange().selectTrack (voice);
        main.showEffects (true);
        const auto& factory = PresetLibrary::getFactoryPresets();

        report.log ("-- Bibliotheque vide");
        auto choose = [&] (const juce::String& text)
        {
            const auto menu = main.getEffects().makePresetMenu();

            for (juce::PopupMenu::MenuItemIterator i (menu); i.next();)
                if (i.getItem().text.startsWith (text))
                    return i.getItem().isEnabled && i.getItem().action ? (i.getItem().action(), true) : false;

            return false;
        };

        report.check (! choose (U ("Partager en ligne")), "rien a partager sur une piste sans effet");
        report.check (choose (U ("Bibliothèque en ligne")), "le menu Presets ouvre la bibliotheque");
        auto& window = main.showLibrary();
        auto& view = window.getView();
        report.check (wait ([&] { return ! view.isLoading(); }) && view.getNumPresets() == 0, "la fenetre s'ouvre, liste vide");
        snapshot (view, "1-vide");
        view.showTab (LibraryView::Tab::mine);
        report.check (wait ([&] { return ! view.isLoading(); }) && view.getNumPresets() == 0 && settings.getValue ("bibliothequeCle").isEmpty(), "regarder ne cree pas de cle");
        snapshot (view, "2-les-miens-vide");

        report.log ("-- Partager");
        session.applyPreset (*voice, factory[2].effects);
        pump (100);
        report.check (choose (U ("Partager en ligne")), "le menu Presets partage les effets de la piste");
        pump (100);
        auto dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        auto form = dialog != nullptr ? dynamic_cast<PublishView*> (dialog->getContentComponent()) : nullptr;
        report.check (form != nullptr, "la fenetre de partage s'ouvre");

        if (form == nullptr)
            return 1;

        form->publish();
        report.check (form->error.getText().isNotEmpty(), "sans pseudo : refuse, avec une explication", form->error.getText());
        snapshot (*form, "3-partager");
        form->name.setText (U ("Voix d'été & 100 % « rap »"));
        form->author.setText (U ("Léa"));
        form->description.setText (U ("Viens sur www.exemple.com"));
        form->category.setSelectedId (1);
        form->publish();
        report.check (wait ([&] { return form->error.getText().isNotEmpty(); }) && form->error.getText().contains ("liens"), "le refus du serveur s'affiche dans la fenetre", form->error.getText());
        form->description.setText (U ("Pour une voix grave, œuvre calme"));
        form->publish();
        report.check (wait ([&] { return view.getNumPresets() == 1 && ! view.isLoading(); }) && juce::Component::getCurrentlyModalComponent() == nullptr,
                      "partage : la fenetre se ferme et le preset est dans Les miens", view.getMessage());

        const auto storedKey = settings.getValue ("bibliothequeCle");
        report.check (storedKey.isNotEmpty() && folder.getChildFile ("reglages.xml").loadFileAsString().contains (storedKey), "la cle est rangee sur ce PC");
        report.check (online.getAuthor() == U ("Léa"), "le pseudo est retenu");
        juce::MemoryOutputStream raw;
        juce::Base64::convertFromBase64 (raw, storedKey);
        report.check (raw.getDataSize() > 100, "la cle est chiffree par Windows", juce::String (raw.getDataSize()) + " octets au lieu de 32");

        report.log ("-- Chercher et essayer");
        Preset plugin { "Avec plugin", "Demande un plugin", juce::JSON::parse (R"([{"type":"vst3","on":true,"name":"Plugin Introuvable","maker":"X","id":"VST3-x-1-2","state":"4.AAAA"},{"type":"studioReverb","on":true,"settings":{"mix":20}}])"), {} };
        report.check (publish (online, { U ("Grande église"), "Beaucoup d'espace", factory[4].effects, {} }, U ("Léa"), "special") == "ok"
                        && publish (online, plugin, U ("Léa"), "chant") == "ok", "deux autres presets");
        view.showTab (LibraryView::Tab::popular);
        wait ([&] { return ! view.isLoading(); });
        report.check (view.getNumPresets() == 3, "trois presets dans la liste");
        view.searchBox.setText (U ("ÉTÉ"));
        report.check (wait ([&] { return view.getNumPresets() == 1 && ! view.isLoading(); }) && view.getPreset (0).name == U ("Voix d'été & 100 % « rap »"), "chercher sans se soucier des accents ni des majuscules",
                      view.getNumPresets() > 0 ? view.getPreset (0).name : juce::String());
        view.searchBox.setText (U ("100 % «"));
        report.check (wait ([&] { return ! view.isLoading(); }) && (pump (500), wait ([&] { return ! view.isLoading(); })) && view.getNumPresets() == 1, "les signes speciaux ne cassent pas la recherche");
        view.searchBox.setText ({});
        view.categoryBox.setSelectedId (6);
        report.check (wait ([&] { return view.getNumPresets() == 1 && view.getPreset (0).category == "special" && ! view.isLoading(); }), "filtre par categorie");
        view.searchBox.setText ("zzzz");
        pump (450);
        wait ([&] { return ! view.isLoading(); });
        report.check (view.getNumPresets() == 0, "rien trouve");
        snapshot (view, "4-rien");
        view.searchBox.setText ({});
        view.categoryBox.setSelectedId (1);
        wait ([&] { return view.getNumPresets() == 3 && ! view.isLoading(); });

        auto select = [&] (const juce::String& name)
        {
            for (int i = 0; i < view.getNumPresets(); ++i)
                if (view.getPreset (i).name == name)
                    return view.list.selectRow (i), true;

            return false;
        };

        while (! Session::getChain (*voice).isEmpty())
            session.removeEffect (*Session::getChain (*voice)[0]);

        select (U ("Voix d'été & 100 % « rap »"));
        snapshot (view, "5-liste");
        view.trySelected();
        view.trySelected();         // double clic : le preset ne doit être appliqué qu'une fois, sinon Ctrl+Z semble ne rien faire
        report.check (wait ([&] { return Session::getChain (*voice).size() == factory[2].effects.size(); }), "Essayer applique le preset sur la piste choisie", juce::String (Session::getChain (*voice).size()) + " effets");
        report.check (juce::JSON::toString (Session::getTrackEffects (*voice)["x"]).isNotEmpty() && Session::getEffects (*voice)[0]->info.type == "studioAutotune", "les effets sont dans l'ordre");
        report.check (window.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)) && Session::getChain (*voice).isEmpty(), "Ctrl+Z dans la bibliotheque annule l'essai, meme apres un double clic");
        view.keepSelected();
        report.check (wait ([&] { return session.presets.getSaved().size() == 1; }), "Garder range le preset sur ce PC", view.getMessage());
        view.keepSelected();
        pump (100);
        report.check (session.presets.getSaved().size() == 1, "le garder deux fois ne le range qu'une fois");
        report.check (window.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)) && session.isPlaying(), "Espace lance la lecture depuis la bibliotheque");
        window.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));

        report.log ("-- Preset avec un plugin");
        select ("Avec plugin");
        view.trySelected();
        wait ([] { return juce::Component::getCurrentlyModalComponent() != nullptr; });
        auto warning = juce::Component::getCurrentlyModalComponent();
        report.check (warning != nullptr && Session::getChain (*voice).isEmpty(), "le studio previent avant de donner les reglages a un plugin");

        if (warning != nullptr)
        {
            snapshot (*warning, "6-plugin");
            warning->exitModalState (0);
            pump (100);
            report.check (Session::getChain (*voice).isEmpty(), "Annuler n'applique rien");
            view.trySelected();
            wait ([] { return juce::Component::getCurrentlyModalComponent() != nullptr; });

            if (auto again = juce::Component::getCurrentlyModalComponent())
                again->exitModalState (1);

            wait ([&] { return ! Session::getChain (*voice).isEmpty(); });
            report.check (Session::getChain (*voice).size() == 1 && view.getMessage().contains ("Plugin Introuvable"), "Continuer applique le reste et dit ce qui manque", view.getMessage());
        }

        report.log ("-- Un autre PC");
        juce::PropertiesFile::Options o;
        o.millisecondsBeforeSaving = -1;
        juce::PropertiesFile otherSettings (folder.getChildFile ("autre-pc.xml"), o);
        {
            OnlineLibrary other (otherSettings);
            report.check (publish (other, { "Copie", {}, factory[0].effects, {} }, "lea", "rap").contains (U ("déjà pris")), "un pseudo deja pris est refuse");
            report.check (publish (other, { "Autre", {}, factory[0].effects, {} }, "Max", "rap") == "ok", "un autre pseudo marche");
            juce::String answer;
            other.remove (view.getPreset (0).id, [&] (juce::Result r) { answer = r.wasOk() ? "ok" : r.getErrorMessage(); });
            wait ([&] { return answer.isNotEmpty(); });
            report.check (answer.contains (U ("pas à toi")), "impossible de supprimer le preset d'un autre", answer);
        }

        report.log ("-- Signaler, masquer, supprimer");
        view.showTab (LibraryView::Tab::recent);
        wait ([&] { return ! view.isLoading(); });
        report.check (view.getNumPresets() == 4 && view.getPreset (0).name == "Autre", "Recents : le dernier publie en premier");
        select (U ("Grande église"));
        const auto church = view.getPreset (view.list.getSelectedRow()).id;
        view.reportSelected();
        pump (100);
        auto question = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
        report.check (question != nullptr, "Signaler demande la raison");

        if (question != nullptr)
        {
            question->getTextEditor ("nom")->setText ("essai");
            question->exitModalState (1);
            report.check (wait ([&] { return view.getMessage().contains (U ("signalé")); }), "le signalement part", view.getMessage());
        }

        report.check (reportAs (church, "9.0.0.1") && reportAs (church, "9.0.0.2"), "deux autres personnes le signalent");
        view.refresh();
        wait ([&] { return ! view.isLoading(); });
        report.check (view.getNumPresets() == 3, "au troisieme signalement il disparait de la liste");
        view.showTab (LibraryView::Tab::mine);
        wait ([&] { return ! view.isLoading(); });
        report.check (view.getNumPresets() == 3 && select (U ("Grande église")) && view.getPreset (view.list.getSelectedRow()).hidden, "son auteur le voit encore, marque masque");
        snapshot (view, "7-les-miens");
        view.removeSelected();
        pump (100);

        if (auto sure = juce::Component::getCurrentlyModalComponent())
            sure->exitModalState (1);

        report.check (wait ([&] { return view.getNumPresets() == 2 && ! view.isLoading(); }), "supprimer le sien, apres confirmation", view.getMessage());

        report.log ("-- Pannes");
        const auto goodAddress = online.address;
        auto openWith = [&] (const juce::String& newAddress, juce::uint32& ms)
        {
            juce::String answer;
            const auto began = juce::Time::getMillisecondCounter();
            online.address = newAddress;
            online.search ({}, {}, false, 0, [&] (juce::Result r, OnlineLibrary::Page) { answer = r.wasOk() ? "ok" : r.getErrorMessage(); });
            wait ([&] { return answer.isNotEmpty(); }, 20000);
            ms = juce::Time::getMillisecondCounter() - began;
            online.address = goodAddress;
            return answer;
        };

        juce::uint32 ms = 0;
        const auto offline = openWith ("http://127.0.0.1:9", ms);
        report.check (offline.contains ("connexion internet"), "serveur absent : message clair", offline + " (" + juce::String (ms) + " ms)");
        const auto closed = openWith ({}, ms);
        report.check (closed.contains ("pas encore ouverte"), "pas d'adresse : message clair", closed);
        report.check (openWith ("http://exemple.invalid", ms).contains ("pas encore ouverte"), "une adresse sans https est refusee");

        // Un serveur qui accepte la connexion mais ne répond jamais, puis un autre qui répond n'importe quoi.
        juce::StreamingSocket listener;
        listener.createListener (0, "127.0.0.1");
        online.address = "http://127.0.0.1:" + juce::String (listener.getBoundPort());
        view.showTab (LibraryView::Tab::popular);
        std::unique_ptr<juce::StreamingSocket> visitor (listener.waitForNextConnection());
        char buffer[4096];
        visitor->read (buffer, sizeof (buffer), false);
        const juce::String nonsense ("HTTP/1.1 200 OK\r\nContent-Length: 200000\r\nConnection: close\r\n\r\n" + juce::String::repeatedString ("[", 200000));
        visitor->write (nonsense.toRawUTF8(), (int) nonsense.getNumBytesAsUTF8());
        visitor.reset();
        report.check (wait ([&] { return ! view.isLoading(); }) && view.getNumPresets() == 0, "reponse piegee : refusee sans planter");
        snapshot (view, "8-panne");

        {
            juce::PropertiesFile spare (folder.getChildFile ("trois.xml"), o);
            auto slow = std::make_unique<OnlineLibrary> (spare);
            slow->address = online.address;
            bool called = false;
            slow->search ({}, {}, false, 0, [&] (juce::Result, OnlineLibrary::Page) { called = true; });
            visitor.reset (listener.waitForNextConnection());
            pump (200);
            const auto began = juce::Time::getMillisecondCounter();
            slow.reset();
            const auto took = juce::Time::getMillisecondCounter() - began;
            pump (100);
            report.check (took < 1500 && ! called, "quitter pendant une demande sans reponse n'attend pas", juce::String (took) + " ms");
        }

        online.address = goodAddress;
        view.showTab (LibraryView::Tab::popular);
        report.check (wait ([&] { return view.getNumPresets() == 3 && ! view.isLoading(); }), "la bibliotheque revient quand le serveur revient");
        window.setSize (560, 400);
        snapshot (view, "9-petite");
        window.closeButtonPressed();
        report.check (! window.isVisible() && main.isVisible(), "fermer la bibliotheque ne ferme pas le studio");
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
