// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"

//==============================================================================
/** Ce que le moteur demande à l'interface : ici, les fenêtres des plugins VST3. */
struct StudioUI  : public te::UIBehaviour
{
    std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState&) override;

    // Les messages du moteur sont en anglais et parfois dans une bulle qui disparaît : le studio les montre à sa façon.
    void showWarningAlert (const juce::String& title, const juce::String& text) override    { warn (title + " - " + text); }
    void showWarningMessage (const juce::String& text) override                             { warn (text); }
    void showInfoMessage (const juce::String& text) override                                { warn (text); }

    std::function<void (juce::String)> onWarning;

    /** Les fenêtres de plugins restent au-dessus de celle-ci et lui passent la barre d'espace. */
    juce::Component::SafePointer<juce::Component> mainWindow;

private:
    void warn (const juce::String& text);
};

/** Garde une fenêtre au-dessus du studio, mais pas au-dessus des autres logiciels. */
void keepAboveStudio (juce::Component& window, juce::Component* studio);

//==============================================================================
/** Les plugins VST3 installés sur le PC.

    Chaque plugin est essayé dans un autre programme : s'il plante, le studio continue
    et le plugin est mis de côté.
*/
class PluginLibrary  : private juce::Thread
{
public:
    explicit PluginLibrary (te::Engine&);
    ~PluginLibrary() override;

    struct Result
    {
        int numFound = 0;               // effets utilisables après la recherche
        int numNew = 0;
        juce::StringArray refused;      // noms des plugins mis de côté pendant cette recherche
        bool cancelled = false;
    };

    static juce::FileSearchPath getUsualFolders();

    /** Les plugins d'effet connus, par ordre alphabétique (pas les instruments, qui ont besoin de notes MIDI). */
    juce::Array<juce::PluginDescription> getEffects() const;
    /** Retrouve le plugin d'un preset, même s'il est installé ailleurs que chez son auteur. */
    std::optional<juce::PluginDescription> find (const juce::String& identifier, const juce::String& name, const juce::String& maker) const;

    juce::StringArray getRefused() const;
    void forgetRefused();

    /** Cherche en arrière-plan. "finished" est appelé sur le thread principal. */
    void startScan (const juce::FileSearchPath&, std::function<void (Result)> finished);
    void cancelScan();
    bool isScanning() const             { return isThreadRunning(); }
    float getProgress() const           { return progress; }
    juce::String getCurrentName() const;

    /** Le studio se relance avec cette option, un plugin et un fichier de réponse, pour essayer ce plugin à part. */
    static constexpr const char* tryOption = "--essai-plugin";
    [[noreturn]] static void tryPluginAndExit (const juce::String& plugin, const juce::File& answer);

private:
    struct Scanner;
    void run() override;

    te::Engine& engine;
    juce::FileSearchPath folders;
    std::function<void (Result)> onFinished;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancelled { false };
    juce::WeakReference<PluginLibrary> self;        // copié sur le thread principal, puis utilisé par le thread de recherche
    juce::CriticalSection nameLock;
    juce::String currentName;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginLibrary)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibrary)
};
