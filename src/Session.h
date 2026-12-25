// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Plugins.h"
#include "Presets.h"

//==============================================================================
/** Réglages du moteur audio propres au studio. */
struct StudioBehaviour  : public te::EngineBehaviour
{
    bool autoInitialiseDeviceManager() override             { return false; }     // voir openSoundCard()

    // Aucune limite de pistes fixée par le logiciel : seule compte la puissance du PC.
    te::EditLimits getEditLimits() override
    {
        te::EditLimits limits;
        limits.maxNumTracks = std::numeric_limits<int>::max();
        limits.maxClipsInTrack = std::numeric_limits<int>::max();
        limits.maxPluginsOnTrack = 256;
        limits.maxNumMasterPlugins = 64;
        return limits;
    }

    // Une prise de voix ne doit pas bouger quand on change le tempo du métronome.
    bool areAudioClipsRemappedWhenTempoChanges() override   { return false; }

    // Petits fondus de 3 ms : évite les "clics" au début et à la fin des clips.
    bool autoAddClipEdgeFades() override                    { return true; }
    bool areClipSlotsEnabled() override                     { return false; }

    // En refaisant une prise, on n'entend pas l'ancienne en même temps.
    bool muteTrackContentsWhilstRecording() override        { return true; }

    ClipDefaults getClipDefaults() override
    {
        ClipDefaults d;
        d.useProxyFile = false;
        d.resamplingQuality = te::ResamplingQuality::sincMedium;
        return d;
    }
};

/** Ouvre la carte son avec 2 sorties. Le moteur ouvrirait toutes les voies annoncées par Windows, or certains
    casques en annoncent 64 et le son se bloque. */
void openSoundCard (te::Engine&);
constexpr int maxInputChannels = 8, maxOutputChannels = 2;

//==============================================================================
/** Un projet ouvert : pistes, clips, enregistrement, sauvegarde et export.

    Un projet est un dossier contenant "<nom>.studio" et un sous-dossier "Audio"
    avec tous les sons. Les chemins sont relatifs, le dossier peut donc être déplacé.
*/
class Session
{
public:
    explicit Session (te::Engine&);
    ~Session();

    static constexpr const char* fileExtension = ".studio";
    static juce::File getProjectsFolder();
    /** « Posavoix » dans ce dossier, ou « Studio Musique » si le PC a connu l'ancien nom : on ne déplace jamais les projets. */
    static juce::File getProjectsFolder (const juce::File& documents);
    /** Reprend les réglages enregistrés sous l'ancien nom, au premier lancement sous le nouveau. */
    static void keepOldSettings (const juce::File& applicationData);

    //==============================================================================
    juce::Result createProject (const juce::File& parentFolder, const juce::String& name);
    juce::Result openProject (const juce::File& projectFile);
    juce::Result save();
    juce::Result saveCopyAs (const juce::String& newName);
    bool hasUnsavedChanges() const;
    void close();

    juce::File getProjectFile() const       { return projectFile; }
    juce::String getProjectName() const     { return projectFile.getFileNameWithoutExtension(); }
    juce::File getAudioFolder() const       { return projectFile.getSiblingFile ("Audio"); }

    //==============================================================================
    juce::Array<te::AudioTrack*> getTracks() const;
    te::AudioTrack* addTrack (juce::String name = {});
    void deleteTrack (te::AudioTrack&);
    void setTrackName (te::AudioTrack&, const juce::String&);
    void setTrackColour (te::AudioTrack&, juce::Colour);

    /** Copie un son dans le projet (converti en WAV si besoin). Peut tourner hors du thread principal. */
    static juce::Result copyAudioIntoFolder (const juce::File& source, const juce::File& audioFolder, juce::File& result);
    te::WaveAudioClip::Ptr insertClip (te::AudioTrack&, const juce::File& audioInProject,
                                       const juce::String& name, te::TimePosition start);
    static juce::String getImportWildcard()   { return "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.wma"; }
    static bool canImport (const juce::File&);

    //==============================================================================
    // Montage. Chaque fonction correspond à un seul Ctrl+Z.

    /** Coupe un clip en deux et renvoie la partie droite (nullptr si l'instant est hors du clip). */
    te::Clip::Ptr splitClip (te::Clip&, te::TimePosition);
    /** Ajoute une copie juste après le clip, ou à la première place libre. */
    te::Clip::Ptr duplicateClip (te::Clip&);
    void copyClip (const te::Clip&);
    bool hasCopiedClip() const              { return copiedClip.isValid(); }
    /** Colle le clip copié. Renvoie nullptr si la place est déjà prise. */
    te::Clip::Ptr pasteClip (te::AudioTrack&, te::TimePosition);

