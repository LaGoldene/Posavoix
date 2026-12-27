// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "KeyFinder.h"
#include "KeyModel.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace
{
    constexpr auto lowestNote = KeyFinder::lowestNote, numNotes = KeyFinder::numNotes;
    constexpr int firstMiddle = 52, firstHigh = 67, firstTop = 84;

    //==============================================================================
    /** Réduit la fréquence du son : les notes utiles sont toutes sous 4 kHz. */
    class Reducer
    {
    public:
        explicit Reducer (int f) : factor (f), kernel ((size_t) (f == 1 ? 1 : 24 * f + 1))
        {
            const auto centre = (double) (kernel.size() - 1) * 0.5;
            double sum = 0.0;

            for (size_t i = 0; i < kernel.size(); ++i)
            {
                const auto x = ((double) i - centre) / factor * 0.86;
                const auto window = kernel.size() == 1 ? 1.0 : 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * ((double) i + 0.5) / (double) kernel.size());
                kernel[i] = (float) ((std::abs (x) < 1.0e-9 ? 1.0 : std::sin (std::numbers::pi * x) / (std::numbers::pi * x)) * window);
                sum += kernel[i];
            }

            for (auto& k : kernel)
                k = (float) (k / sum);

            history.assign (kernel.size(), 0.0f);
        }

        void process (const float* in, int num, std::vector<float>& out)
        {
            for (int i = 0; i < num; ++i)
            {
                history[position] = in[i];
                position = (position + 1) % history.size();

                if (++count < factor)
                    continue;

                count = 0;
                const auto first = history.size() - position;
                out.push_back (std::inner_product (kernel.begin(), kernel.begin() + (std::ptrdiff_t) first, history.begin() + (std::ptrdiff_t) position, 0.0f)
                                 + std::inner_product (kernel.begin() + (std::ptrdiff_t) first, kernel.end(), history.begin(), 0.0f));
            }
        }

    private:
        const int factor;
        std::vector<float> kernel, history;
        size_t position = 0;
        int count = 0;
    };

    //==============================================================================
    struct Peak { float note, size; };      // note au format MIDI, avec sa partie décimale

    /** Relève les sons tenus (les pointes du spectre) et laisse de côté le souffle et les percussions. */
    class PeakFinder
    {
    public:
        PeakFinder (int order, double sampleRate, double lowest, double highest)
            : fft (order), size (1 << order), rate (sampleRate), window ((size_t) size), data ((size_t) size * 2), sizes ((size_t) size / 2 + 1)
        {
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * i / size));

            first = std::max (3, (int) std::floor (lowest * size / rate));
            last = std::min (size / 2 - 3, (int) std::ceil (highest * size / rate));
        }

        /** centre : milieu de la tranche à regarder. Ce qui déborde du morceau compte comme du silence. */
        void find (const std::vector<float>& sound, juce::int64 centre, std::vector<Peak>& peaks, float& tonal, float& total)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            const auto start = centre - size / 2;

            for (int i = (int) std::max<juce::int64> (0, -start); i < size && start + i < (juce::int64) sound.size(); ++i)
                data[(size_t) i] = sound[(size_t) (start + i)] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (data.data(), true);
            const auto scale = 4.0f / (float) size;

            for (int i = first - 3; i <= last + 3; ++i)
                sizes[(size_t) i] = data[(size_t) i] * scale;

            // Le fond : la valeur du milieu dans chaque tiers d'octave.
            for (int from = first; from <= last;)
            {
                const auto to = std::min (last, std::max (from + 12, (int) ((float) from * 1.26f)));
                sorted.assign (sizes.begin() + from, sizes.begin() + to + 1);
                std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) (sorted.size() / 2), sorted.end());
                const auto floor = sorted[sorted.size() / 2];

                for (int i = from; i <= to; ++i)
                {
                    const auto m = sizes[(size_t) i];
                    total += m * m;

                    if (m <= floor * 3.0f || m < 1.0e-5f || m < sizes[(size_t) i - 1] || m <= sizes[(size_t) i + 1] || m < sizes[(size_t) i - 2] || m < sizes[(size_t) i + 2])
                        continue;

                    const auto a = std::log (sizes[(size_t) i - 1] + 1.0e-12f), b = std::log (m), c = std::log (sizes[(size_t) i + 1] + 1.0e-12f);
                    const auto shift = juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / (a - 2.0f * b + c - 1.0e-9f));
                    const auto frequency = ((double) i + shift) * rate / size;
                    peaks.push_back ({ (float) (69.0 + 12.0 * std::log2 (frequency / 440.0)), m - floor });
                    tonal += m * m * 3.0f;      // une pointe s'étale sur trois cases
                }

                from = to + 1;
            }
        }

    private:
        juce::dsp::FFT fft;
        const int size;
        const double rate;
        std::vector<float> window, data, sizes, sorted;
        int first, last;
    };

    //==============================================================================
    struct Peaks
    {
        std::vector<Peak> peaks;
        float tonal = 0.0f, total = 0.0f;
    };

    /** De combien le morceau est accordé à côté du la 440, entre -0,5 et 0,5 demi-ton. */
    std::pair<float, float> findTuning (const std::vector<Peaks>& moments)
    {
        std::vector<Peak> all;

        for (auto& m : moments)
            for (auto& p : m.peaks)
                if (p.note > 45.0f && p.note < 96.0f)
                    all.push_back (p);

        double x = 0.0, y = 0.0, weights = 0.0;

        for (auto& p : all)
        {
            const auto w = std::sqrt ((double) p.size), angle = 2.0 * std::numbers::pi * p.note;
            x += w * std::cos (angle);
            y += w * std::sin (angle);
            weights += w;
        }

        if (weights <= 0.0)
            return { 0.0f, 0.0f };

        return { (float) (std::atan2 (y, x) / (2.0 * std::numbers::pi)), (float) (std::hypot (x, y) / weights) };
    }

    using Notes = std::array<float, 12>;

    void makeLargestOne (Notes& n)
    {
        if (const auto top = *std::max_element (n.begin(), n.end()); top > 0.0f)
            for (auto& v : n)
                v /= top;
    }

    KeyFinder::Moment makeMoment (const Peaks& found, float tuning)
    {
        KeyFinder::Moment m;
        m.tonal = found.tonal;
        m.total = found.total;

        for (auto& p : found.peaks)
        {
            const auto n = p.note - tuning;
            const auto nearest = juce::roundToInt (n), i = nearest - lowestNote;

            if (i >= 0 && i < numNotes)
                m.notes[(size_t) i] = std::max (m.notes[(size_t) i], p.size * std::pow (std::cos ((n - (float) nearest) * std::numbers::pi_v<float>), 2.0f));
        }

        return m;
    }

    void addMoment (KeyFinder::Block& block, const KeyFinder::Moment& moment, float loudest)
    {
        const auto& notes = moment.notes;
        block.tonal += moment.tonal;
        block.total += moment.total;
        const auto top = *std::max_element (notes.begin(), notes.end());

        if (top <= 0.0f || moment.total <= 0.0f)
            return;

        // Les passages forts comptent plus, mais une introduction douce compte aussi.
        const auto weight = std::sqrt (std::sqrt (moment.total) / loudest);
        std::array<Notes, 4> parts {};
        Notes all {};

        for (int i = 0; i < numNotes; ++i)
        {
            const auto note = lowestNote + i, part = note < firstMiddle ? 0 : note < firstHigh ? 1 : note < firstTop ? 2 : 3;
            const auto v = std::sqrt (notes[(size_t) i] / top);
            parts[(size_t) part][(size_t) (note % 12)] += v;

            if (part > 0)
                all[(size_t) (note % 12)] += v;
        }

        for (auto& p : parts)
            makeLargestOne (p);

        makeLargestOne (all);
        auto bass = parts[0];

        for (auto& v : bass)
            v = v * v * v;

        for (size_t n = 0; n < 12; ++n)
        {
            for (size_t p = 0; p < 4; ++p)
                block.notes[p][n] += weight * parts[p][n];

            for (size_t above = 0; above < 12; ++above)
                block.notes[4 + above][n] += weight * bass[n] * all[(n + above) % 12];

            // Les accords parfaits, majeurs puis mineurs, et les notes nettement présentes.
            const auto fifth = all[(n + 7) % 12], major = all[(n + 4) % 12], minor = all[(n + 3) % 12];
            block.notes[16][n] += weight * all[n] * fifth * major;
            block.notes[17][n] += weight * all[n] * fifth * minor;
            block.notes[18][n] += weight * all[n] * all[n] * all[n];
            block.notes[19][n] += all[n] > 0.35f ? weight : 0.0f;
        }
    }
}

