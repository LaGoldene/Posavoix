// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "ProjectKey.h"

const juce::Identifier ProjectKey::type ("TONALITE");

namespace
{
    const juce::Identifier manualProp ("manuel"), fileProp ("fichier"), statusProp ("resultat"), chancesProp ("chances"),
                           tuningProp ("accord"), secondsProp ("duree"), sectionType ("PASSAGE"), startProp ("debut"), endProp ("fin"), keyProp ("tonalite"),
                           soundType ("SON"), wantedProp ("demande"), manualFileProp ("manuelPour");
    constexpr int maxSounds = 32;

    constexpr const char* statusNames[] = { "sur", "memesNotes", "probable", "incertain", "sansNotes", "court", "rate" };

    juce::ValueTree find (const te::Edit& edit)     { return edit.state.getChildWithName (ProjectKey::type); }

    bool plays (const te::WaveAudioClip& clip, const juce::String& fileName)
    {
        const auto source = clip.state[te::IDs::source].toString();

        if (! source.endsWith (fileName))
            return false;

        const auto before = source.length() - fileName.length() - 1;
        return before < 0 || source[before] == '/' || source[before] == '\\';
    }

    /** Toutes les analyses gardées, dans l'ordre où elles ont été faites. */
    std::vector<juce::ValueTree> getAll (const te::Edit& edit)
    {
        std::vector<juce::ValueTree> all;
        const auto state = find (edit);

        if (state.hasProperty (statusProp))     // les premiers projets de la version 0.6 n'en gardaient qu'une, écrite ici
            all.push_back (state);

        for (auto s : state)
            if (s.hasType (soundType))
                all.push_back (s);

        return all;
    }

    std::optional<KeyAnalysis> readAnalysis (const juce::ValueTree& state)
    {
        const auto status = juce::StringArray (statusNames, (int) std::size (statusNames)).indexOf (state[statusProp].toString());

        if (status < 0)
            return {};

        KeyAnalysis a;
        a.status = (KeyAnalysis::Status) status;
        a.tuning = (float) state[tuningProp];
        a.tuningIsClear = a.tuning != 0.0f;
        a.seconds = (double) state[secondsProp];
        const auto chances = juce::StringArray::fromTokens (state[chancesProp].toString(), " ", {});

        for (int i = 0; i < juce::jmin (24, chances.size()); ++i)
            a.chances[(size_t) i] = juce::jlimit (0.0f, 1.0f, chances[i].getFloatValue());

        for (auto s : state)
            if (const auto key = (int) s[keyProp]; s.hasType (sectionType) && juce::isPositiveAndBelow (key, 24))
                a.sections.push_back ({ (double) s[startProp], (double) s[endProp], MusicalKey::fromIndex (key), {} });

        if (a.hasKey() && (chances.size() != 24 || a.sections.empty()))
            return {};

        return a;
    }

    /** L'analyse qui compte : celle que le musicien a demandée, sinon la première qui soit crédible, parmi les sons présents. */
    juce::ValueTree findCurrent (const te::Edit& edit)
    {
        juce::ValueTree best;
        int bestRank = 0;

        for (auto& s : getAll (edit))
        {
            using Status = KeyAnalysis::Status;
            const auto status = (Status) juce::StringArray (statusNames, (int) std::size (statusNames)).indexOf (s[statusProp].toString());
            const int rank = s[wantedProp] ? 4 : status <= Status::likely ? 3 : status == Status::unsure ? 2 : 1;

            if (rank > bestRank && ProjectKey::hasClip (edit, s[fileProp].toString()))
            {
                best = s;
                bestRank = rank;
            }
        }

        return best;
    }

    /** « 0=21 48.5=3 » : à chaque instant, le numéro de la tonalité. */
    juce::String write (const ProjectKey::Timeline& steps)
    {
        juce::StringArray parts;

        for (auto& s : steps)
            parts.add (juce::String (s.start, 3) + "=" + juce::String (s.key.toIndex()));

        return parts.joinIntoString (" ");
    }

