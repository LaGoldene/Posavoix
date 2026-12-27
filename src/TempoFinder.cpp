// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "TempoFinder.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>
#include <vector>

namespace
{
    constexpr double slowest = 60.0, fastest = 200.0;
    constexpr int numBands = 24;

    /** Lit une courbe donnée par quelques points. */
    template <size_t size>
    float interpolate (const std::array<std::pair<float, float>, size>& points, double position)
    {
        const auto x = (float) position;

        for (size_t i = 1; i < size; ++i)
            if (x <= points[i].first)
                return juce::jmap (std::max (x, points[i - 1].first), points[i - 1].first, points[i].first, points[i - 1].second, points[i].second);

        return points.back().second;
    }

    //==============================================================================
    /** Réduit la fréquence du son à environ 22 kHz : c'est assez pour entendre les charleys, et bien plus rapide. */
    class Reducer
    {
    public:
        explicit Reducer (int f) : factor (f), kernel ((size_t) (f == 1 ? 1 : 8 * f))
        {
            double sum = 0.0;

            for (size_t i = 0; i < kernel.size() && f > 1; ++i)
            {
                const auto x = ((double) i + 0.5 - (double) kernel.size() * 0.5) / factor;
                kernel[i] = (float) (std::sin (std::numbers::pi * x) / (std::numbers::pi * x) * std::pow (std::cos (std::numbers::pi * x / 8.0), 2.0));
                sum += kernel[i];
            }

            for (auto& k : kernel)
                k = f > 1 ? (float) (k / sum) : 1.0f;

            waiting.assign (kernel.size() - 1, 0.0f);
        }

        void process (const float* in, int num, std::vector<float>& out)
        {
            waiting.insert (waiting.end(), in, in + num);
            size_t at = 0;

            for (; at + kernel.size() <= waiting.size(); at += (size_t) factor)
            {
                // Quatre sommes en parallèle : le processeur va presque quatre fois plus vite.
                std::array<float, 4> s {};
                const auto* w = waiting.data() + at;
                size_t i = 0;

                for (; i + 4 <= kernel.size(); i += 4)
                    for (size_t k = 0; k < 4; ++k)
                        s[k] += w[i + k] * kernel[i + k];

                for (; i < kernel.size(); ++i)
                    s[0] += w[i] * kernel[i];

                out.push_back (s[0] + s[1] + s[2] + s[3]);
            }

            waiting.erase (waiting.begin(), waiting.begin() + (std::ptrdiff_t) std::min (at, waiting.size()));
        }

    private:
        const int factor;
        std::vector<float> kernel, waiting;
    };

    //==============================================================================
    using Bands = std::array<float, numBands>;

    /** Un passage du morceau, réduit à la force de 24 bandes (du grave à l'aigu) cent fois par seconde. */
    struct Passage
    {
        std::vector<Bands> moments;
        double rate = 100.0;        // moments par seconde
        double start = 0.0;         // instant du premier moment dans le fichier, en secondes
        bool stopped = false;
    };

    Passage listen (juce::AudioFormatReader& reader, double from, double seconds, const std::function<bool (float)>& progress)
    {
        Passage result;
        const auto first = (juce::int64) (from * reader.sampleRate);
        const auto length = std::min (reader.lengthInSamples - first, (juce::int64) (seconds * reader.sampleRate));
        const auto factor = std::max (1, juce::roundToInt (reader.sampleRate / 22050.0));
        const auto rate = reader.sampleRate / factor;
        const auto order = juce::jlimit (7, 12, juce::roundToInt (std::log2 (rate * 0.044)));
        const auto size = 1 << order, hop = std::max (1, juce::roundToInt (rate / 100.0));
        result.rate = rate / hop;

        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), data ((size_t) size * 2), sound;
        std::array<int, numBands + 1> edges;