//==============================================================================
void KeyFinder::Block::add (const Block& other)
{
    for (size_t c = 0; c < notes.size(); ++c)
        for (size_t n = 0; n < 12; ++n)
            notes[c][n] += other.notes[c][n];

    tonal += other.tonal;
    total += other.total;
}

KeyFinder::Measures KeyFinder::measure (juce::AudioFormatReader& reader, const Progress& progress)
{
    Measures result;

    if (reader.sampleRate < 8000.0 || reader.lengthInSamples <= 0 || reader.numChannels == 0)
        return result;

    result.seconds = (double) reader.lengthInSamples / reader.sampleRate;
    const auto length = std::min (reader.lengthInSamples, (juce::int64) (reader.sampleRate * 1200.0));     // vingt minutes suffisent

    const auto factor = std::max (1, juce::roundToInt (reader.sampleRate / 11025.0));
    const auto rate = reader.sampleRate / factor;
    Reducer reducer (factor);
    std::vector<float> sound;
    sound.reserve ((size_t) (length / factor + 1));
    juce::AudioBuffer<float> buffer (std::min (2, (int) reader.numChannels), 65536);

    for (juce::int64 at = 0; at < length; at += buffer.getNumSamples())
    {
        const auto num = (int) std::min<juce::int64> (buffer.getNumSamples(), length - at);

        // Beaucoup de MP3 s'arrêtent un peu avant la durée qu'ils annoncent : on garde ce qui a été lu.
        const auto finished = ! reader.read (&buffer, 0, num, at, true, true);

        if (buffer.getNumChannels() > 1)
        {
            buffer.addFrom (0, 0, buffer, 1, 0, num);
            buffer.applyGain (0, 0, num, 0.5f);
        }

        // Un fichier abîmé peut contenir des valeurs impossibles.
        for (auto s = buffer.getWritePointer (0), end = s + num; s != end; ++s)
            if (! std::isfinite (*s) || std::abs (*s) > 100.0f)
                *s = 0.0f;

        reducer.process (buffer.getReadPointer (0), num, sound);

        if (finished)
            break;

        if (progress && ! progress (0.4f * (float) at / (float) length))
            return result;
    }

    // Une tranche longue pour séparer les basses, une plus courte pour suivre les accords.
    PeakFinder low (14, rate, 38.0, 230.0), high (13, rate, 230.0, std::min (3600.0, rate * 0.46));
    const auto hop = juce::roundToInt (rate * 0.3);
    std::vector<Peaks> moments ((size_t) std::max (1, (int) (sound.size() / (size_t) hop)));

    for (size_t i = 0; i < moments.size(); ++i)
    {
        auto& m = moments[i];
        const auto centre = (juce::int64) (i * (size_t) hop + (size_t) hop / 2);
        low.find (sound, centre, m.peaks, m.tonal, m.total);
        high.find (sound, centre, m.peaks, m.tonal, m.total);

        if (progress && i % 32 == 0 && ! progress (0.4f + 0.6f * (float) i / (float) moments.size()))
            return result;
    }

    std::tie (result.tuning, result.tuningClarity) = findTuning (moments);

    for (auto& m : moments)
        result.moments.push_back (makeMoment (m, result.tuning));

    result.ok = true;
    return result;
}

