// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Plugins.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void keepAboveStudio (juce::Component& window, juce::Component* studio)
{
    theme::darkenTitleBar (window);

    if (studio != nullptr && studio->getPeer() != nullptr && window.getPeer() != nullptr)
        SetWindowLongPtrW ((HWND) window.getPeer()->getNativeHandle(), GWLP_HWNDPARENT, (LONG_PTR) studio->getPeer()->getNativeHandle());
}

namespace
{
    //==============================================================================
    class PluginWindow  : public juce::DocumentWindow
    {
    public:
        PluginWindow (te::Plugin& p, std::unique_ptr<juce::Component> e, juce::Component* owner)
            : juce::DocumentWindow (p.getName(), theme::panel, juce::DocumentWindow::closeButton), plugin (p), editor (std::move (e)), main (owner)
        {
            setUsingNativeTitleBar (true);

            if (auto track = plugin.getOwnerTrack())
                setName (plugin.getName() + U (" – ") + track->getName());

            if (auto content = dynamic_cast<te::Plugin::EditorComponent*> (editor.get()))
                setResizable (content->allowWindowResizing(), false);

            setContentNonOwned (editor.get(), true);
            const auto place = plugin.windowState->choosePositionForPluginWindow();
            setTopLeftPosition (place);
            setBoundsConstrained (getBounds());
            setVisible (true);

            keepAboveStudio (*this, main);

            ready = true;
        }

        ~PluginWindow() override
        {
            ready = false;
            plugin.edit.flushPluginStateIfNeeded (plugin);
            clearContentComponent();
            editor.reset();
        }

        void closeButtonPressed() override      { plugin.windowState->closeWindowExplicitly(); }

        void moved() override
        {
            if (ready)
                plugin.windowState->lastWindowBounds = getBounds();
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            // Lecture et retour au début marchent aussi pendant qu'on règle un plugin.
            if (main != nullptr && (key == juce::KeyPress::spaceKey || key == juce::KeyPress::homeKey))
                return main->keyPressed (key);

            return false;
        }

    private:
        te::Plugin& plugin;
        std::unique_ptr<juce::Component> editor;
        juce::Component::SafePointer<juce::Component> main;
        bool ready = false;
    };

    constexpr const char* vst3 = "VST3";
}

//==============================================================================
void StudioUI::warn (const juce::String& text)
{
    TRACKTION_LOG (text);

    // Une prise arrêtée par un disque plein est déjà expliquée en français, voir Session::TakeEnd.
    if (onWarning && ! text.containsIgnoreCase ("disk space"))
        onWarning (text);
}

std::unique_ptr<juce::Component> StudioUI::createPluginWindow (te::PluginWindowState& state)
{
    auto window = dynamic_cast<te::Plugin::WindowState*> (&state);
    auto external = window != nullptr ? dynamic_cast<te::ExternalPlugin*> (&window->plugin) : nullptr;
    auto instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;

    if (instance == nullptr)
        return {};

    std::unique_ptr<juce::Component> editor (external->createEditor());

    if (editor == nullptr)      // un plugin sans interface : on montre ses réglages en liste
        editor = std::make_unique<juce::GenericAudioProcessorEditor> (*instance);

    return std::make_unique<PluginWindow> (*external, std::move (editor), mainWindow.getComponent());
}

//==============================================================================
void PluginLibrary::tryPluginAndExit (const juce::String& plugin, const juce::File& answer)
{
    // Un plantage doit fermer ce programme tout de suite, sans fenêtre d'erreur de Windows.
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter ([] (EXCEPTION_POINTERS*) -> LONG { TerminateProcess (GetCurrentProcess(), 1); return EXCEPTION_EXECUTE_HANDLER; });

    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat().findAllTypesForFile (found, plugin);

    juce::XmlElement xml ("PLUGINS");

    for (auto d : found)
        xml.addChildElement (d->createXml().release());

    const bool written = xml.writeTo (answer);
    TerminateProcess (GetCurrentProcess(), written ? 0 : 1);    // certains plugins plantent en se fermant : on ne leur en laisse pas l'occasion
    std::abort();
}

/** Essaie chaque plugin dans un programme séparé, arrêté s'il plante ou reste bloqué. */
struct PluginLibrary::Scanner  : public juce::KnownPluginList::CustomScanner
{
    explicit Scanner (PluginLibrary& l) : library (l) {}