        for (int i = 0; i < size; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (i + 0.5) / size)) * 4.0f / (float) size;

        for (int b = 0; b <= numBands; ++b)     // de 30 Hz à 10 kHz, au moins une case par bande
        {
            const auto edge = juce::roundToInt (30.0 * std::pow (10000.0 / 30.0, (double) b / numBands) * size / rate);
            edges[(size_t) b] = std::min (size / 2, b == 0 ? std::max (1, edge) : std::max (edges[(size_t) b - 1] + 1, edge));
        }

        // Les voies sont mélangées avec des poids inégaux : deux voies en opposition ne s'annulent pas.
        static constexpr float weights[] = { 0.6f, 0.4f, 0.55f, 0.45f, 0.3f, 0.2f };
        juce::AudioBuffer<float> buffer (juce::jlimit (1, 6, (int) reader.numChannels), 65536);
        Reducer reducer (factor);
        bool started = false;
        juce::int64 begin = 0;

        for (juce::int64 at = 0, end = length; at < end; at += buffer.getNumSamples())
        {
            const auto num = (int) std::min<juce::int64> (buffer.getNumSamples(), end - at);
            buffer.clear();

            // Beaucoup de MP3 s'arrêtent un peu avant la durée qu'ils annoncent : on garde ce qui a été lu.
            const auto finished = ! reader.read (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), first + at, num);

            // Un fichier abîmé peut contenir des valeurs impossibles.
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                for (auto s = buffer.getWritePointer (c), last = s + num; s != last; ++s)
                    if (! (std::abs (*s) <= 100.0f))
                        *s = 0.0f;

            if (buffer.getNumChannels() > 1)
            {
                buffer.applyGain (0, 0, num, weights[0]);

                for (int c = 1; c < buffer.getNumChannels(); ++c)
                    buffer.addFrom (0, 0, buffer, c, 0, num, weights[c]);
            }

            // Un long silence au début ne compte pas dans la durée à écouter, dans la limite d'une demi-heure.
            if (! started && buffer.getMagnitude (0, 0, num) < 2.0e-5f)
            {
                end = std::min ({ reader.lengthInSamples - first, end + num, length + (juce::int64) (reader.sampleRate * 1800.0) });
                result.stopped = progress && ! progress (0.0f);

                if (finished || result.stopped)
                    break;

                continue;
            }

            if (! started)
            {
                started = true;
                begin = at;
                result.start = (double) (first + at) / reader.sampleRate + (0.5 * size - (factor > 1 ? 4.0 : 0.0)) / rate;     // milieu de la première tranche, moins le retard du filtre
            }

            reducer.process (buffer.getReadPointer (0), num, sound);
            size_t used = 0;

            for (; used + (size_t) size <= sound.size(); used += (size_t) hop)
            {
                for (size_t i = 0; i < (size_t) size; ++i)
                    data[i] = sound[used + i] * window[i];

                fft.performFrequencyOnlyForwardTransform (data.data(), true);
                Bands bands {};

                for (size_t b = 0; b < bands.size(); ++b)
                {
                    for (int i = edges[b]; i < edges[b + 1]; ++i)
                        bands[b] += data[(size_t) i] * data[(size_t) i];

                    bands[b] = std::sqrt (bands[b]);
                }

                result.moments.push_back (bands);
            }

            sound.erase (sound.begin(), sound.begin() + (std::ptrdiff_t) used);

            if (progress && ! progress ((float) (at - begin) / (float) std::max<juce::int64> (1, end - begin)))
            {
                result.stopped = true;
                break;
            }

            if (finished)
                break;
        }

        return result;
    }

    //==============================================================================
    using Curve = std::vector<float>;

    /** Moyenne glissante de chaque côté. */
    Curve smooth (const Curve& c, int around)
    {
        Curve result (c.size());
        double sum = 0.0;
        const auto num = (int) c.size();

        for (int i = 0; i < std::min (around, num); ++i)
            sum += c[(size_t) i];

        for (int i = 0; i < num; ++i)
        {
            if (i + around < num)       sum += c[(size_t) (i + around)];
            if (i - around - 1 >= 0)    sum -= c[(size_t) (i - around - 1)];

            result[(size_t) i] = (float) (sum / (std::min (num - 1, i + around) - std::max (0, i - around) + 1));
        }

        return result;
    }

    /** Les attaques : là où le son monte d'un coup. Graves (kick, basse), médiums (caisse claire, accords), aigus (charleys), puis l'ensemble. */
    struct Attacks
    {
        std::array<Curve, 4> curves;
        size_t firstSound = 0;
        bool silent = true;
    };

    constexpr size_t lowPart = 0, middlePart = 1, highPart = 2, everything = 3;

    Attacks findAttacks (const Passage& passage)
    {
        Attacks result;
        const auto& moments = passage.moments;
        const auto num = moments.size();
        constexpr size_t back = 2;

        for (auto& c : result.curves)
            c.assign (num, 0.0f);

        if (num < 16)
            return result;

        // Chaque bande est comparée à son propre niveau : un charley discret compte autant qu'une grosse basse.
        std::array<double, numBands> level {};
        std::vector<float> loudness (num);

        for (size_t i = 0; i < num; ++i)
            for (size_t b = 0; b < numBands; ++b)
            {
                level[b] += moments[i][b] / (double) num;
                loudness[i] += moments[i][b] * moments[i][b];
            }

        const auto loudest = *std::max_element (loudness.begin(), loudness.end());
        const auto strongest = *std::max_element (level.begin(), level.end());

        if (! (loudest > 1.0e-9f))
            return result;

        result.silent = false;
        result.firstSound = (size_t) (std::find_if (loudness.begin(), loudness.end(), [&] (float l) { return l > loudest * 1.0e-5f; }) - loudness.begin());
        std::vector<Bands> heights (num);

        for (size_t i = 0; i < num; ++i)
            for (size_t b = 0; b < numBands; ++b)
                heights[i][b] = (float) std::log1p (6.0 * moments[i][b] / std::max (level[b], strongest * 1.0e-3));

        for (size_t i = back; i < num; ++i)
            for (size_t b = 0; b < numBands; ++b)
            {
                // Comparer aussi aux bandes voisines : une note qui glisse n'est pas une attaque.
                const auto& before = heights[i - back];
                const auto rise = heights[i][b] - std::max ({ before[b], before[b > 0 ? b - 1 : b], before[b + 1 < numBands ? b + 1 : b] });

                if (rise > 0.0f)
                    result.curves[b < 7 ? lowPart : b < 17 ? middlePart : highPart][i] += rise;
            }

        for (size_t part = 0; part < 3; ++part)
        {
            auto& c = result.curves[part];
            const auto mean = smooth (c, juce::roundToInt (passage.rate * 0.5));

            for (size_t i = 0; i < num; ++i)
                c[i] -= mean[i];

            // Les passages calmes comptent presque autant que les autres.
            Curve power (num);

            for (size_t i = 0; i < num; ++i)
                power[i] = c[i] * c[i];

            const auto total = std::accumulate (power.begin(), power.end(), 0.0) / (double) num;
            const auto local = smooth (power, juce::roundToInt (passage.rate * 3.0));

            if (total <= 1.0e-12)
                continue;

            for (size_t i = 0; i < num; ++i)
            {
                c[i] = (float) (c[i] / std::sqrt (local[i] + 0.2 * total));
                result.curves[everything][i] += c[i];
            }
        }

        return result;
    }

    /** À quel point la courbe se ressemble quand on la décale : 1 = identique, 0 = aucun rapport. Une valeur par décalage. */
    Curve compareWithItself (const Curve& curve, size_t longest)
    {
        const auto order = (int) std::ceil (std::log2 ((double) (curve.size() + longest + 1)));
        const auto size = (size_t) 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> data (size * 2);
        std::copy (curve.begin(), curve.end(), data.begin());
        fft.performRealOnlyForwardTransform (data.data(), false);

        for (size_t i = 0; i < size; ++i)
        {
            data[i * 2] = data[i * 2] * data[i * 2] + data[i * 2 + 1] * data[i * 2 + 1];
            data[i * 2 + 1] = 0.0f;
        }

        fft.performRealOnlyInverseTransform (data.data());
        std::vector<double> energy (curve.size() + 1);

        for (size_t i = 0; i < curve.size(); ++i)
            energy[i + 1] = energy[i] + (double) curve[i] * curve[i];

        Curve result (longest + 1);

        for (size_t lag = 0; lag <= longest && lag < curve.size(); ++lag)
        {
            const auto both = std::sqrt (energy[curve.size() - lag] * (energy.back() - energy[lag]));
            result[lag] = both > energy.back() * 0.02 ? (float) (data[lag] / both) : 0.0f;
        }

        return result;
    }

    //==============================================================================
    /** À quel point le passage se ressemble à lui-même, pour tous les décalages jusqu'à seize temps lents. */
    struct Similarity
    {
        Curve all, high;            // toutes les attaques, et les aigus seuls
        size_t longest = 0;

        /** Valeur au décalage demandé, à un moment près. */
        float get (const Curve& c, double lag) const
        {
            const auto i = (size_t) lag;

            if (i < 1 || i + 2 > longest)
                return 0.0f;

            const auto f = (float) (lag - (double) i);
            return std::max (c[i] + f * (c[i + 1] - c[i]), 0.9f * std::max (c[i], c[i + 1]));
        }

        bool reaches (double lag) const         { return lag + 3.0 < (double) longest; }
    };

    /** Les tempos que les musiciens écrivent le plus souvent : 70 se note presque toujours 140, et 180 plutôt 90. */
    float getHabit (double bpm)
    {
        return interpolate<10> ({ { { 58.0f, -3.0f }, { 65.0f, -1.9f }, { 72.0f, -1.35f }, { 80.0f, -0.45f }, { 90.0f, 0.0f },
                                    { 150.0f, 0.0f }, { 160.0f, -0.35f }, { 172.0f, -1.0f }, { 185.0f, -2.0f }, { 205.0f, -3.0f } } }, bpm);
    }

    /** À quel point le morceau se répète comme il devrait si un temps avait cette durée. */
    float getScore (const Similarity& s, double beat, double bpm)
    {
        auto all = [&] (double k) { return s.get (s.all, beat * k); };
        auto bar = [&] (double k, float shorter) { return s.reaches (beat * k) ? all (k) : shorter; };      // trop long pour ce fichier : on garde la mesure d'avant

        // La mesure : à quatre temps, et par groupes de 2 ou 4 mesures. Se ressembler tous les trois temps est plutôt mauvais signe.
        const auto two = all (2.0), four = bar (4.0, two), eight = bar (8.0, four), sixteen = bar (16.0, eight);
        const auto three = bar (3.0, all (1.5)), six = bar (6.0, three);
        const auto bars = two + 2.0f * four + 2.0f * eight + sixteen - three - six;

        // Le temps : coupé en deux et en quatre, ou en trois, plus rare aussi.
        const auto third = all (1.0 / 3.0), twoThirds = all (2.0 / 3.0), fourThirds = all (4.0 / 3.0), half = all (0.5);
        const auto inHalves = half + all (0.25) - 1.5f * third - twoThirds - fourThirds;
        const auto inThirds = third + 0.5f * twoThirds + 0.5f * fourThirds - half - 1.5f;

        return all (1.0) + bars + std::max (inHalves, inThirds) + getHabit (bpm);
    }

    struct Candidate
    {
        double beat = 0.0;      // en moments
        float score = 0.0f;
        double mark = 0.0;      // force du temps lui-même, du début à la fin
    };

    /** Ajuste la durée d'un temps pour que toutes ses répétitions tombent juste. */
    double tune (const Similarity& s, double beat, double range)
    {
        auto best = beat;
        float bestSum = -1.0e9f;

        for (int i = -40; i <= 40; ++i)
        {
            const auto b = beat * (1.0 + range * i / 40.0);
            float sum = 0.0f;

            for (auto k : { 1.0, 2.0, 4.0, 8.0, 12.0, 16.0 })
                if (s.reaches (b * k))
                    sum += s.get (s.all, b * k);

            if (sum > bestSum + 1.0e-6f)
            {
                bestSum = sum;
                best = b;
            }
        }

        return best;
    }

    std::vector<Candidate> findCandidates (const Similarity& s, double rate)
    {
        auto make = [&] (double beat) { return Candidate { beat, getScore (s, beat, 60.0 * rate / beat), 0.0 }; };

        // D'abord un balayage de tous les tempos.
        std::vector<Candidate> all;

        for (auto bpm = slowest; bpm <= fastest; bpm *= 1.0006)
            all.push_back (make (60.0 * rate / bpm));

        std::vector<Candidate> found;
        auto add = [&] (double beat)
        {
            const auto bpm = 60.0 * rate / beat;

            if (bpm < slowest * 0.996 || bpm > fastest * 1.004)
                return;

            const auto c = make (tune (s, beat, 0.004));

            for (auto& f : found)
                if (std::abs (f.beat / c.beat - 1.0) < 0.012)
                {
                    if (c.score > f.score)
                        f = c;

                    return;
                }

            found.push_back (c);
        };

        std::vector<const Candidate*> order;

        for (auto& c : all)
            order.push_back (&c);

        std::stable_sort (order.begin(), order.end(), [] (auto* a, auto* b) { return a->score > b->score; });
        std::vector<double> roots;

        for (auto* c : order)
        {
            if (roots.size() >= 4)
                break;

            if (std::all_of (roots.begin(), roots.end(), [&] (double r) { return std::abs (r / c->beat - 1.0) > 0.03; }))
                roots.push_back (c->beat);
        }

        // Puis, autour des meilleurs, leurs moitiés, doubles, tiers... pour les départager.
        for (auto r : roots)
            for (auto k : { 1.0, 2.0, 0.5, 1.5, 2.0 / 3.0, 0.75, 4.0 / 3.0, 3.0, 1.0 / 3.0 })
                add (r * k);

        std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.score > b.score; });
        return found;
    }

    Similarity compare (const Attacks& attacks, double rate)
    {
        Similarity s;
        const auto num = attacks.curves[everything].size();
        s.longest = (size_t) std::min ((double) num * 0.6, 16.6 * rate);
        s.all = compareWithItself (attacks.curves[everything], s.longest);
        s.high = compareWithItself (attacks.curves[highPart], s.longest);
        return s;
    }

    //==============================================================================
    /** Les roulements de charley (attaques espacées de moins d'un dixième de seconde) : la marque du trap et de la drill. Nombre par minute. */
    float countRolls (const Curve& high, double rate)
    {
        std::vector<size_t> hits;
        std::vector<float> sizes;

        for (size_t i = 2; i + 2 < high.size(); ++i)
            if (high[i] > 0.0f && high[i] >= high[i - 1] && high[i] > high[i + 1] && high[i] >= high[i - 2] && high[i] > high[i + 2])
            {
                hits.push_back (i);
                sizes.push_back (high[i]);
            }

        if (hits.size() < 8)
            return 0.0f;

        auto sorted = sizes;
        std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) (sorted.size() * 9 / 10), sorted.end());
        const auto enough = sorted[sorted.size() * 9 / 10] * 0.25f;
        std::vector<size_t> clear;

        for (size_t i = 0; i < hits.size(); ++i)
            if (sizes[i] > enough)
                clear.push_back (hits[i]);

        int rolls = 0, run = 0;
        const auto fast = 0.108 * rate;

        for (size_t i = 1; i < clear.size(); ++i)
        {
            run = (double) (clear[i] - clear[i - 1]) <= fast ? run + 1 : 0;
            rolls += run == 2 ? 1 : 0;
        }

        return (float) (rolls * 60.0 * rate / (double) high.size());
    }

    //==============================================================================
    /** Le battement régulier, suivi d'un bout à l'autre du passage : c'est ce qui donne un tempo au centième près.

        Pour chaque division du temps (noire, croche, triolet, double croche), on regarde si les attaques restent en phase du début à la fin.
    */
    class Pulse
    {
    public:
        static constexpr std::array<int, 4> divisions { 1, 2, 3, 4 };
        using Sizes = std::array<double, 4>;

        Pulse (const Curve& curve, double startingBeat, double range) : beat (startingBeat), length ((double) curve.size()), blocks ((curve.size() + blockSize - 1) / blockSize)
        {
            for (size_t d = 0; d < divisions.size(); ++d)
            {
                const auto step = std::polar (1.0, -2.0 * std::numbers::pi * divisions[d] / beat);

                for (size_t b = 0; b < blocks.size(); ++b)
                {
                    auto turn = std::polar (1.0, -2.0 * std::numbers::pi * std::fmod ((double) (b * blockSize) * divisions[d] / beat, 1.0));

                    for (size_t i = b * blockSize; i < std::min (curve.size(), (b + 1) * blockSize); ++i, turn *= step)
                        blocks[b][d] += turn * (double) curve[i];
                }
            }

            for (auto v : curve)
                energy += (double) v * v;

            if (energy > 0.0)
                change = findBest (0.0, range, numGroups);
        }

        /** Durée d'un temps, en moments. */
        double getBeat() const          { return beat / (1.0 + change); }

        /** Force du battement par rapport au hasard, pour chaque division (un bruit donne moins de 10). */
        Sizes getStrengths() const
        {
            auto result = add (change, numGroups);

            for (auto& r : result)
                r = energy > 0.0 ? r / energy : 0.0;

            return result;
        }

        /** Erreur probable, en proportion : la même recherche en cachant tour à tour un huitième du morceau. Si le résultat bouge, il est peu précis. */
        double getError() const
        {
            double spread = 0.0;

            for (size_t g = 0; g < numGroups; ++g)
            {
                const auto other = findBest (change, beat / (4.0 * length), g);
                spread += (other - change) * (other - change);
            }

            return std::sqrt (spread * (double) (numGroups - 1) / (double) numGroups);
        }

        /** 1 : aucun glissement du début à la fin. */
        double getSteadiness() const
        {
            double together = 0.0, apart = 0.0;

            for (size_t d = 0; d < divisions.size(); ++d)
            {
                std::array<std::complex<double>, numGroups> groups {};
                std::complex<double> sum;
                double sizes = 0.0;

                forEachBlock (d, change, [&] (size_t b, std::complex<double> value) { groups[b * numGroups / blocks.size()] += value; });

                for (auto& g : groups)
                {
                    sum += g;
                    sizes += std::abs (g);
                }

                together += std::norm (sum);
                apart += sizes * sizes;
            }

            return apart > 0.0 ? std::sqrt (together / apart) : 0.0;
        }

    private:
        static constexpr size_t blockSize = 64, numGroups = 8;

        template <typename Work>
        void forEachBlock (size_t division, double amount, Work&& work) const
        {
            const auto step = std::polar (1.0, -2.0 * std::numbers::pi * divisions[division] / beat * amount * (double) blockSize);
            std::complex<double> turn (1.0, 0.0);

            for (size_t b = 0; b < blocks.size(); ++b, turn *= step)
                work (b, blocks[b][division] * turn);
        }

        /** Le battement pour un tempo légèrement différent, sans le groupe « without ». */
        Sizes add (double amount, size_t without) const
        {
            Sizes result {};

            for (size_t d = 0; d < divisions.size(); ++d)
            {
                std::complex<double> sum;
                forEachBlock (d, amount, [&] (size_t b, std::complex<double> value) { if (b * numGroups / blocks.size() != without) sum += value; });
                result[d] = std::norm (sum);
            }

            return result;
        }

        double findBest (double centre, double width, size_t without) const
        {
            auto best = centre;
            double bestSum = -1.0;
            const auto fine = beat / (32.0 * length);
            const auto steps = juce::jlimit (4, 2000, (int) std::ceil (width / fine));

            auto test = [&] (double amount)
            {
                const auto sizes = add (amount, without);

                if (const auto sum = std::accumulate (sizes.begin(), sizes.end(), 0.0); sum > bestSum)
                {
                    best = amount;
                    bestSum = sum;
                }
            };

            for (int i = -steps; i <= steps; ++i)
                test (centre + width * i / steps);

            for (auto w = width / steps; w > fine * 0.002; w *= 0.5)
                for (auto side : { -0.5, 0.5 })
                    test (best + w * side);

            return best;
        }

        const double beat, length;
        double energy = 0.0, change = 0.0;
        std::vector<std::array<std::complex<double>, 4>> blocks;
    };

    //==============================================================================
    /** Tout ce qui a été compris d'un passage, avant de décider s'il faut y croire. */
    struct Reading
    {
        double bpm = 0.0;           // valeur brute
        double error = 1.0e3;       // erreur probable, en battements par minute
        double firstBeat = 0.0;     // en secondes dans le fichier
        double seconds = 0.0;
        float rhythm = -10.0f;      // à quel point le morceau se répète comme une mesure à quatre temps
        float lead = 0.0f;          // avance sur le meilleur tempo sans rapport d'octave (2/3, 4/3...)
        float octave = 0.0f;        // avance sur la moitié ou le double
        double steadiness = 0.0, strength = 0.0;
        bool stopped = false;
    };

    /** Entre un tempo lent et son double, lequel un musicien écrirait-il ? Positif : le rapide. */
    float compareOctaves (const Similarity& s, float rolls, double fastBeat, double fastBpm)
    {
        const auto usual = interpolate<9> ({ { { 120.0f, 2.0f }, { 130.0f, 1.7f }, { 140.0f, 1.3f }, { 150.0f, 0.8f }, { 160.0f, 0.2f }, { 170.0f, -0.6f }, { 180.0f, -2.0f }, { 190.0f, -3.3f }, { 200.0f, -4.0f } } }, fastBpm);

        // Des croches régulières et des roulements de charley ne vont bien qu'avec le tempo rapide.
        const auto half = std::max (s.get (s.all, fastBeat * 0.5), s.get (s.high, fastBeat * 0.5));
        return usual + juce::jlimit (-1.3f, 1.2f, 12.0f * (half - 0.1f)) + 0.6f * std::min (1.0f, rolls / 6.0f);
    }

    /** Où tombent les temps, en moments : là où frappent le kick et la caisse claire, une fois tous les temps du morceau superposés. */
    double findPhase (const Attacks& attacks, double beat)
    {
        constexpr int numWaves = 8, numSteps = 256;
        std::array<std::complex<double>, numWaves> waves {};

        for (size_t w = 0; w < waves.size(); ++w)
        {
            const auto speed = -2.0 * std::numbers::pi * (double) (w + 1) / beat;

            for (size_t i = 0; i < attacks.curves[everything].size(); ++i)
                waves[w] += std::polar (1.0, speed * (double) i) * (double) (attacks.curves[lowPart][i] + attacks.curves[middlePart][i] + 0.5f * attacks.curves[highPart][i]);
        }

        std::array<double, numSteps> heights {};

        for (size_t step = 0; step < heights.size(); ++step)
            for (size_t w = 0; w < waves.size(); ++w)
                heights[step] += (waves[w] * std::polar (1.0, 2.0 * std::numbers::pi * (double) ((w + 1) * step) / numSteps)).real();

        // Le temps ou le contretemps ? S'ils sont presque aussi marqués, celui sur lequel le morceau commence.
        const auto best = (size_t) (std::max_element (heights.begin(), heights.end()) - heights.begin());
        auto other = (best + numSteps / 2) % numSteps;

        for (size_t i = 0; i < numSteps / 16; ++i)
            for (auto step : { (best + numSteps / 2 + i) % numSteps, (best + numSteps / 2 + numSteps - i) % numSteps })
                if (heights[step] > heights[other])
                    other = step;

        auto getDistance = [&] (size_t step)
        {
            const auto turns = (double) attacks.firstSound / beat - (double) step / numSteps;
            return std::abs (turns - std::round (turns));
        };

        const auto chosen = heights[other] > heights[best] * 0.6 && getDistance (other) < 0.12 ? other : best;
        return (double) chosen / numSteps * beat;
    }

    Reading read (const Passage& passage)
    {
        Reading result;
        result.stopped = passage.stopped;
        result.seconds = (double) passage.moments.size() / passage.rate;

        if (passage.stopped || result.seconds < TempoFinder::shortest - 0.1)
            return result;

        const auto attacks = findAttacks (passage);

        if (attacks.silent)
            return result;

        const auto similarity = compare (attacks, passage.rate);
        auto candidates = findCandidates (similarity, passage.rate);

        if (candidates.empty())
            return result;

        // Un vrai temps est marqué du début à la fin. Un faux (2/3, 4/3...) tombe à côté des attaques et s'annule presque entièrement.
        const auto range = 0.0005 + 1.5 / (double) similarity.longest;
        double strongest = 0.0;

        for (auto& c : candidates)
        {
            c.mark = Pulse (attacks.curves[everything], c.beat, range).getStrengths()[0] + 0.01;
            strongest = std::max (strongest, c.mark);
        }

        for (auto& c : candidates)
            c.score += (float) (2.0 * std::max (-1.5, 1.0 + std::log10 (c.mark / strongest)));

        std::stable_sort (candidates.begin(), candidates.end(), [] (auto& a, auto& b) { return a.score > b.score; });

        auto isRatio = [] (double a, double b, double ratio) { return std::abs (a / b / ratio - 1.0) < 0.015; };
        auto isOctave = [&] (double a, double b) { return isRatio (a, b, 2.0) || isRatio (a, b, 0.5); };
        auto best = candidates.front();
        auto mark = best.mark;
        result.rhythm = best.score;
        result.octave = 4.0f;

        // Le même rythme compté deux fois plus vite ou deux fois plus lentement.
        if (const auto other = std::find_if (candidates.begin(), candidates.end(), [&] (auto& c) { return isOctave (c.beat, best.beat); }); other != candidates.end())
        {
            const auto fast = other->beat < best.beat ? *other : best, slow = other->beat < best.beat ? best : *other;
            const auto choice = compareOctaves (similarity, countRolls (attacks.curves[highPart], passage.rate), fast.beat, 60.0 * passage.rate / fast.beat);
            best = choice > 0.0f ? fast : slow;
            mark = std::max (fast.mark, slow.mark);
            result.octave = std::abs (choice);
        }

        result.lead = 5.0f;

        for (auto& c : candidates)
            if (! isRatio (c.beat, best.beat, 1.0) && ! isOctave (c.beat, best.beat))
            {
                // Un rival dont les temps sont à la fois mieux marqués et plus semblables, comme dans une valse : la réponse reste possible, mais plus jamais sûre.
                const auto isDisputed = c.mark > mark * 1.5 && similarity.get (similarity.all, c.beat) > similarity.get (similarity.all, best.beat);
                result.lead = std::min ({ result.lead, result.rhythm - c.score, isDisputed ? 1.0f : 5.0f });
            }

        const Pulse pulse (attacks.curves[everything], best.beat, range);
        const auto strengths = pulse.getStrengths();
        const auto beat = pulse.getBeat();
        result.bpm = 60.0 * passage.rate / beat;
        result.error = pulse.getError() * result.bpm;
        result.steadiness = pulse.getSteadiness();
        result.strength = std::accumulate (strengths.begin(), strengths.end(), 0.0);

        // Le premier temps : le premier de la grille à partir du premier son.
        const auto phase = findPhase (attacks, beat);
        const auto margin = 0.12 * beat;
        const auto count = std::ceil (((double) attacks.firstSound - margin - phase) / beat);
        constexpr double lateness = 0.003;      // retard moyen de cette mesure, constaté sur des morceaux connus
        result.firstBeat = std::max (0.0, passage.start + (phase + count * beat) / passage.rate - lateness);
        return result;
    }

    //==============================================================================
    /** Chance entre 0,5 (à égalité) et 1 pour une avance donnée. */
    double getChance (double lead, double slope)
    {
        return 1.0 / (1.0 + std::exp (-slope * lead));
    }

    /** Une boucle coupée pile sur la mesure donne son tempo par sa seule durée : renvoie ce tempo s'il confirme la mesure, sinon 0. */
    double getLoopTempo (const Reading& r, double fileSeconds)
    {
        if (fileSeconds > 40.0)
            return 0.0;

        const auto margin = juce::jlimit (0.05, 0.5, 2.5 * r.error);
        double best = 0.0;

        for (auto bpm = std::ceil ((r.bpm - margin) * 2.0) / 2.0; bpm <= r.bpm + margin; bpm += 0.5)
        {
            const auto numBars = std::round (fileSeconds * bpm / 240.0);

            if (numBars > 0.0 && std::abs (numBars * 240.0 / bpm - fileSeconds) < 0.012 && std::abs (bpm - r.bpm) < std::abs (best - r.bpm))
                best = bpm;
        }

        return best;
    }

    /** Arrondi honnête : l'entier s'il est dans la marge d'erreur, sinon le demi, sinon autant de chiffres que la mesure en mérite. */
    double roundTempo (const Reading& r)
    {
        const auto margin = juce::jlimit (0.02, 0.25, 2.5 * r.error);

        for (auto steps : { 1.0, 2.0 })
            if (const auto rounded = std::round (r.bpm * steps) / steps; std::abs (rounded - r.bpm) < margin)
                return rounded;

        const auto digits = r.error < 0.02 ? 100.0 : 10.0;
        return std::round (r.bpm * digits) / digits;
    }

    TempoAnalysis judge (const Reading& r, double fileSeconds)
    {
        // Ces seuils viennent de morceaux fabriqués exprès : voix, nappes, bruits et pluie dépassent rarement 40 et n'ont jamais d'avance nette,
        // un morceau rythmé dépasse presque toujours 100.
        const auto regularity = r.strength * r.steadiness * r.steadiness;
        const auto isMachine = regularity > 80.0 || (regularity > 48.0 && r.lead > 1.0f);
        const auto isHuman = r.strength > 120.0 && r.lead > 3.0f;      // un vrai batteur : le rythme est net, mais le tempo flotte
        const auto loopTempo = getLoopTempo (r, fileSeconds);
        const auto isLoop = loopTempo > 0.0 && regularity > 25.0 && r.rhythm > 3.0f;
        TempoAnalysis result;

        if (r.stopped || ! (isMachine || isHuman || isLoop))
            return result;

        result.bpm = juce::jlimit (slowest, fastest, loopTempo > 0.0 ? loopTempo : roundTempo (r));
        result.firstBeat = r.firstBeat;
        result.confidence = getChance (r.octave, 1.5) * getChance (r.lead, 2.0) * juce::jlimit (0.4, 1.0, r.steadiness / 0.95) * juce::jlimit (0.5, 1.0, regularity / 100.0);
        const auto isSure = r.lead > 1.5f && r.octave > 1.5f && r.steadiness > 0.95 && regularity > 100.0 && r.error < 0.1;
        result.status = isSure ? TempoAnalysis::Status::sure : TempoAnalysis::Status::likely;
        result.confidence = isSure ? std::max (0.8, result.confidence) : std::min (0.79, result.confidence);
        return result;
    }
}