std::vector<KeyFinder::Block> KeyFinder::makeBlocks (const Measures& measures)
{
    std::vector<Block> blocks;
    float loudest = 0.0f;

    for (auto& m : measures.moments)
        loudest = std::max (loudest, std::sqrt (m.total));

    if (loudest < 1.0e-4f)
        return blocks;

    const auto perBlock = (size_t) juce::roundToInt (blockSeconds / 0.3);

    for (size_t i = 0; i < measures.moments.size(); ++i)
    {
        if (i % perBlock == 0)
            blocks.emplace_back();

        addMoment (blocks.back(), measures.moments[i], loudest);
    }

    return blocks;
}

//==============================================================================
KeyChances KeyFinder::getChances (const Block& block)
{
    // Chaque famille de canaux est ramenée à la même échelle : le résultat ne dépend ni du volume ni de la durée.
    static constexpr int groups[][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 16 }, { 16, 18 }, { 18, 19 }, { 19, 20 } };
    auto x = block.notes;

    for (auto& g : groups)
    {
        double sum = 0.0;

        for (int c = g[0]; c < g[1]; ++c)
            sum += std::accumulate (x[(size_t) c].begin(), x[(size_t) c].end(), 0.0);

        for (int c = g[0]; c < g[1]; ++c)
            for (auto& v : x[(size_t) c])
                v = sum > 1.0e-9 ? (float) (v / sum * (g[1] - g[0]) * 12) - 1.0f : 0.0f;
    }

    // Les mêmes réglages servent pour les douze notes : seule la note de départ change.
    std::array<std::array<float, 12>, KeyModel::numHidden> hidden;

    for (int h = 0; h < KeyModel::numHidden; ++h)
        for (int n = 0; n < 12; ++n)
        {
            float sum = KeyModel::hiddenBias[h];

            for (int c = 0; c < numChannels; ++c)
                for (int k = 0; k < 12; ++k)
                    sum += x[(size_t) c][(size_t) ((n + k) % 12)] * KeyModel::hidden[(h * numChannels + c) * 12 + k];

            hidden[(size_t) h][(size_t) n] = std::tanh (sum / KeyModel::scale);
        }

    KeyChances result;

    for (int mode = 0; mode < 2; ++mode)
        for (int n = 0; n < 12; ++n)
        {
            float sum = KeyModel::outputBias[mode];

            for (int h = 0; h < KeyModel::numHidden; ++h)
                for (int k = 0; k < 12; ++k)
                    sum += hidden[(size_t) h][(size_t) ((n + k) % 12)] * KeyModel::output[(mode * KeyModel::numHidden + h) * 12 + k];

            result[(size_t) (mode * 12 + n)] = sum / KeyModel::scale;
        }

    const auto top = *std::max_element (result.begin(), result.end());
    float total = 0.0f;

    for (auto& v : result)
        total += (v = std::exp (v - top));

    for (auto& v : result)
        v /= total;

    return result;
}