    bool findPluginTypesFor (juce::AudioPluginFormat&, juce::OwnedArray<juce::PluginDescription>& result, const juce::String& file) override
    {
        const juce::TemporaryFile answer (".xml");
        juce::ChildProcess trial;

        if (! trial.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                                               tryOption, file, answer.getFile().getFullPathName() }, 0))
            return false;

        constexpr juce::uint32 longest = 45000;
        const auto began = juce::Time::getMillisecondCounter();

        while (! trial.waitForProcessToFinish (20))
        {
            if (library.cancelled || juce::Time::getMillisecondCounter() - began > longest)
            {
                trial.kill();
                trial.waitForProcessToFinish (2000);
                return library.cancelled;       // arrêté par l'utilisateur : ce n'est pas la faute du plugin
            }
        }

        const auto xml = juce::parseXML (answer.getFile());

        if (xml == nullptr)
            return false;                       // il a planté avant de répondre

        for (auto e : xml->getChildIterator())
            if (juce::PluginDescription d; d.loadFromXml (*e))
                result.add (new juce::PluginDescription (d));

        return true;
    }

    PluginLibrary& library;
};

//==============================================================================
PluginLibrary::PluginLibrary (te::Engine& e) : juce::Thread ("Recherche de plugins"), engine (e)
{
    engine.getPluginManager().abortCurrentPluginScan = [] {};       // elle visait le chercheur du moteur, remplacé ici
    engine.getPluginManager().knownPluginList.setCustomScanner (std::make_unique<Scanner> (*this));
}

PluginLibrary::~PluginLibrary()
{
    masterReference.clear();
    cancelScan();
    stopThread (15000);
    engine.getPluginManager().knownPluginList.setCustomScanner (nullptr);
}

juce::FileSearchPath PluginLibrary::getUsualFolders()   { return juce::VST3PluginFormat().getDefaultLocationsToSearch(); }

juce::Array<juce::PluginDescription> PluginLibrary::getEffects() const
{
    juce::Array<juce::PluginDescription> effects;

    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.pluginFormatName == vst3 && ! d.isInstrument)
            effects.add (d);

    std::sort (effects.begin(), effects.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
    return effects;
}

std::optional<juce::PluginDescription> PluginLibrary::find (const juce::String& identifier, const juce::String& name, const juce::String& maker) const
{
    const auto effects = getEffects();

    for (auto& d : effects)
        if (d.matchesIdentifierString (identifier))
            return d;

    for (auto& d : effects)
        if (d.name == name && d.manufacturerName == maker)
            return d;

    return {};
}

juce::StringArray PluginLibrary::getRefused() const
{
    juce::StringArray names;

    for (auto& f : juce::StringArray (engine.getPluginManager().knownPluginList.getBlacklistedFiles()))
        names.add (juce::File (f).getFileNameWithoutExtension());

    return names;
}

void PluginLibrary::forgetRefused()     { engine.getPluginManager().knownPluginList.clearBlacklistedFiles(); }

//==============================================================================
void PluginLibrary::startScan (const juce::FileSearchPath& where, std::function<void (Result)> finished)
{
    if (isScanning())
        return;

    // Un plugin désinstallé depuis la dernière fois ne doit plus être proposé.
    auto& list = engine.getPluginManager().knownPluginList;

    for (auto& d : list.getTypes())
        if (d.pluginFormatName == vst3 && ! juce::File (d.fileOrIdentifier).exists())
            list.removeType (d);

    folders = where;
    onFinished = std::move (finished);
    progress = 0.0f;
    cancelled = false;
    self = this;
    startThread();
}

void PluginLibrary::cancelScan()        { cancelled = true; }

juce::String PluginLibrary::getCurrentName() const
{
    const juce::ScopedLock sl (nameLock);
    return currentName;
}

void PluginLibrary::run()
{
    auto& manager = engine.getPluginManager();
    auto& list = manager.knownPluginList;
    juce::AudioPluginFormat* format = nullptr;

    for (auto f : manager.pluginFormatManager.getFormats())
        if (f->getName() == vst3)
            format = f;

    Result result;
    const auto before = getEffects().size();
    const juce::StringArray alreadyRefused (list.getBlacklistedFiles());

    if (format != nullptr)
    {
        juce::PluginDirectoryScanner scanner (list, *format, folders, true, juce::File());

        for (bool more = true; more && ! cancelled;)
        {
            {
                const juce::ScopedLock sl (nameLock);
                currentName = scanner.getNextPluginFileThatWillBeScanned();
            }

            juce::String name;
            more = scanner.scanNextFile (true, name);
            progress = scanner.getProgress();
        }
    }

    for (auto& f : juce::StringArray (list.getBlacklistedFiles()))
        if (! alreadyRefused.contains (f))
            result.refused.add (juce::File (f).getFileNameWithoutExtension());

    result.numFound = getEffects().size();
    result.numNew = juce::jmax (0, result.numFound - before);
    result.cancelled = cancelled;

    juce::MessageManager::callAsync ([safe = self, result]
    {
        if (safe == nullptr)
            return;

        safe->stopThread (5000);    // le thread se termine juste après avoir envoyé ce message

        if (auto finished = std::exchange (safe->onFinished, nullptr))
            finished (result);
    });
}
