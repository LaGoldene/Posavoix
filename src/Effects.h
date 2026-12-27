// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "ProjectKey.h"

//==============================================================================
/** Un réglage d'effet. L'identifiant est écrit dans les projets : ne jamais le changer. */
struct EffectParam
{
    enum class Kind { knob, choice, toggle };

    juce::String id, name, unit;
    float minimum, maximum, middle, initial;        // middle : valeur obtenue quand le bouton est au milieu
    juce::String help;
    Kind kind = Kind::knob;
    juce::StringArray choices;

    juce::NormalisableRange<float> getRange() const;
    juce::String toText (float) const;
    float fromText (const juce::String&) const;
};

/** Description d'un type d'effet : tout ce dont l'interface a besoin pour l'afficher. */
struct EffectInfo
{
    juce::String type, name, description;
    int order;                                      // place conseillée dans la chaîne (0 = en premier)
    std::vector<EffectParam> params;
};

/** Les effets du studio, dans l'ordre conseillé. */
const std::vector<EffectInfo>& getEffectTypes();

/** nullptr si ce type d'effet n'existe pas (preset venu d'une autre version). */
const EffectInfo* findEffectType (const juce::String& type);

/** Nom d'une note MIDI : 69 donne « La3 », comme en solfège français. */
juce::String getNoteName (int midiNote);

/** À appeler une fois par moteur, avant d'ouvrir un projet. */
void registerEffects (te::Engine&);

//==============================================================================
/** Base commune des effets : réglages adoucis, marche/arrêt sans clic, stéréo.

    Le son est traité par petits morceaux de 32 échantillons au plus, avec des réglages qui glissent
    d'un morceau à l'autre : tourner un bouton ne fait donc jamais de crépitement.
*/
class StudioEffect  : public te::Plugin
{
public:
    StudioEffect (te::PluginCreationInfo, const EffectInfo&);
    ~StudioEffect() override;

    const EffectInfo& info;

    float getValue (int param) const                { return parameters[(size_t) param]->getCurrentValue(); }
    void setValue (int param, float value);

    /** Marche/arrêt propre au studio. Celui du moteur ne tient pas compte du retard ajouté par l'effet. */
    bool isOn() const                               { return on.get(); }
    void setOn (bool);

    //==============================================================================
    /** L'autotune sait suivre la tonalité du projet, même quand elle change en cours de morceau.
        Un ancien projet garde ses propres réglages : il ne suit rien tant qu'on ne le demande pas. */
    bool canFollowKey() const                       { return info.type == "studioAutotune"; }
    bool isFollowingKey() const                     { return canFollowKey() && follow.get(); }
    void setFollowingKey (bool);
    /** La tonalité utilisée en ce moment à cet instant du projet : celle du projet, sinon celle réglée sur l'effet. Vide pour « Toutes ». */
    std::optional<MusicalKey> getKeyInUse (double time) const;
    /** À appeler quand la tonalité du projet ou la place des clips a changé. */
    void updateProjectKeys();
    static const juce::Identifier followProp;       // écrit dans les projets : ne jamais le changer
    enum AutotuneParams { keyParam, scaleParam };

    /** Réduction de volume en cours, en dB (compresseur seulement). */
    std::atomic<float> reductionDb { 0.0f };

    /** Note chantée et note visée, au format MIDI, 0 quand personne ne chante (autotune seulement). */
    std::atomic<float> sungNote { 0.0f }, targetNote { 0.0f };

    //==============================================================================
    juce::String getName() const override           { return info.name; }
    juce::String getPluginType() override           { return info.type; }
    juce::String getSelectableDescription() override { return info.name; }
    juce::String getVendor() override               { return "Posavoix"; }
    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                    {}
    void reset() override                           { resetRequested = true; }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    static constexpr int maxChunk = 32;

protected:
    virtual void prepare (double sampleRate) = 0;
    /** Efface la mémoire de l'effet (échos, réverbération...). */
    virtual void clear() = 0;
    /** Traite au plus maxChunk échantillons, sur place. */
    virtual void render (float* left, float* right, int numSamples, const float* values) = 0;

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

    double rate = 44100.0;
    double chunkTime = 0.0;         // instant du projet au début du morceau traité
    /** La tonalité à suivre au moment de chunkTime, ou nullptr. À appeler depuis render(). */
    const MusicalKey* getKeyToFollow();

private:
    std::vector<std::unique_ptr<juce::CachedValue<float>>> stored;
    std::vector<te::AutomatableParameter::Ptr> parameters;
    juce::CachedValue<bool> on, follow;

    struct Keys
    {
        std::array<ProjectKey::Step, ProjectKey::maxSteps> steps;
        size_t num = 0;
    };

    juce::SpinLock keysLock;        // tenu un instant, le temps de recopier la liste
    Keys nextKeys, keys;            // la seconde n'est lue que par le son
    std::atomic<bool> keysChanged { false };

    std::vector<float> current;
    std::atomic<bool> onForAudio { true }, resetRequested { false };
    bool firstChunk = true;
    float wetGain = 1.0f, smoothing = 0.1f, fadeStep = 0.1f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioEffect)
};

//==============================================================================
/** Numéros des réglages de l'égaliseur, dans l'ordre de sa description. */
struct EqParams
{
    enum { lowCut, lowFreq, lowGain, mid1Freq, mid1Gain, mid1Q, mid2Freq, mid2Gain, mid2Q, highFreq, highGain, count };
};

/** Effet de l'égaliseur sur une fréquence, en dB (sert à dessiner la courbe). */
float getEqResponseDb (const float* values, double frequency, double sampleRate);