KeyAnalysis::Status KeyFinder::judge (const KeyChances& chances)
{
    const auto best = MusicalKey::fromIndex ((int) (std::max_element (chances.begin(), chances.end()) - chances.begin()));

    if (chances[(size_t) best.toIndex()] >= 0.7f && chances[(size_t) best.getRelative().toIndex()] <= 0.1f)
        return KeyAnalysis::Status::sure;

    // Ces seuils viennent des morceaux de réglage : au-dessus de 0,75 les notes étaient justes plus de huit fois sur dix, au-dessus de 0,6 trois fois sur quatre.
    const auto notes = KeyAnalysis::getNotesChance (chances, best);
    return notes >= 0.75f ? KeyAnalysis::Status::sameNotes : notes >= 0.6f ? KeyAnalysis::Status::likely : KeyAnalysis::Status::unsure;
}

namespace
{
    struct Span { int first, last; };       // blocs, last non compris

    KeyFinder::Block addUp (const std::vector<KeyFinder::Block>& blocks, int first, int last)
    {
        KeyFinder::Block sum;

        for (int i = std::max (0, first); i < std::min (last, (int) blocks.size()); ++i)
            sum.add (blocks[(size_t) i]);

        return sum;
    }

    /** Les chances sur tout un passage : la moyenne des réponses toutes les 15 secondes, chacune sur 30 secondes. Un morceau dont les
        parties se contredisent donne ainsi une réponse prudente. */
    KeyChances getAverage (const std::vector<KeyFinder::Block>& blocks, Span span)
    {
        constexpr int window = 10;
        const auto length = span.last - span.first;
        KeyChances sum {};
        int count = 0;

        for (int i = 0; i < std::max (1, length - window / 2); i += window / 2, ++count)
        {
            const auto chances = KeyFinder::getChances (addUp (blocks, span.first + i, std::min (span.last, span.first + i + window)));

            for (size_t k = 0; k < sum.size(); ++k)
                sum[k] += chances[k];
        }

        for (auto& v : sum)
            v /= (float) count;

        return sum;
    }

    MusicalKey getMostLikely (const KeyChances& c)
    {
        return MusicalKey::fromIndex ((int) (std::max_element (c.begin(), c.end()) - c.begin()));
    }