//==============================================================================
TempoAnalysis TempoFinder::analyse (juce::AudioFormatReader& reader, const Progress& progress)
{
    constexpr double longFile = 360.0, part = 150.0;

    if (! (reader.sampleRate >= 4000.0 && reader.sampleRate <= 1.0e6) || reader.lengthInSamples <= 0 || reader.numChannels == 0)
        return {};

    const auto seconds = (double) reader.lengthInSamples / reader.sampleRate;

    if (seconds < shortest)
        return {};

    if (seconds <= longFile)
        return judge (read (listen (reader, 0.0, longFile, progress)), seconds);

    // Un très long fichier : le début et le milieu suffisent, et doivent être d'accord.
    const auto first = read (listen (reader, 0.0, part, [&] (float p) { return ! progress || progress (p * 0.5f); }));

    if (first.stopped)
        return {};

    const auto second = read (listen (reader, seconds * 0.45, part, [&] (float p) { return ! progress || progress (0.5f + p * 0.5f); }));

    if (second.stopped)
        return {};

    const auto a = judge (first, seconds), b = judge (second, seconds);
    auto result = b.isUsable() && b.confidence > a.confidence ? b : a;

    // Le premier temps se lit au début ; à défaut, on remonte depuis le milieu.
    if (result.isUsable())
        result.firstBeat = a.isUsable() ? a.firstBeat : std::fmod (b.firstBeat, 60.0 / b.bpm);

    if (! a.isUsable() || ! b.isUsable())
        return result;

    const auto ratio = a.bpm / b.bpm;

    if (std::abs (ratio - 1.0) > 0.002)
    {
        result.status = TempoAnalysis::Status::likely;
        result.confidence = std::min (result.confidence, std::abs (ratio - 2.0) < 0.004 || std::abs (ratio - 0.5) < 0.001 ? 0.7 : 0.5);
    }

    return result;
}