    /** Met les étapes dans l'ordre et enlève celles qui ne changent rien. Un projet modifié à la main ne doit rien casser. */
    ProjectKey::Timeline tidy (ProjectKey::Timeline steps)
    {
        std::stable_sort (steps.begin(), steps.end(), [] (auto& a, auto& b) { return a.start < b.start; });
        ProjectKey::Timeline result;

        for (auto s : steps)
        {
            if (! std::isfinite (s.start) || s.key.root < 0 || s.key.root > 11)
                continue;

            s.start = result.empty() ? 0.0 : juce::jmax (0.0, s.start);

            if (! result.empty() && s.start - result.back().start < 0.001)
                result.back() = s;
            else if (result.empty() || result.back().key != s.key)
                result.push_back (s);

            if ((int) result.size() >= ProjectKey::maxSteps)
                break;
        }

        return result;
    }

    ProjectKey::Timeline read (const juce::String& text)
    {
        ProjectKey::Timeline steps;

        for (auto& part : juce::StringArray::fromTokens (text, " ", {}))
        {
            const auto number = part.fromFirstOccurrenceOf ("=", false, false);
            const auto i = number.getIntValue();

            if (number.isNotEmpty() && number.containsOnly ("0123456789") && juce::isPositiveAndBelow (i, 24))
                steps.push_back ({ part.upToFirstOccurrenceOf ("=", false, false).getDoubleValue(), MusicalKey::fromIndex (i) });
        }

        return tidy (steps);
    }
}

//==============================================================================
juce::Array<te::WaveAudioClip*> ProjectKey::findClips (const te::Edit& edit, const juce::String& fileName)
{
    juce::Array<te::WaveAudioClip*> clips;

    if (fileName.isNotEmpty())
        for (auto track : te::getAudioTracks (edit))
            for (auto clip : track->getClips())
                if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && plays (*wave, fileName))
                    clips.add (wave);

    std::stable_sort (clips.begin(), clips.end(), [] (auto a, auto b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    return clips;
}

bool ProjectKey::hasClip (const te::Edit& edit, const juce::String& fileName)
{
    if (fileName.isNotEmpty())
        for (auto track : te::getAudioTracks (edit))
            for (auto clip : track->getClips())
                if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && plays (*wave, fileName))
                    return true;

    return false;
}

ProjectKey::Timeline ProjectKey::getTimeline (const te::Edit& edit)
{
    if (const auto manual = read (find (edit)[manualProp].toString()); ! manual.empty())
        return manual;

    const auto state = findCurrent (edit);
    const auto analysis = readAnalysis (state);

    if (! analysis.has_value() || ! analysis->isUsable())
        return {};

    // L'analyse connaît les instants dans le fichier son : on les retrouve sur la ligne de temps à travers les clips, même déplacés ou coupés.
    Timeline steps;

    if (analysis->changesKey())
        for (auto clip : findClips (edit, state[fileProp].toString()))
        {
            const auto position = clip->getPosition();
            const auto start = position.getStart().inSeconds(), offset = position.getOffset().inSeconds(), end = offset + position.getLength().inSeconds();

            for (auto& s : analysis->sections)
                if (s.start < end && s.end > offset)
                    steps.push_back ({ start + juce::jmax (0.0, s.start - offset), s.key });
        }

    if (steps.empty())
        steps.push_back ({ 0.0, analysis->getBest() });

    return tidy (steps);
}

const ProjectKey::Step* ProjectKey::getStepAt (const Timeline& steps, double time)
{
    const Step* found = nullptr;

    for (auto& s : steps)
        if (found == nullptr || s.start <= time + 1.0e-6)
            found = &s;

    return found;
}

std::optional<MusicalKey> ProjectKey::getKeyAt (const te::Edit& edit, double time)
{
    const auto steps = getTimeline (edit);
    const auto step = getStepAt (steps, time);
    return step != nullptr ? std::optional (step->key) : std::nullopt;
}

