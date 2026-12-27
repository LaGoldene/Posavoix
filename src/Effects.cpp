// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Effects.h"
#include "PitchCorrector.h"
#include <rnnoise.h>
#include <complex>

using Kind = EffectParam::Kind;

//==============================================================================
juce::NormalisableRange<float> EffectParam::getRange() const
{
    juce::NormalisableRange<float> range (minimum, maximum, kind == Kind::knob ? 0.0f : 1.0f);

    if (kind == Kind::knob && middle > minimum && middle < maximum)
        range.setSkewForCentre (middle);

    return range;
}

juce::String EffectParam::toText (float v) const
{
    if (kind == Kind::toggle)
        return v >= 0.5f ? U ("Oui") : U ("Non");

    if (kind == Kind::choice)
        return choices[juce::roundToInt (v)];

    if (unit == "Hz")
        return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";

    if (unit == "ms" && v >= 1000.0f)
        return juce::String (v / 1000.0f, 2) + " s";

    if (unit == ":1" || unit == "s")
        return juce::String (v, 1) + " " + unit;

    if (unit == "dB" || (unit == "ms" && v < 10.0f) || unit.isEmpty())
        return juce::String (v, 1) + (unit.isEmpty() ? juce::String() : " " + unit);

    return juce::String (juce::roundToInt (v)) + " " + unit;
}

float EffectParam::fromText (const juce::String& text) const
{
    const auto t = text.toLowerCase().replaceCharacter (',', '.');
    auto v = t.getFloatValue();

    if (unit == "Hz" && t.containsChar ('k'))
        v *= 1000.0f;

    if (unit == "ms" && t.containsChar ('s') && ! t.contains ("ms"))
        v *= 1000.0f;

    return juce::jlimit (minimum, maximum, v);
}

//==============================================================================
const std::vector<EffectInfo>& getEffectTypes()
{
    static const std::vector<EffectInfo> types
    {
        { "studioDenoise", U ("Anti-bruit"), U ("Enlève le bruit de fond : souffle, ventilateur, clavier"), 0,
          {
              { "amount", U ("Force"), "%", 0, 100, 50, 90, U ("Plus c'est fort, plus le bruit disparaît. Baisse si la voix devient étouffée.") }
          } },

        { "studioAutotune", U ("Autotune"), U ("Remet la voix sur la bonne note"), 1,
          {
              { "key",    U ("Tonalité"),     "",   0, 11, 0, 0,            U ("La note principale du beat. Souvent écrite dans son nom : « Am » veut dire La mineur."),
                Kind::choice, { U ("Do (C)"), U ("Do# (C#)"), U ("Ré (D)"), U ("Ré# (D#)"), U ("Mi (E)"), U ("Fa (F)"), U ("Fa# (F#)"), U ("Sol (G)"),
                                U ("Sol# (G#)"), U ("La (A)"), U ("La# (A#)"), U ("Si (B)") } },
              { "scale",  U ("Gamme"),        "",   0, 2, 0, 0,             U ("Les notes permises. « Toutes » va avec n'importe quel beat, mais corrige moins fort."),
                Kind::choice, { U ("Toutes"), U ("Majeure"), U ("Mineure") } },
              { "speed",  U ("Vitesse"),      "ms", 0, 400, 60, 20,         U ("À 0, l'effet robot. Plus c'est haut, plus la voix reste naturelle.") },
              { "amount", U ("Force"),        "%",  0, 100, 50, 100,        U ("À 100 %, la voix tombe pile sur la note.") }
          } },

        { "studioEq", U ("Égaliseur"), U ("Règle les graves, les médiums et les aigus"), 2,
          {
              { "lowCut",   U ("Coupe-bas"),      "Hz", 20, 500, 100, 20,       U ("Supprime les grondements sous cette fréquence.") },
              { "lowFreq",  U ("Graves"),         "Hz", 40, 500, 140, 120,      {} },
              { "lowGain",  U ("Graves"),         "dB", -18, 18, 0, 0,          {} },
              { "mid1Freq", U ("Bas-médiums"),    "Hz", 100, 4000, 630, 400,    {} },
              { "mid1Gain", U ("Bas-médiums"),    "dB", -18, 18, 0, 0,          {} },
              { "mid1Q",    U ("Largeur"),        "",   0.3f, 8, 1.2f, 1,       {} },
              { "mid2Freq", U ("Hauts-médiums"),  "Hz", 500, 12000, 2500, 3000, {} },
              { "mid2Gain", U ("Hauts-médiums"),  "dB", -18, 18, 0, 0,          {} },
              { "mid2Q",    U ("Largeur"),        "",   0.3f, 8, 1.2f, 1,       {} },
              { "highFreq", U ("Aigus"),          "Hz", 2000, 18000, 6000, 9000, {} },
              { "highGain", U ("Aigus"),          "dB", -18, 18, 0, 0,          {} }
          } },

        { "studioCompressor", U ("Compresseur"), U ("Rend le volume de la voix plus régulier"), 3,
          {
              { "threshold", U ("Seuil"),       "dB", -60, 0, -24, -20,     U ("Les sons plus forts que ce niveau sont baissés.") },
              { "ratio",     U ("Force"),       ":1", 1, 20, 4, 3,          U ("Plus c'est haut, plus les sons forts sont baissés.") },
              { "attack",    U ("Attaque"),     "ms", 0.1f, 100, 10, 5,     U ("Temps avant que le compresseur réagisse.") },
              { "release",   U ("Relâche"),     "ms", 20, 1000, 150, 120,   U ("Temps pour revenir au volume normal.") },
              { "gain",      U ("Gain"),        "dB", -12, 24, 6, 3,        U ("Remonte le volume après la compression.") }
          } },

        { "studioDelay", U ("Delay"), U ("Ajoute des échos, calés sur le tempo ou libres"), 4,
          {
              { "sync",     U ("Rythme"),       "",   0, 7, 0, 4,           U ("Écart entre les échos, selon le BPM du projet. « Libre » utilise le bouton Temps."),
                Kind::choice, { U ("Libre"), U ("1/2"), U ("1/4 pointé"), U ("1/4"), U ("1/8 pointé"), U ("1/8"), U ("1/8 triolet"), U ("1/16") } },
              { "time",     U ("Temps"),        "ms", 20, 1500, 350, 350,   U ("Écart entre les échos, quand le rythme est sur « Libre ».") },
              { "feedback", U ("Répétitions"),  "%",  0, 90, 45, 35,        U ("Nombre d'échos.") },
              { "tone",     U ("Aigus"),        "Hz", 500, 16000, 4000, 5000, U ("Plus c'est bas, plus les échos sont sourds et discrets.") },
              { "mix",      U ("Mélange"),      "%",  0, 100, 50, 20,       U ("Volume des échos.") },
              { "pingpong", U ("Gauche-droite"), "",  0, 1, 0, 0,           U ("Les échos passent d'une oreille à l'autre."), Kind::toggle }
          } },

        { "studioReverb", U ("Reverb"), U ("Donne l'impression de chanter dans une salle"), 5,
          {
              { "decay",    U ("Durée"),        "s",  0.3f, 10, 2, 1.8f,    U ("Temps que met le son à s'éteindre.") },
              { "predelay", U ("Pré-délai"),    "ms", 0, 200, 50, 20,       U ("Petit silence avant la reverb : la voix reste plus claire.") },
              { "tone",     U ("Aigus"),        "Hz", 1000, 16000, 5000, 6500, U ("Plus c'est bas, plus la salle est feutrée.") },
              { "mix",      U ("Mélange"),      "%",  0, 100, 50, 20,       U ("Volume de la reverb.") }
          } }
    };

    return types;
}