    /** La position qu'aurait un clip si on tirait un de ses bords jusqu'à cet instant. */
    static te::ClipPosition getTrimmedPosition (te::WaveAudioClip&, bool trimStart, te::TimePosition);
    /** Déplace ou raccourcit un clip, et le change de piste si besoin. */
    void setClipPosition (te::Clip&, te::ClipPosition, te::AudioTrack* newTrack = nullptr);
    void deleteClips (const juce::ReferenceCountedArray<te::Clip>&);

    //==============================================================================
    /** Les effets du studio et les plugins VST3 d'une piste, dans l'ordre où le son les traverse. */
    static juce::Array<te::Plugin*> getChain (const te::AudioTrack&);
    /** Seulement les effets du studio. */
    static juce::Array<StudioEffect*> getEffects (const te::AudioTrack&);
    static bool isEffectOn (te::Plugin&);
    static void setEffectOn (te::Plugin&, bool);

    /** Ajoute un effet à sa place conseillée : l'anti-bruit d'abord, la reverb en dernier. */
    StudioEffect* addEffect (te::AudioTrack&, const juce::String& type);
    /** Ajoute un plugin VST3 à la fin de la chaîne. */
    te::ExternalPlugin* addPlugin (te::AudioTrack&, const juce::PluginDescription&);
    void removeEffect (te::Plugin&);
    /** Déplace un effet d'une place vers la gauche (-1) ou la droite (+1). */
    void moveEffect (te::Plugin&, int direction);

    /** Tous les effets d'une piste avec leurs réglages, prêts à être enregistrés dans un preset. */
    static juce::var getTrackEffects (const te::AudioTrack&);
    /** Remplace les effets de la piste par ceux d'un preset, en un seul Ctrl+Z.
        Renvoie les effets introuvables sur ce PC. */
    juce::StringArray applyPreset (te::AudioTrack&, const juce::var& effects);

    //==============================================================================
    juce::Array<te::WaveInputDevice*> getInputs() const;
    te::WaveInputDevice* getSelectedInput() const;
    void selectInput (const juce::String& deviceID);
    void setInputsStereo (bool);
    bool areInputsStereo() const;
    void refreshInputs();
    void setMonitoring (bool);
    bool isMonitoring() const;
    void setLatencyOffsetMs (double);
    double getLatencyOffsetMs() const;

    bool isArmed (const te::AudioTrack&) const;
    void setArmed (te::AudioTrack&, bool);
    te::AudioTrack* getArmedTrack() const;

    //==============================================================================
    void togglePlay();
    juce::Result toggleRecord();
    void returnToStart();
    bool isPlaying() const;
    bool isRecording() const;
    double getBpm() const;
    void setBpm (double);

    //==============================================================================
    te::Renderer::Parameters createExportParameters (const juce::File& destination) const;
    /** Lance l'export en arrière-plan ; le résultat arrive sur le thread principal. */
    juce::Result startExport (const juce::File& destination, std::function<void (juce::Result)> finished);
    void cancelExport();
    bool isExporting() const                { return exportHandle != nullptr || exportEnding; }
    float getExportProgress() const;

    //==============================================================================
    te::Engine& engine;
    te::SelectionManager selection { engine };
    std::unique_ptr<te::Edit> edit;
    PluginLibrary plugins { engine };
    PresetLibrary presets { getProjectsFolder().getChildFile ("Presets") };

    std::function<void()> onProjectClosing, onProjectOpened, onArmChanged, onInputsChanged;
    std::function<void()> onExportEnded;    // appelé une seule fois, à la fin de l'export en cours

private:
    juce::uint32 openedAt = 0;
    void attachNewEdit (std::unique_ptr<te::Edit>, const juce::File&);
    void makeAudioPathsRelative();
    /** Fin de la chanson, échos et réverbérations compris. */
    te::TimePosition getEndWithTails() const;

    /** Met un fondu de 3 ms aux endroits coupés net, sauf si le son continue dans le clip d'à côté. */
    void smoothCuts();

    juce::ValueTree copiedClip;
    juce::File projectFile;
    std::shared_ptr<te::EditRenderer::Handle> exportHandle;
    bool exportEnding = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};
