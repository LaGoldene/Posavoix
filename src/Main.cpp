// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "MainComponent.h"

int runSelfTest (const juce::File& folder);
int runInterfaceTest (const juce::File& folder);
int runEffectTest (const juce::File& folder);
int runEditTest (const juce::File& folder);
int runPluginTest (const juce::File& folder);
int runOnlineTest (const juce::File& folder);
int runTutorialTest (const juce::File& folder);
int runAudioCheck (const juce::File& folder);

//==============================================================================
namespace
{
    /** Traduction des quelques textes fournis par la bibliothèque JUCE. */
    void installFrenchTranslations()
    {
        const char* text = R"fr(language: French
countries: fr

"Audio device type:" = "Système audio :"
"Output:" = "Sortie :"
"Input:" = "Entrée :"
"Device:" = "Appareil :"
"Sample rate:" = "Fréquence :"
"Audio buffer size:" = "Taille du tampon :"
"Active output channels:" = "Sorties actives :"
"Active input channels:" = "Entrées actives :"
"Control Panel" = "Panneau de la carte son"
"Opens the device's own control panel" = "Ouvre les réglages de la carte son"
"Reset Device" = "Réinitialiser"
"Plays a test tone" = "Joue un son de test"
"Test" = "Tester"
"none" = "aucun"
"Show advanced settings..." = "Réglages avancés…"
"Error when trying to open audio device!" = "Impossible d'ouvrir la carte son !"
"(no audio input channels found)" = "(aucune entrée trouvée)"
"(no audio output channels found)" = "(aucune sortie trouvée)"
"OK" = "OK"
"Cancel" = "Annuler"
"Recording" = "prise"
)fr";
        juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (U (text), false));
    }

    //==============================================================================
    class MainWindow  : public juce::DocumentWindow
    {
    public:
        MainWindow (te::Engine& engine, const juce::File& projectToOpen)
            : juce::DocumentWindow ("Posavoix", theme::panel, allButtons)
        {
            setUsingNativeTitleBar (true);
            main = new MainComponent (engine);
            main->onTitleChanged = [this] (juce::String title) { setName (title + " - Posavoix"); };
            setContentOwned (main, true);
            setResizable (true, false);
            setResizeLimits (1040, 600, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            main->openInitialProject (projectToOpen);
            main->grabKeyboardFocus();
        }

        void closeButtonPressed() override
        {
            main->confirmThen ([] { juce::JUCEApplication::getInstance()->quit(); });
        }

    private:
        MainComponent* main = nullptr;
    };

    //==============================================================================
    class StudioApplication  : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override        { return ProjectInfo::projectName; }
        const juce::String getApplicationVersion() override     { return ProjectInfo::versionString; }
        bool moreThanOneInstanceAllowed() override              { return getCommandLineParameters().contains ("--"); }

        void initialise (const juce::String&) override
        {
            const auto args = getCommandLineParameterArray();

            // Lancé par le studio lui-même pour essayer un plugin à part, sans fenêtre.
            if (args[0] == PluginLibrary::tryOption)
                PluginLibrary::tryPluginAndExit (args[1].unquoted(), juce::File (args[2].unquoted()));

            for (const auto& [option, test] : { std::pair ("--selftest", &runSelfTest), std::pair ("--selftest-ui", &runInterfaceTest),
                                                std::pair ("--selftest-effets", &runEffectTest), std::pair ("--selftest-montage", &runEditTest),
                                                std::pair ("--selftest-plugins", &runPluginTest), std::pair ("--selftest-ligne", &runOnlineTest),
                                                std::pair ("--selftest-tutoriel", &runTutorialTest),
                                                std::pair ("--diagnostic-audio", &runAudioCheck) })
            {
                if (const auto i = args.indexOf (option); i >= 0)
                {
                    const auto folder = juce::File::getCurrentWorkingDirectory()
                                            .getChildFile (args[i + 1].isNotEmpty() ? args[i + 1] : juce::String ("selftest"));

                    juce::MessageManager::callAsync ([this, folder, run = test]
                    {
                        setApplicationReturnValue (run (folder));
                        quit();
                    });
                    return;
                }
            }

            installFrenchTranslations();
            Session::keepOldSettings (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory));
            engine = std::make_unique<te::Engine> (getApplicationName(), std::make_unique<StudioUI>(),
                                                   std::make_unique<StudioBehaviour>());
            openSoundCard (*engine);

            juce::File requested;

            for (auto& a : args)
                if (a.unquoted().endsWithIgnoreCase (Session::fileExtension))
                    requested = juce::File::getCurrentWorkingDirectory().getChildFile (a.unquoted());

            window = std::make_unique<MainWindow> (*engine, requested);
        }

        void shutdown() override
        {
            window.reset();
            engine.reset();
            juce::LocalisedStrings::setCurrentMappings (nullptr);
        }

        void systemRequestedQuit() override
        {
            if (window != nullptr)
                window->closeButtonPressed();
            else
                quit();
        }

        void anotherInstanceStarted (const juce::String&) override
        {
            if (window != nullptr)
                window->toFront (true);
        }

    private:
        std::unique_ptr<te::Engine> engine;
        std::unique_ptr<MainWindow> window;
    };
}

START_JUCE_APPLICATION (StudioApplication)