juce::String getNoteName (int midiNote)
{
    static const char* const names[] = { "Do", "Do#", "Ré", "Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
    return U (names[((midiNote % 12) + 12) % 12]) + juce::String (midiNote / 12 - 2);
}

const EffectInfo* findEffectType (const juce::String& type)
{
    for (auto& t : getEffectTypes())
        if (t.type == type)
            return &t;

    return nullptr;
}

static const EffectInfo& infoFor (const char* type)     { return *findEffectType (type); }

//==============================================================================
StudioEffect::StudioEffect (te::PluginCreationInfo creation, const EffectInfo& i)
    : te::Plugin (creation), info (i)
{
    auto um = getUndoManager();
    on.referTo (state, "marche", um, true);
    follow.referTo (state, followProp, um, false);

    for (auto& p : info.params)
    {
        auto param = addParam (p.id, p.name, p.getRange(), [&p] (float v) { return p.toText (v); },
                               [&p] (const juce::String& s) { return p.fromText (s); });
        auto value = std::make_unique<juce::CachedValue<float>>();
        value->referTo (state, p.id, um, p.initial);
        param->attachToCurrentValue (*value);
        stored.push_back (std::move (value));
        parameters.push_back (param);
        current.push_back (p.initial);
    }
}

StudioEffect::~StudioEffect()
{
    notifyListenersOfDeletion();

    for (auto& p : parameters)
        p->detachFromCurrentValue();
}

void StudioEffect::setValue (int param, float value)
{
    const auto& p = info.params[(size_t) param];

    // Le moteur n'enregistre pas les réglages dans « Annuler » : on écrit donc la valeur nous-mêmes,
    // et valueTreePropertyChanged() la transmet au son. « Annuler » passe par le même chemin.
    state.setProperty (p.id, juce::jlimit (p.minimum, p.maximum, value), getUndoManager());
}

//==============================================================================
const juce::Identifier StudioEffect::followProp ("suivreProjet");

void StudioEffect::setFollowingKey (bool shouldFollow)
{
    if (! canFollowKey())
        return;

    // En arrêtant de suivre, l'effet garde la tonalité qu'il utilisait : rien ne saute à l'oreille.
    if (! shouldFollow && isFollowingKey())
        if (const auto key = ProjectKey::getKeyAt (edit, edit.getTransport().getPosition().inSeconds()))
        {
            setValue (keyParam, (float) key->root);
            setValue (scaleParam, key->minor ? 2.0f : 1.0f);
        }

    follow = shouldFollow;
    updateProjectKeys();
}

std::optional<MusicalKey> StudioEffect::getKeyInUse (double time) const
{
    if (isFollowingKey())
        if (const auto key = ProjectKey::getKeyAt (edit, time))
            return key;

    if (! canFollowKey() || getValue (scaleParam) < 0.5f)
        return {};

    return MusicalKey { juce::roundToInt (getValue (keyParam)), getValue (scaleParam) > 1.5f };
}

void StudioEffect::updateProjectKeys()
{
    if (! canFollowKey())
        return;

    const auto timeline = isFollowingKey() ? ProjectKey::getTimeline (edit) : ProjectKey::Timeline();
    const juce::SpinLock::ScopedLockType hold (keysLock);
    nextKeys.num = juce::jmin (timeline.size(), nextKeys.steps.size());
    std::copy_n (timeline.begin(), nextKeys.num, nextKeys.steps.begin());
    keysChanged = true;
}

const MusicalKey* StudioEffect::getKeyToFollow()
{
    if (keysChanged)
        if (const juce::SpinLock::ScopedTryLockType hold (keysLock); hold.isLocked())
        {
            keys = nextKeys;
            keysChanged = false;
        }

    const MusicalKey* key = nullptr;

    for (size_t i = 0; i < keys.num; ++i)
        if (i == 0 || keys.steps[i].start <= chunkTime + 1.0e-6)
            key = &keys.steps[i].key;

    return key;
}

//==============================================================================
void StudioEffect::setOn (bool shouldBeOn)
{
    on = shouldBeOn;        // la suite se passe dans valueTreePropertyChanged(), aussi pour « Annuler »
}

void StudioEffect::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (v, property);

    if (v == state && property == on.getPropertyID())
    {
        onForAudio = (bool) v.getProperty (property, true);
        edit.restartPlayback();     // le retard de l'effet a pu changer : le moteur réaligne les pistes
    }

    if (v == state && property == followProp)
        updateProjectKeys();

    if (v == state)
        for (size_t i = 0; i < parameters.size(); ++i)
            if (property.toString() == info.params[i].id)
                parameters[i]->setParameter ((float) v.getProperty (property, info.params[i].initial), juce::dontSendNotification);
}