    /** Vrai pour deux tonalités qui n'ont qu'une note de différence : beaucoup de morceaux vont et viennent de l'une à l'autre sans changer de tonalité. */
    bool areNeighbours (MusicalKey a, MusicalKey b)
    {
        const auto ra = a.minor ? a.getRelative().root : a.root, rb = b.minor ? b.getRelative().root : b.root;
        return (ra - rb + 12) % 12 == 5 || (ra - rb + 12) % 12 == 7;
    }

    /** Découpe le morceau là où sa tonalité change vraiment. Au moindre doute, il reste en un seul passage. */
    std::vector<Span> findSpans (const std::vector<KeyFinder::Block>& blocks)
    {
        const auto num = (int) blocks.size();
        constexpr int shortestSpan = 5;     // 15 secondes

        if (num < shortestSpan * 2)
            return { { 0, num } };

        // Le chemin le plus probable d'une tonalité à l'autre, sachant qu'un changement est rare.
        constexpr float costOfChange = 7.0f;
        std::vector<std::array<int, 24>> from ((size_t) num);
        std::array<float, 24> score {};

        for (int i = 0; i < num; ++i)
        {
            const auto chances = KeyFinder::getChances (addUp (blocks, i - 2, i + 3));
            const auto best = (int) (std::max_element (score.begin(), score.end()) - score.begin());
            auto next = score;

            for (int k = 0; k < 24; ++k)
            {
                const auto change = score[(size_t) best] - costOfChange > score[(size_t) k];
                from[(size_t) i][(size_t) k] = change ? best : k;
                next[(size_t) k] = (change ? score[(size_t) best] - costOfChange : score[(size_t) k]) + std::log (chances[(size_t) k] + 0.01f);
            }

            score = next;
        }

        std::vector<int> path ((size_t) num);
        auto key = (int) (std::max_element (score.begin(), score.end()) - score.begin());

        for (int i = num; --i >= 0;)
        {
            path[(size_t) i] = key;
            key = from[(size_t) i][(size_t) key];
        }

        std::vector<Span> spans;

        for (int i = 0; i < num; ++i)
        {
            if (i == 0 || path[(size_t) i] != path[(size_t) i - 1])
                spans.push_back ({ i, i });

            spans.back().last = i + 1;
        }

        // Deux passages voisins ne restent séparés que si chacun est assez long, assez clair, et contredit l'autre.
        for (bool changed = true; changed && spans.size() > 1;)
        {
            changed = false;

            for (size_t i = 0; i + 1 < spans.size() && ! changed; ++i)
            {
                const auto a = getAverage (blocks, spans[i]), b = getAverage (blocks, spans[i + 1]);
                const auto ka = getMostLikely (a), kb = getMostLikely (b);
                const auto close = areNeighbours (ka, kb);
                const auto shortest = std::min (spans[i].last - spans[i].first, spans[i + 1].last - spans[i + 1].first);
                const auto doubt = close ? 0.06f : 0.12f, clear = close ? 0.7f : 0.6f;

                if (shortest < (close ? shortestSpan * 2 : shortestSpan)
                     || KeyAnalysis::getNotesChance (a, ka) < clear || KeyAnalysis::getNotesChance (b, kb) < clear
                     || KeyAnalysis::getNotesChance (a, kb) > doubt || KeyAnalysis::getNotesChance (b, ka) > doubt)
                {
                    spans[i].last = spans[i + 1].last;
                    spans.erase (spans.begin() + (std::ptrdiff_t) i + 1);
                    changed = true;
                }
            }
        }

        return spans;
    }

    /** L'endroit exact du changement, à 0,3 seconde près : celui qui sépare le mieux les deux tonalités. */
    size_t refineChange (const std::vector<KeyFinder::Moment>& moments, size_t around, MusicalKey before, MusicalKey after)
    {
        const auto isIn = [] (int note, MusicalKey k)
        {
            static constexpr bool major[] = { true, false, true, false, true, true, false, true, false, true, false, true };
            return major[(note - (k.minor ? k.getRelative().root : k.root) + 12) % 12];
        };

        const auto first = around > 25 ? around - 25 : 0, last = std::min (moments.size(), around + 25);
        double sum = 0.0, best = 0.0;
        auto where = around;

        for (auto i = first; i < last; ++i)
        {
            const auto top = *std::max_element (moments[i].notes.begin(), moments[i].notes.end());

            for (int n = 0; n < KeyFinder::numNotes && top > 0.0f; ++n)
                sum += std::sqrt (moments[i].notes[(size_t) n] / top) * ((int) isIn ((n + KeyFinder::lowestNote) % 12, before) - (int) isIn ((n + KeyFinder::lowestNote) % 12, after));

            if (sum > best)
            {
                best = sum;
                where = i + 1;
            }
        }

        return where;
    }
}