bool ProjectKey::isChosenByHand (const te::Edit& edit)
{
    return ! read (find (edit)[manualProp].toString()).empty();
}

void ProjectKey::setByHand (te::Edit& edit, Timeline steps)
{
    auto state = edit.state.getOrCreateChildWithName (type, nullptr);

    if (steps = tidy (std::move (steps)); steps.empty())
    {
        state.removeProperty (manualProp, &edit.getUndoManager());
        state.removeProperty (manualFileProp, &edit.getUndoManager());
        return;
    }

    state.setProperty (manualFileProp, getAnalysedFile (edit), &edit.getUndoManager());
    state.setProperty (manualProp, write (steps), &edit.getUndoManager());
}

bool ProjectKey::isChoiceOutdated (const te::Edit& edit)
{
    const auto file = find (edit)[manualFileProp].toString();
    return isChosenByHand (edit) && file.isNotEmpty() && ! hasClip (edit, file);
}

//==============================================================================
std::optional<KeyAnalysis> ProjectKey::getAnalysis (const te::Edit& edit)       { return readAnalysis (findCurrent (edit)); }
juce::String ProjectKey::getAnalysedFile (const te::Edit& edit)                 { return findCurrent (edit)[fileProp].toString(); }

std::optional<KeyAnalysis> ProjectKey::getAnalysisOf (const te::Edit& edit, const juce::String& fileName)
{
    for (auto& s : getAll (edit))
        if (s[fileProp].toString() == fileName)
            return readAnalysis (s);

    return {};
}

void ProjectKey::setAnalysis (te::Edit& edit, const KeyAnalysis& a, const juce::String& fileName, bool wanted)
{
    auto root = edit.state.getOrCreateChildWithName (type, nullptr);

    if (root.hasProperty (statusProp))      // l'ancienne écriture rejoint la liste
    {
        juce::ValueTree old (soundType);

        for (auto& p : { fileProp, statusProp, chancesProp, tuningProp, secondsProp })
        {
            old.setProperty (p, root[p], nullptr);
            root.removeProperty (p, nullptr);
        }

        for (int i = root.getNumChildren(); --i >= 0;)
            if (auto section = root.getChild (i); section.hasType (sectionType))
            {
                root.removeChild (i, nullptr);
                old.addChild (section, 0, nullptr);
            }

        root.addChild (old, 0, nullptr);
    }

    juce::StringArray chances;

    for (auto c : a.chances)
        chances.add (juce::String (c, 4));

    juce::ValueTree state (soundType, { { fileProp, fileName }, { statusProp, statusNames[(int) a.status] }, { chancesProp, chances.joinIntoString (" ") },
                                        { tuningProp, a.tuningIsClear ? a.tuning : 0.0f }, { secondsProp, a.seconds } });

    for (auto& s : a.sections)
        state.appendChild (juce::ValueTree (sectionType, { { startProp, s.start }, { endProp, s.end }, { keyProp, s.key.toIndex() } }), nullptr);

    if (wanted)
    {
        for (auto s : root)
            s.removeProperty (wantedProp, nullptr);

        state.setProperty (wantedProp, true, nullptr);
    }

    // Une nouvelle analyse du même son prend la place de l'ancienne.
    for (int i = root.getNumChildren(); --i >= 0;)
        if (root.getChild (i)[fileProp].toString() == fileName)
        {
            root.removeChild (i, nullptr);
            root.addChild (state, i, nullptr);
            return;
        }

    root.appendChild (state, nullptr);

    // On oublie d'abord les sons qui ne sont plus là.
    for (int i = 0; root.getNumChildren() > maxSounds && i < root.getNumChildren();)
        if (! hasClip (edit, root.getChild (i)[fileProp].toString()))
            root.removeChild (i, nullptr);
        else
            ++i;
}

bool ProjectKey::needsAnalysis (const te::Edit& edit)
{
    if (isChosenByHand (edit))
        return isChoiceOutdated (edit);

    const auto analysis = getAnalysis (edit);
    return ! analysis.has_value() || ! analysis->isUsable();
}