void StudioEffect::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (auto& p : info.params)
        if (v.hasProperty (p.id))
            state.setProperty (p.id, v[p.id], getUndoManager());

    for (auto& p : parameters)
        p->updateFromAttachedValue();
}

void StudioEffect::initialise (const te::PluginInitialisationInfo& i)
{
    rate = i.sampleRate;
    smoothing = 1.0f - (float) std::exp (-maxChunk / (0.015 * rate));
    fadeStep = (float) (1.0 / (0.01 * rate));
    onForAudio = on.get();
    wetGain = onForAudio ? 1.0f : 0.0f;
    firstChunk = true;
    resetRequested = false;
    reductionDb = sungNote = targetNote = 0.0f;
    updateProjectKeys();
    prepare (rate);
    clear();
}

void StudioEffect::applyToBuffer (const te::PluginRenderContext& context)
{
    if (context.destBuffer == nullptr || context.bufferNumSamples <= 0 || context.destBuffer->getNumChannels() == 0)
        return;

    const juce::ScopedNoDenormals noDenormals;
    auto& buffer = *context.destBuffer;
    te::clearChannels (buffer, 2, -1, context.bufferStartSample, context.bufferNumSamples);

    if (resetRequested.exchange (false))
        clear();

    auto left = buffer.getWritePointer (0, context.bufferStartSample);
    auto right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, context.bufferStartSample) : nullptr;
    std::array<float, maxChunk> l, r;

    for (int done = 0; done < context.bufferNumSamples;)
    {
        const auto num = juce::jmin (maxChunk, context.bufferNumSamples - done);
        const bool active = onForAudio;

        if (! active && wetGain <= 0.0f)
        {
            reductionDb = sungNote = targetNote = 0.0f;
            return;
        }

        if (active && wetGain <= 0.0f)
        {
            clear();            // on ne rallume pas l'effet avec d'anciens échos en mémoire
            firstChunk = true;
        }

        for (size_t i = 0; i < current.size(); ++i)
        {
            const auto target = parameters[i]->getCurrentValue();
            const bool jump = firstChunk || info.params[i].kind != Kind::knob;
            current[i] = jump ? target : current[i] + (target - current[i]) * smoothing;
        }

        firstChunk = false;

        for (int i = 0; i < num; ++i)
        {
            l[(size_t) i] = left[i];
            r[(size_t) i] = right != nullptr ? right[i] : left[i];
        }

        chunkTime = context.editTime.getStart().inSeconds() + done / rate;
        render (l.data(), r.data(), num, current.data());

        for (int i = 0; i < num; ++i)
        {
            wetGain = juce::jlimit (0.0f, 1.0f, wetGain + (active ? fadeStep : -fadeStep));

            auto mix = [this] (float dry, float wet) { return std::isfinite (wet) ? dry + (wet - dry) * wetGain : dry; };

            if (right != nullptr)
            {
                left[i] = mix (left[i], l[(size_t) i]);
                right[i] = mix (right[i], r[(size_t) i]);
            }
            else
            {
                left[i] = mix (left[i], 0.5f * (l[(size_t) i] + r[(size_t) i]));
            }
        }

        left += num;
        right = right != nullptr ? right + num : nullptr;
        done += num;
    }
}

