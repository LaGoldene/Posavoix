// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "ProjectTempo.h"
#include "MediaCodec.h"
#include "Metronome.h"
#include "MissingSounds.h"
#include "Plugins.h"
#include "Presets.h"
#include "Rescue.h"
#include "TakeFile.h"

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
    /** Un fichier abîmé ne remplace jamais le projet ouvert. Voir aussi rescue::find, à appeler avant. */
    juce::Result openProject (const juce::File& projectFile);

    /** Ce qui a été remis en place par recoverProject. */
    struct Recovered
    {
        juce::String takeTrack;         // la piste de la prise coupée par l'arrêt, s'il y en avait une
        double takeSeconds = 0.0;
    };

    /** Rouvre un projet avec le contenu d'une de ses copies de secours, puis l'enregistre. L'ancien fichier est gardé dans « Secours ». */
    juce::Result recoverProject (const juce::File& projectFile, const juce::File& copy, Recovered&);
    juce::Result save();
    juce::Result saveCopyAs (const juce::String& newName);
    bool hasUnsavedChanges() const;
    /** À appeler avant de demander s'il faut enregistrer : prend en compte ce qui vient tout juste de changer. */
    void settleChanges();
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

    /** Copie un son dans le projet (converti en WAV si besoin). Peut tourner hors du thread principal.
        progress renvoie faux pour arrêter : il ne reste alors rien dans le dossier. */
    static juce::Result copyAudioIntoFolder (const juce::File& source, const juce::File& audioFolder, juce::File& result, const MediaCodec::Progress& progress = {});
    te::WaveAudioClip::Ptr insertClip (te::AudioTrack&, const juce::File& audioInProject,
                                       const juce::String& name, te::TimePosition start);
    /** Les extensions acceptées, séparées par des points-virgules. */
    static juce::String getImportExtensions();
    static juce::String getImportWildcard()   { return "*." + getImportExtensions().replace (";", ";*."); }
    static bool canImport (const juce::File&);
    /** Pareil que copyAudioIntoFolder, mais sous le nom exact du son qui manque : le projet le retrouve tout seul. */
    static juce::Result bringSoundBack (const juce::File& source, const juce::File& missing, const juce::File& audioFolder, juce::File& result, const MediaCodec::Progress& progress = {});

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
    // Tonalité du projet. Les autotunes qui la suivent sont prévenus tout seuls, même après un Ctrl+Z ou un clip déplacé.

    /** Cherche en arrière-plan la tonalité d'un son du projet, puis l'écrit dans le projet.
        replaceManualChoice : un résultat assez sûr remplace aussi le choix fait à la main (Ctrl+Z le remet). */
    void findKey (const juce::File& audioInProject, bool replaceManualChoice = false);
    void stopFindingKey();
    /** Le prochain son à analyser, s'il manque une tonalité crédible. Un fichier vide sinon. */
    juce::File findSoundToAnalyse() const;
    bool isFindingKey() const               { return findingKey; }
    float getKeyProgress() const            { return keyProgress; }
    /** La tonalité à l'endroit du curseur, si elle est connue. */
    std::optional<MusicalKey> getKeyAtPlayhead() const;
    /** Le musicien choisit : son choix remplace l'analyse. S'annule avec Ctrl+Z. */
    void setKeyByHand (ProjectKey::Timeline);
    /** Les autotunes du projet, et combien suivent la tonalité du projet. */
    juce::Array<StudioEffect*> getAutotunes() const;
    /** Tous les autotunes suivent la tonalité du projet, en un seul Ctrl+Z. */
    void makeAutotunesFollowKey();

    //==============================================================================
    juce::Array<te::WaveInputDevice*> getInputs() const;
    te::WaveInputDevice* getSelectedInput() const;
    void selectInput (const juce::String& deviceID);
    void setInputsStereo (bool);
    bool areInputsStereo() const;
    void refreshInputs();
    /** Refusé pendant une prise : le moteur l'arrêterait. */
    bool setMonitoring (bool);
    bool isMonitoring() const;
    void setLatencyOffsetMs (double);
    double getLatencyOffsetMs() const;

    bool isArmed (const te::AudioTrack&) const;
    void setArmed (te::AudioTrack&, bool);
    te::AudioTrack* getArmedTrack() const;

    //==============================================================================
    void togglePlay();

    /** Démarre ou termine une prise. Ne démarre que si une piste est armée. */
    juce::Result toggleRecord();
    /** Choisit où ira la voix et arme cette piste : la piste armée ou choisie, mais jamais par-dessus un beat. */
    juce::Result armForRecording (te::AudioTrack* selected);
    /** Vrai pour une prise de voix, faux pour un son importé. */
    static bool isTake (const te::Clip&);
    static void markAsImported (te::Clip&);

    struct TakeSummary
    {
        bool replacedOldTake = false;
        bool silent = false;                // le micro n'a rien envoyé du tout
        juce::StringArray movedSounds;      // sons importés déplacés pour ne pas être coupés
    };

    /** Une prise arrêtée par autre chose que le musicien. */
    struct TakeEnd
    {
        enum class Reason { unknown, deviceChanged, soundStopped, diskFull };

        Reason reason = Reason::unknown;
        juce::String track;
        double seconds = 0.0;
        juce::File unreadable;              // le son existe, mais il n'a pas pu être posé sur une piste
        juce::Result saved = juce::Result::ok();

        /** Pour débutant : ce qui s'est passé, où est la prise, quoi faire. */
        juce::String explain() const;
    };

    std::function<void (te::AudioTrack& chosen, te::AudioTrack* insteadOf)> onRecordTrackChosen;
    std::function<void (const TakeSummary&)> onTakeSaved;
    std::function<void (const TakeEnd&)> onTakeInterrupted;
    std::function<void (bool)> onSilentMicrophone;     // vrai : rien n'arrive du micro. faux : le son est revenu

    /** Annule ou rétablit la dernière action qui se voit. Rien pendant une prise : le moteur l'arrêterait. */
    void undo()                             { stepHistory (true); }
    void redo()                             { stepHistory (false); }

    void returnToStart();
    bool isPlaying() const;
    bool isRecording() const;
    double getBpm() const;
    /** Le choix du musicien ; rien : revient au BPM trouvé dans le beat. S'annule avec Ctrl+Z.
        Refusé pendant une prise : la tête de lecture sauterait, et la voix ne serait plus en face du beat. */
    bool setBpm (std::optional<double>);
    /** Écoute le plus long son importé, en arrière-plan. Le résultat remplace le BPM du projet. */
    void findTempo();
    bool canFindTempo() const               { return findLongestImport (TempoFinder::shortest, {}) != juce::File(); }
    bool isFindingTempo() const             { return findingTempo; }
    /** Range le rythme trouvé dans un son, et règle le métronome si le musicien n'a rien choisi. */
    void setFoundTempo (const juce::File&, const TempoAnalysis&, bool wanted = false);
    bool isMetronomeOn() const;
    void setMetronome (bool);
    /** Quatre coups avant chaque prise. Un réglage de l'application, pas du projet. */
    bool hasCountIn() const;
    void setCountIn (bool);
    /** 4, 3, 2, 1 avant une prise, sinon 0. */
    int getCount() const;
    const Metronome& getMetronome() const   { return metronome; }

    /** Répéter un passage. Le choix reste pendant une prise, mais la boucle s'arrête : le moteur découperait la voix en morceaux. */
    bool isLooping() const;
    void setLooping (bool);
    te::TimeRange getLoop() const;
    void setLoop (te::TimeRange);
    static constexpr double shortestLoop = 0.25;

    /** Accorde le métronome à ce que dit le projet. Attend tout seul la fin de la lecture ou de la prise. */
    void updateTempo();

    //==============================================================================
    // SessionExport.cpp

    /** Ce qu'il vaut mieux savoir avant d'exporter. Les listes contiennent des noms de pistes qui ont des sons. */
    struct ExportCheck
    {
        bool isEmpty = false, nothingHeard = false;
        juce::StringArray muted, solo, hiddenBySolo;
        juce::StringArray missing;      // des sons qu'on n'entendrait pas, parce que leur fichier n'est plus là
    };

    ExportCheck checkExport() const;
    /** Éteint tous les boutons S. */
    void stopSolo();

    struct ExportLevel
    {
        enum class Kind { good, loud, quiet, silent };      // loud : ça grésille, quiet : bien plus bas que les autres chansons

        Kind kind = Kind::good;
        float peakDb = 0.0f;
    };

    enum class ExportChoice { adjust, keep, cancel };       // adjust : le morceau entier est monté ou baissé d'un coup, le mélange ne change pas

    struct ExportEnd
    {
        juce::Result result = juce::Result::ok();
        juce::File file;
        bool cancelled = false;
        bool renamed = false;       // l'ancien fichier était pris par un autre logiciel : la chanson est à côté, sous un autre nom
    };

    te::Renderer::Parameters createExportParameters (const juce::File& destination) const;
    /** Lance l'export en arrière-plan, en WAV ou en MP3 selon l'extension ; le résultat arrive sur le thread principal.
        Un ancien fichier du même nom n'est remplacé qu'une fois le nouveau complet. */
    juce::Result startExport (const juce::File& destination, std::function<void (const ExportEnd&)> finished);
    void cancelExport();
    bool isExporting() const                { return exportJob != nullptr; }
    float getExportProgress() const;
    /** Le mélange est trop fort, trop bas ou muet. L'export attend la réponse. Sans cette fonction, il continue tel quel. */
    std::function<void (const ExportLevel&, std::function<void (ExportChoice)> answer)> onExportLevel;

    //==============================================================================
    te::Engine& engine;
    te::SelectionManager selection { engine };
    std::unique_ptr<te::Edit> edit;
    PluginLibrary plugins { engine };
    PresetLibrary presets { getProjectsFolder().getChildFile ("Presets") };

    std::function<void()> onProjectClosing, onProjectOpened, onArmChanged, onInputsChanged;
    std::function<void()> onExportEnded;    // appelé une seule fois, à la fin de l'export en cours
    std::function<void()> onKeyChanged;
    std::function<void (const KeyAnalysis&)> onKeyFound;
    std::function<void (const TempoAnalysis&)> onTempoFound;    // après findTempo()
    std::function<void (juce::String)> onAutoSaveFailed;    // une seule fois, tant que ça ne remarche pas