TempoAnalysis TempoFinder::analyse (const juce::File& file, const Progress& progress)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr)
        return analyse (*reader, progress);

    return {};
}

//==============================================================================
std::optional<double> TempoFinder::fromFileName (const juce::String& nameWithoutExtension)
{
    const auto name = nameWithoutExtension.toLowerCase().replace ("b.p.m", "bpm").toStdString();
    const auto size = (int) name.size();
    auto isDigit = [&] (int i)       { return i >= 0 && i < size && name[(size_t) i] >= '0' && name[(size_t) i] <= '9'; };
    auto isPoint = [&] (int i)       { return i >= 0 && i < size && (name[(size_t) i] == '.' || name[(size_t) i] == ','); };
    auto isSeparator = [&] (int i)   { return i >= 0 && i < size && juce::String (" _-.,:=~()[]{}|").containsChar ((juce::juce_wchar) (juce::uint8) name[(size_t) i]); };

    // Le nombre écrit entre deux positions, avec ses décimales : « 142 », « 142.5 » ou « 142,5 ».
    auto getNumber = [&] (int from, int to) -> std::optional<double>
    {
        const auto value = juce::String (name.substr ((size_t) from, (size_t) (to - from))).replaceCharacter (',', '.').getDoubleValue();
        return value >= 40.0 && value <= 300.0 ? std::optional<double> (value) : std::nullopt;
    };

    auto getNumberBefore = [&] (int end) -> std::optional<double>
    {
        auto from = end;

        while (isDigit (from - 1))
            --from;

        if (from == end)
            return {};

        if (end - from <= 2 && isPoint (from - 1) && isDigit (from - 2))
        {
            auto whole = from - 1;

            while (isDigit (whole - 1))
                --whole;

            if (const auto value = getNumber (whole, end))
                return value;
        }

        return getNumber (from, end);
    };

    auto getNumberAfter = [&] (int from) -> std::optional<double>
    {
        auto end = from;

        while (isDigit (end))
            ++end;

        if (from == end)
            return {};

        if (isPoint (end) && isDigit (end + 1) && ! isDigit (end + 3))
            if (const auto value = getNumber (from, end + (isDigit (end + 2) ? 3 : 2)))
                return value;

        return getNumber (from, end);
    };

    for (auto at = name.find ("bpm"); at != std::string::npos; at = name.find ("bpm", at + 3))
    {
        auto before = (int) at, after = (int) at + 3;

        while ((int) at - before < 3 && isSeparator (before - 1))
            --before;

        while (after - (int) at - 3 < 3 && isSeparator (after))
            ++after;

        // « 142 BPM 90 » : le nombre collé au mot l'emporte, et à distance égale celui d'avant.
        const auto left = getNumberBefore (before), right = getNumberAfter (after);

        if (left && (! right || (int) at - before <= after - (int) at - 3))
            return left;

        if (right)
            return right;
    }

    return {};
}