//==============================================================================
namespace
{
    /** Filtre du second ordre (formules de Robert Bristow-Johnson). */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

        void set (double nb0, double nb1, double nb2, double na0, double na1, double na2)
        {
            b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
        }

        static double omega (double freq, double rate)
        {
            return juce::MathConstants<double>::twoPi * juce::jlimit (1.0, rate * 0.49, freq) / rate;
        }

        void highPass (double freq, double q, double rate)
        {
            const auto w = omega (freq, rate), c = std::cos (w), a = std::sin (w) / (2.0 * q);
            set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + a, -2 * c, 1 - a);
        }

        void peak (double freq, double q, double db, double rate)
        {
            const auto w = omega (freq, rate), c = std::cos (w), a = std::sin (w) / (2.0 * q), g = std::pow (10.0, db / 40.0);
            set (1 + a * g, -2 * c, 1 - a * g, 1 + a / g, -2 * c, 1 - a / g);
        }

        void shelf (bool high, double freq, double db, double rate)
        {
            const auto w = omega (freq, rate), g = std::pow (10.0, db / 40.0);
            const auto c = high ? -std::cos (w) : std::cos (w);
            const auto s = std::sin (w) * std::sqrt (2.0 * g);      // pente de 1 : sans bosse
            const auto sign = high ? -1.0 : 1.0;
            set (g * ((g + 1) - (g - 1) * c + s), sign * 2 * g * ((g - 1) - (g + 1) * c), g * ((g + 1) - (g - 1) * c - s),
                 (g + 1) + (g - 1) * c + s, sign * -2 * ((g - 1) + (g + 1) * c), (g + 1) + (g - 1) * c - s);
        }

        double gainDbAt (double freq, double rate) const
        {
            const auto z = std::polar (1.0, -omega (freq, rate));
            const auto h = (b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z);
            return 20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (h)));
        }
    };

    struct BiquadMemory
    {
        double z1 = 0, z2 = 0;

        float process (const Biquad& f, float input)
        {
            const double x = input, y = f.b0 * x + z1;
            z1 = f.b1 * x - f.a1 * y + z2;
            z2 = f.b2 * x - f.a2 * y;
            return (float) y;
        }
    };

    struct EqFilters
    {
        std::array<Biquad, 6> filters;

        void update (const float* v, double rate)
        {
            if (v[EqParams::lowCut] > 20.5f)
            {
                filters[0].highPass (v[EqParams::lowCut], 0.541, rate);      // ensemble : 24 dB par octave, sans bosse
                filters[1].highPass (v[EqParams::lowCut], 1.307, rate);
            }
            else
            {
                filters[0] = filters[1] = {};
            }

            filters[2].shelf (false, v[EqParams::lowFreq], v[EqParams::lowGain], rate);
            filters[3].peak (v[EqParams::mid1Freq], v[EqParams::mid1Q], v[EqParams::mid1Gain], rate);
            filters[4].peak (v[EqParams::mid2Freq], v[EqParams::mid2Q], v[EqParams::mid2Gain], rate);
            filters[5].shelf (true, v[EqParams::highFreq], v[EqParams::highGain], rate);
        }
    };

    //==============================================================================
    class EqEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioEq";
        explicit EqEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)) {}

    private:
        void prepare (double) override      { last.fill (-1.0f); }
        void clear() override               { memory = {}; }

        void render (float* l, float* r, int n, const float* v) override
        {
            if (! std::equal (last.begin(), last.end(), v))
            {
                std::copy (v, v + EqParams::count, last.begin());
                eq.update (v, rate);
            }

            for (size_t f = 0; f < eq.filters.size(); ++f)
                for (int i = 0; i < n; ++i)
                {
                    l[i] = memory[f][0].process (eq.filters[f], l[i]);
                    r[i] = memory[f][1].process (eq.filters[f], r[i]);
                }
        }

        EqFilters eq;
        std::array<std::array<BiquadMemory, 2>, 6> memory;
        std::array<float, EqParams::count> last {};
    };

    //==============================================================================
    class AutotuneEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioAutotune";
        explicit AutotuneEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)) {}

        double getLatencySeconds() override     { return isOn() ? PitchCorrector::getLatencySamples (sampleRate) / sampleRate : 0.0; }

    private:
        void prepare (double sr) override       { corrector.prepare (sr); }
        void clear() override                   { corrector.clear(); }

        void render (float* l, float* r, int n, const float* v) override
        {
            const auto key = getKeyToFollow();
            corrector.process (l, r, n, { key != nullptr ? key->root : juce::roundToInt (v[keyParam]),
                                          key != nullptr ? (key->minor ? 2 : 1) : juce::roundToInt (v[scaleParam]), v[2], v[3] * 0.01f });
            sungNote = corrector.sungNote.load();
            targetNote = corrector.targetNote.load();
        }

        PitchCorrector corrector;
    };

    //==============================================================================
    class CompressorEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioCompressor";
        explicit CompressorEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)) {}

    private:
        void prepare (double) override      {}
        void clear() override               { reduction = 0.0f; }

        void render (float* l, float* r, int n, const float* v) override
        {
            const auto threshold = v[0], slope = 1.0f - 1.0f / v[1];
            const auto attack = coefficient (v[2]), release = coefficient (v[3]);
            constexpr float knee = 6.0f;
            float most = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                // Les deux côtés sont baissés ensemble : la voix ne se déplace pas dans le casque.
                const auto over = juce::Decibels::gainToDecibels (juce::jmax (std::abs (l[i]), std::abs (r[i])), -120.0f) - threshold;
                const auto target = over <= -knee * 0.5f ? 0.0f
                                  : over >= knee * 0.5f  ? over * slope
                                                         : slope * juce::square (over + knee * 0.5f) / (2.0f * knee);

                reduction += (target - reduction) * (target > reduction ? attack : release);
                most = juce::jmax (most, reduction);

                const auto gain = juce::Decibels::decibelsToGain (v[4] - reduction, -200.0f);
                l[i] *= gain;
                r[i] *= gain;
            }

            reductionDb = most;
        }

        float coefficient (float ms) const  { return 1.0f - (float) std::exp (-1.0 / (0.001 * ms * rate)); }

        float reduction = 0.0f;
    };

    //==============================================================================
    /** Mémoire circulaire avec lecture entre deux échantillons. */
    struct DelayLine
    {
        void setSize (int samples)      { data.assign ((size_t) juce::nextPowerOfTwo (samples + 4), 0.0f); position = 0; }
        void clear()                    { std::fill (data.begin(), data.end(), 0.0f); }
        int getMaximumDelay() const     { return (int) data.size() - 4; }

        void push (float v)             { position = (position + 1) & mask(); data[position] = v; }
        float at (size_t delay) const   { return data[(position - delay) & mask()]; }

        /** delay = 0 : la dernière valeur écrite. */
        float read (float delay) const
        {
            const auto whole = (size_t) delay;
            const auto fraction = delay - (float) whole;
            const auto a = at (whole);
            return a + (at (whole + 1) - a) * fraction;
        }

    private:
        size_t mask() const             { return data.size() - 1; }
        std::vector<float> data { 0.0f };
        size_t position = 0;
    };

    /** Mélange : le son d'origine garde tout son volume jusqu'à 50 %, puis s'efface. */
    struct WetDry
    {
        explicit WetDry (float percent) : dry (juce::jmin (1.0f, 2.0f - percent * 0.02f)), wet (juce::jmin (1.0f, percent * 0.02f)) {}
        float dry, wet;
    };

    /** Filtre passe-bas très simple, pour assourdir les échos. */
    float lowPassCoefficient (float freq, double rate)
    {
        return 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * juce::jmin ((double) freq, rate * 0.45) / rate);
    }

    //==============================================================================
    class DelayEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioDelay";
        explicit DelayEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)), tempo (edit) {}

        double getTailLength() const override
        {
            const auto feedback = getValue (2) * 0.01f;
            const auto repeats = feedback < 0.01f ? 1.0 : 1.0 + std::log (0.001) / std::log (feedback);
            return isOn() ? getDelaySeconds (getValue (0), getValue (1)) * repeats : 0.0;
        }

    private:
        /** Suit le tempo du projet sans que le thread audio ait à lire le projet lui-même. */
        struct TempoWatcher  : private juce::ValueTree::Listener
        {
            explicit TempoWatcher (te::Edit& e) : edit (e), tree (e.tempoSequence.getState())
            {
                tree.addListener (this);
                update();
            }

            ~TempoWatcher() override    { tree.removeListener (this); }
            void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& p) override
            {
                if (p == te::IDs::bpm)
                    bpm = juce::jlimit (20.0, 400.0, (double) v[p]);
            }

            void update()               { if (auto t = edit.tempoSequence.getTempo (0)) bpm = t->getBpm(); }

            te::Edit& edit;
            juce::ValueTree tree;
            std::atomic<double> bpm { 120.0 };
        };

        double getDelaySeconds (float sync, float ms) const
        {
            static constexpr double beats[] = { 0.0, 2.0, 1.5, 1.0, 0.75, 0.5, 1.0 / 3.0, 0.25 };
            const auto index = juce::jlimit (0, 7, juce::roundToInt (sync));
            return index == 0 ? ms * 0.001 : juce::jmin (maxSeconds, beats[index] * 60.0 / tempo.bpm);
        }

        void prepare (double sr) override
        {
            for (auto& line : lines)
                line.setSize ((int) (maxSeconds * sr) + 1);

            tempo.update();
            started = false;
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();

            filter[0] = filter[1] = 0.0f;
            started = false;
        }

        void render (float* l, float* r, int n, const float* v) override
        {
            // Quand le temps change, on passe d'un écart à l'autre en fondu : pas d'effet de bande qui accélère.
            const auto wanted = (float) juce::jmax (1.0, getDelaySeconds (v[0], v[1]) * rate);

            if (! started)
            {
                delayNow = delayNext = wanted;
                fade = 1.0f;
                started = true;
            }
            else if (fade >= 1.0f && std::abs (wanted - delayNext) > 0.5f)
            {
                delayNow = delayNext;
                delayNext = wanted;
                fade = 0.0f;
            }

            const auto feedback = v[2] * 0.01f, tone = lowPassCoefficient (v[3], rate), step = (float) (1.0 / (0.04 * rate));
            const WetDry mix (v[4]);
            const bool pingPong = v[5] >= 0.5f;

            for (int i = 0; i < n; ++i)
            {
                std::array<float, 2> echo;

                for (size_t c = 0; c < 2; ++c)
                {
                    // On lit avant d'écrire : un écart de N échantillons correspond donc à N - 1 dans la mémoire.
                    auto out = lines[c].read (delayNext - 1.0f);

                    if (fade < 1.0f)
                        out = lines[c].read (delayNow - 1.0f) * (1.0f - fade) + out * fade;

                    echo[c] = filter[c] += (out - filter[c]) * tone;
                }

                fade = juce::jmin (1.0f, fade + step);

                if (pingPong)
                {
                    lines[0].push (0.5f * (l[i] + r[i]) + echo[1] * feedback);
                    lines[1].push (echo[0] * juce::jmax (feedback, 0.01f));
                }
                else
                {
                    lines[0].push (l[i] + echo[0] * feedback);
                    lines[1].push (r[i] + echo[1] * feedback);
                }

                l[i] = l[i] * mix.dry + echo[0] * mix.wet;
                r[i] = r[i] * mix.dry + echo[1] * mix.wet;
            }
        }

        static constexpr double maxSeconds = 4.0;
        TempoWatcher tempo;
        std::array<DelayLine, 2> lines;
        std::array<float, 2> filter {};
        float delayNow = 1.0f, delayNext = 1.0f, fade = 1.0f;
        bool started = false;
    };

    //==============================================================================
    /** Réverbération à 8 lignes à retard mélangées entre elles (réseau de Hadamard),
        précédées de diffuseurs qui rendent le son dense dès le début. */
    class ReverbEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioReverb";
        explicit ReverbEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)) {}

        double getTailLength() const override   { return isOn() ? getValue (0) * 1.2 + getValue (1) * 0.001 : 0.0; }

    private:
        static constexpr size_t numLines = 8, numDiffusers = 4;

        struct Diffuser
        {
            DelayLine line;
            size_t length = 1;

            float process (float x, float g)
            {
                const auto delayed = line.at (length - 1);
                const auto in = x - g * delayed;
                line.push (in);
                return delayed + g * in;
            }
        };

        void prepare (double sr) override
        {
            static constexpr double lineMs[] = { 29.7, 34.1, 39.3, 43.7, 50.3, 56.9, 63.1, 70.9 };
            static constexpr double diffuserMs[2][numDiffusers] = { { 4.77, 3.59, 12.73, 9.31 }, { 4.31, 3.23, 13.61, 8.57 } };

            for (size_t i = 0; i < numLines; ++i)
            {
                lengths[i] = (float) (lineMs[i] * 0.001 * sr);
                lines[i].setSize ((int) lengths[i] + (int) (0.002 * sr) + 4);
            }

            for (size_t c = 0; c < 2; ++c)
            {
                preDelay[c].setSize ((int) (0.21 * sr));

                for (size_t d = 0; d < numDiffusers; ++d)
                {
                    diffusers[c][d].length = (size_t) juce::jmax (1.0, diffuserMs[c][d] * 0.001 * sr);
                    diffusers[c][d].line.setSize ((int) diffusers[c][d].length + 1);
                }
            }

            lowCut.highPass (160.0, 0.707, sr);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();

            for (size_t c = 0; c < 2; ++c)
            {
                preDelay[c].clear();
                lowCutMemory[c] = {};

                for (auto& d : diffusers[c])
                    d.line.clear();
            }

            damping.fill (0.0f);
            phase = 0.0;
        }

        void render (float* l, float* r, int n, const float* v) override
        {
            const auto damp = lowPassCoefficient (v[2], rate);
            const auto pre = (float) (v[1] * 0.001 * rate);
            const WetDry mix (v[3]);
            std::array<float, numLines> gains, reads;
            float energy = 0.0f;

            for (size_t i = 0; i < numLines; ++i)
            {
                gains[i] = (float) std::pow (10.0, -3.0 * lengths[i] / (v[0] * rate));
                energy += gains[i] * gains[i] / (float) numLines;

                // Les longueurs bougent très lentement : sans cela, une longue réverbération sonne métallique.
                const auto wave = std::sin (phase * (0.31 + 0.07 * (double) i) + (double) i * 0.8);
                reads[i] = lengths[i] + (float) (wave * 0.00025 * rate);
            }

            phase += juce::MathConstants<double>::twoPi * n / rate;

            // Une longue réverbération accumule plus d'énergie : on compense pour garder le même volume.
            const auto level = mix.wet * 1.4f * std::sqrt (juce::jmax (0.02f, 1.0f - energy));

            for (int i = 0; i < n; ++i)
            {
                std::array<float, 2> in { l[i], r[i] };

                for (size_t c = 0; c < 2; ++c)
                {
                    preDelay[c].push (lowCutMemory[c].process (lowCut, in[c]));
                    in[c] = preDelay[c].read (pre);

                    for (size_t d = 0; d < numDiffusers; ++d)
                        in[c] = diffusers[c][d].process (in[c], d < 2 ? 0.75f : 0.625f);
                }

                std::array<float, numLines> x;

                for (size_t k = 0; k < numLines; ++k)
                {
                    damping[k] += (lines[k].read (reads[k] - 1.0f) - damping[k]) * damp;
                    x[k] = damping[k];
                }

                const auto wetLeft = x[0] - x[2] + x[4] - x[6], wetRight = x[1] - x[3] + x[5] - x[7];

                for (size_t half = 1; half < numLines; half *= 2)
                    for (size_t a = 0; a < numLines; ++a)
                        if ((a & half) == 0)
                        {
                            const auto p = x[a], q = x[a + half];
                            x[a] = p + q;
                            x[a + half] = p - q;
                        }

                for (size_t k = 0; k < numLines; ++k)
                    lines[k].push (in[k & 1] * 0.5f + x[k] * 0.35355339f * gains[k]);

                l[i] = l[i] * mix.dry + wetLeft * level;
                r[i] = r[i] * mix.dry + wetRight * level;
            }
        }

        std::array<DelayLine, numLines> lines;
        std::array<DelayLine, 2> preDelay;
        std::array<std::array<Diffuser, numDiffusers>, 2> diffusers;
        std::array<float, numLines> lengths {}, damping {};
        Biquad lowCut;
        std::array<BiquadMemory, 2> lowCutMemory;
        double phase = 0.0;
    };

    //==============================================================================
    /** Change la fréquence d'échantillonnage d'un flux, sans perdre la position exacte dans le temps. */
    class StreamResampler
    {
    public:
        void prepare (double sourceRate, double targetRate)
        {
            step = sourceRate / targetRate;
            cutoff = juce::jmin (1.0, targetRate / sourceRate);
            reach = (int) std::ceil (halfWidth / cutoff);
            table.resize ((size_t) (halfWidth * resolution) + 2);

            for (size_t i = 0; i < table.size(); ++i)
            {
                const auto x = (double) i / resolution, t = x / halfWidth, pi = juce::MathConstants<double>::pi;
                const auto window = t >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos (pi * t) + 0.08 * std::cos (2.0 * pi * t);
                table[i] = (float) ((x == 0.0 ? 1.0 : std::sin (pi * x) / (pi * x)) * window);
            }

            history.reserve (8192);
            clear();
        }

        void clear()
        {
            history.assign ((size_t) reach, 0.0f);      // silence avant le premier échantillon
            position = reach;
        }

        int getReach() const        { return reach; }

        template <typename Output>
        void process (float input, Output&& output)
        {
            history.push_back (input);

            while ((int) position + reach < (int) history.size())
            {
                output (interpolate());
                position += step;
            }

            // On garde seulement le passé encore utile.
            if (history.size() >= 4096)
            {
                const auto used = (int) position - reach;
                history.erase (history.begin(), history.begin() + used);
                position -= used;
            }
        }

    private:
        float interpolate() const
        {
            const auto centre = (int) position;
            const auto fraction = position - centre;

            if (cutoff == 1.0 && fraction == 0.0)
                return history[(size_t) centre];

            double sum = 0.0;

            for (int i = 1 - reach; i <= reach; ++i)
            {
                const auto x = std::abs (i - fraction) * cutoff * resolution;
                const auto index = (size_t) x;

                if (index + 1 < table.size())
                    sum += history[(size_t) (centre + i)] * (table[index] + (table[index + 1] - table[index]) * (x - (double) index));
            }

            return (float) (sum * cutoff);
        }

        static constexpr int halfWidth = 16, resolution = 512;
        double step = 1.0, cutoff = 1.0, position = 0.0;
        int reach = halfWidth;
        std::vector<float> table, history;
    };

    //==============================================================================
    /** Suppression du bruit avec RNNoise, un petit réseau de neurones qui reconnaît la voix. */
    class DenoiseEffect  : public StudioEffect
    {
    public:
        static constexpr const char* xmlTypeName = "studioDenoise";
        explicit DenoiseEffect (te::PluginCreationInfo i) : StudioEffect (i, infoFor (xmlTypeName)) {}

        /** Éteint, l'effet ne retarde plus rien : utile pour s'entendre en chantant. */
        double getLatencySeconds() override     { return isOn() ? getLatencySamples (sampleRate) / sampleRate : 0.0; }

    private:
        static constexpr int frame = 480;                           // 10 ms à 48 kHz, imposé par RNNoise
        static constexpr double modelRate = 48000.0, modelDelay = 0.02;

        /** Réserve de départ : une trame, plus ce que les deux changements de fréquence lisent en avance. */
        static int getFill (double sr)              { return juce::roundToInt (0.01 * sr) + 2 * (int) std::ceil (16.0 * juce::jmax (1.0, sr / modelRate)) + 8; }
        static int getLatencySamples (double sr)    { return getFill (sr) + juce::roundToInt (modelDelay * sr); }

        struct Channel
        {
            Channel() : model (rnnoise_create (nullptr), &rnnoise_destroy) {}

            void prepare (double sr)
            {
                toModel.prepare (sr, modelRate);
                fromModel.prepare (modelRate, sr);
                output.setSize ((int) sr);
                dry.setSize ((int) sr);
                clear (sr);
            }

            void clear (double sr)
            {
                if (model != nullptr)
                    rnnoise_init (model.get(), nullptr);

                toModel.clear();
                fromModel.clear();
                output.clear();
                dry.clear();
                filled = 0;
                waiting = getFill (sr);
            }

            void copyStateFrom (const Channel& other)
            {
                if (model != nullptr && other.model != nullptr)
                    std::memcpy (model.get(), other.model.get(), (size_t) rnnoise_get_size());

                toModel = other.toModel;
                fromModel = other.fromModel;
                output = other.output;
                dry = other.dry;
                input = other.input;
                filled = other.filled;
                waiting = other.waiting;
            }

            float process (float x, float amount, size_t latency)
            {
                dry.push (x);

                toModel.process (x, [this] (float s)
                {
                    input[(size_t) filled++] = s * 32768.0f;

                    if (filled == frame)
                    {
                        filled = 0;
                        std::array<float, frame> cleaned {};

                        if (model != nullptr)
                            rnnoise_process_frame (model.get(), cleaned.data(), input.data());

                        for (auto c : cleaned)
                            fromModel.process (c / 32768.0f, [this] (float y) { output.push (y); ++waiting; });
                    }
                });

                // "waiting" vaut toujours au moins 1 ici : la réserve de départ couvre le pire des cas.
                const auto wet = waiting > 0 ? output.at ((size_t) --waiting) : 0.0f;
                const auto original = dry.at (latency);
                return original + (wet - original) * amount;
            }

            std::unique_ptr<DenoiseState, decltype (&rnnoise_destroy)> model;
            StreamResampler toModel, fromModel;
            DelayLine output, dry;
            std::array<float, frame> input {};
            int filled = 0, waiting = 0;
        };

        void prepare (double sr) override
        {
            for (auto& c : channels)
                c.prepare (sr);
        }

        void clear() override
        {
            for (auto& c : channels)
                c.clear (rate);

            identical = true;
        }

        void render (float* l, float* r, int n, const float* v) override
        {
            const auto latency = (size_t) getLatencySamples (rate);
            const auto amount = v[0] * 0.01f;

            // Une voix enregistrée en mono arrive en double : un seul calcul suffit tant que les deux côtés sont égaux.
            if (identical && ! std::equal (l, l + n, r))
            {
                identical = false;
                channels[1].copyStateFrom (channels[0]);
            }

            for (int i = 0; i < n; ++i)
                l[i] = channels[0].process (l[i], amount, latency);

            if (identical)
                std::copy (l, l + n, r);
            else
                for (int i = 0; i < n; ++i)
                    r[i] = channels[1].process (r[i], amount, latency);
        }

        std::array<Channel, 2> channels;
        bool identical = true;
    };
}

//==============================================================================
float getEqResponseDb (const float* values, double frequency, double sampleRate)
{
    EqFilters eq;
    eq.update (values, sampleRate);
    double db = 0.0;

    for (auto& f : eq.filters)
        db += f.gainDbAt (frequency, sampleRate);

    return (float) db;
}

void registerEffects (te::Engine& engine)
{
    auto& manager = engine.getPluginManager();
    manager.createBuiltInType<DenoiseEffect>();
    manager.createBuiltInType<AutotuneEffect>();
    manager.createBuiltInType<EqEffect>();
    manager.createBuiltInType<CompressorEffect>();
    manager.createBuiltInType<DelayEffect>();
    manager.createBuiltInType<ReverbEffect>();
}