private:
    //==============================================================================
    // SessionFiles.cpp
    struct AutoSaver;
    std::shared_ptr<AutoSaver> autoSaver;
    struct LiveCopy
    {
        juce::Time change;              // le changement déjà mis à l'abri
        juce::uint32 written = 0;
        bool failed = false;
    } live;
    juce::ThreadPool livePool { juce::ThreadPoolOptions().withThreadName ("Secours").withNumberOfThreads (1) };

    juce::Result open (const juce::XmlElement&, const juce::File&);
    void autoSave();
    /** Met le travail en cours à l'abri dans « Secours », en arrière-plan. */
    void writeLiveCopy (bool andWait = false);
    void removeLiveCopy();

    //==============================================================================
    // SessionTakes.cpp
    struct TakeKeeper;
    std::shared_ptr<TakeKeeper> takeKeeper, createTakeKeeper();
    struct LostTake
    {
        juce::File file;
        te::EditItemID track;
        te::TimePosition start;
        std::unique_ptr<TakeLock> lock;
        juce::int64 listened = 0;       // octets déjà écoutés, pour savoir si le micro donne du son
    };

    std::vector<rescue::RunningTake> getRunningTakes() const;
    te::AudioTrack* findRecordTrack (te::AudioTrack* wanted, bool wasChosen);
    void prepareToRecord();
    Metronome metronome { engine };
    juce::Result finishTake();
    juce::Result saveTake();
    void finishInterruptedTake (std::vector<LostTake>, TakeEnd::Reason);
    /** Pose sur une piste une prise que le moteur a jetée. Renvoie nullptr si son fichier est illisible. */
    te::Clip::Ptr restoreTake (const LostTake&, const juce::String& trackName);
    void settleTake (te::Clip&);
    void moveToFreeTrack (te::Clip&);

    //==============================================================================
    juce::uint32 openedAt = 0;
    void stepHistory (bool back);
    void attachNewEdit (std::unique_ptr<te::Edit>, const juce::File&);
    void makeAudioPathsRelative();
    /** Fin de la chanson, échos et réverbérations compris. */
    te::TimePosition getEndWithTails() const;

    /** Met un fondu de 3 ms aux endroits coupés net, sauf si le son continue dans le clip d'à côté. */
    void smoothCuts();

    struct KeyWatcher;
    std::shared_ptr<KeyWatcher> keyWatcher, createKeyWatcher();
    juce::ThreadPool keyPool { juce::ThreadPoolOptions().withThreadName ("Tonalite").withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
    std::atomic<bool> stopKeySearch { false };
    std::atomic<float> keyProgress { 0.0f };
    bool findingKey = false;
    int keySearch = 0;
    bool findingTempo = false;
    juce::ThreadPool tempoPool { juce::ThreadPoolOptions().withThreadName ("Rythme").withNumberOfThreads (1) };
    /** Les voix et les bruitages ne donnent ni la tonalité ni le rythme d'un morceau. */
    juce::File findLongestImport (double shortest, const std::function<bool (const juce::File&)>& isWanted) const;

    juce::ValueTree copiedClip;
    juce::File projectFile;

    struct ExportJob;
    std::shared_ptr<ExportJob> exportJob;
    void measureExport (juce::Result);
    void writeExport (float gain);
    void endExport (juce::Result, const juce::File& = {});
    juce::ThreadPool exportPool { juce::ThreadPoolOptions().withThreadName ("Export").withNumberOfThreads (1) };

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};