KeyAnalysis KeyFinder::decide (const Measures& measures)
{
    KeyAnalysis result;
    result.seconds = measures.seconds;
    result.tuning = measures.tuning;
    result.tuningIsClear = measures.tuningClarity > 0.45f;

    if (! measures.ok)
        return result;

    if (measures.seconds < shortest)
    {
        result.status = KeyAnalysis::Status::tooShort;
        return result;
    }

    const auto blocks = makeBlocks (measures);
    const auto all = addUp (blocks, 0, (int) blocks.size());
    const auto& present = all.notes[numChannels - 1];
    const auto mostPresent = *std::max_element (present.begin(), present.end());
    const auto numPresent = std::count_if (present.begin(), present.end(), [&] (float v) { return v > mostPresent * 0.1f; });

    // Une batterie, un souffle, une voix parlée ou une seule note tenue ne disent rien de la tonalité.
    if (blocks.empty() || mostPresent <= 0.0f || numPresent < 4 || all.tonal < all.total * 0.22f || measures.tuningClarity < 0.05f)
    {
        result.status = KeyAnalysis::Status::noNotes;
        return result;
    }

    const auto spans = findSpans (blocks);
    const auto perBlock = (size_t) juce::roundToInt (blockSeconds / 0.3);
    double longest = 0.0;

    for (auto& s : spans)
    {
        KeySection section;
        section.chances = getAverage (blocks, s);
        section.key = getMostLikely (section.chances);

        if (! result.sections.empty())
        {
            const auto where = refineChange (measures.moments, (size_t) s.first * perBlock, result.sections.back().key, section.key);
            section.start = result.sections.back().end = (double) where * 0.3;
        }

        section.end = measures.seconds;
        result.sections.push_back (section);
    }

    for (auto& s : result.sections)
        if (s.end - s.start > longest)
        {
            longest = s.end - s.start;
            result.chances = s.chances;
        }

    result.status = judge (result.chances);

    if (measures.seconds < 10.0)
        result.status = std::max (result.status, KeyAnalysis::Status::likely);

    return result;
}

KeyAnalysis KeyFinder::analyse (juce::AudioFormatReader& reader, const Progress& progress)
{
    return decide (measure (reader, progress));
}

KeyAnalysis KeyFinder::analyse (const juce::File& file, const Progress& progress)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr)
        return analyse (*reader, progress);

    return {};
}

//==============================================================================
MusicalKey KeyAnalysis::getBest() const
{
    return MusicalKey::fromIndex ((int) (std::max_element (chances.begin(), chances.end()) - chances.begin()));
}

std::vector<MusicalKey> KeyAnalysis::getRanking() const
{
    std::vector<int> order (24);
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return chances[(size_t) a] > chances[(size_t) b]; });
    std::vector<MusicalKey> result;

    for (auto i : order)
        result.push_back (MusicalKey::fromIndex (i));

    return result;
}

std::vector<MusicalKey> KeyAnalysis::getChoices (int maxNum) const
{
    std::vector<MusicalKey> result;

    for (auto key : getRanking())
        if ((int) result.size() < maxNum && std::none_of (result.begin(), result.end(), [key] (auto k) { return k == key.getRelative(); }))
            result.push_back (key);

    return result;
}

float KeyAnalysis::getNotesChance (const KeyChances& chances, MusicalKey key)
{
    return chances[(size_t) key.toIndex()] + chances[(size_t) key.getRelative().toIndex()];
}

//==============================================================================
juce::String MusicalKey::getName() const
{
    static const char* const names[] = { "Do", "Do#", "Ré", "Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
    return juce::String (juce::CharPointer_UTF8 (names[root])) + (minor ? " mineur" : " majeur");
}

juce::String MusicalKey::getShortName() const
{
    static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[root]) + (minor ? "m" : "");
}
