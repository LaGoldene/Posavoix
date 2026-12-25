// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "PitchCorrector.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
    constexpr double pi = std::numbers::pi;

    /** Écart de lecture permis autour du retard moyen, en vibrations de la voix. */
    constexpr double reach = 0.6;

    bool isInScale (int note, int key, int scale)
    {
        static constexpr bool major[12] = { true, false, true, false, true, true, false, true, false, true, false, true };
        static constexpr bool minor[12] = { true, false, true, true, false, true, false, true, true, false, true, false };

        const auto degree = (((note - key) % 12) + 12) % 12;
        return scale == 0 || (scale == 1 ? major : minor)[degree];
    }

    double fadeSamples (double rate)        { return 0.006 * rate; }
    double smallestDelay (double rate)      { return 9.0 + 0.0006 * rate; }     // interpolation, plus l'avance prise pendant un fondu
}

//==============================================================================
void PitchCorrector::Filter::set (bool highPass, double frequency, double q, double sampleRate)
{
    const auto w = 2.0 * pi * std::min (frequency, sampleRate * 0.45) / sampleRate, c = std::cos (w), a = std::sin (w) / (2.0 * q);
    const auto a0 = 1.0 + a, side = (highPass ? 1.0 + c : 1.0 - c) / 2.0;
    b0 = b2 = side / a0;
    b1 = (highPass ? -2.0 : 2.0) * side / a0;
    a1 = -2.0 * c / a0;
    a2 = (1.0 - a) / a0;
    z1 = z2 = 0.0;
}

double PitchCorrector::Filter::process (double x)
{
    const auto y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

//==============================================================================
int PitchCorrector::getLatencySamples (double sampleRate)
{
    return (int) std::ceil (smallestDelay (sampleRate) + reach * sampleRate / minFrequency);
}

void PitchCorrector::prepare (double sampleRate)
{
    rate = sampleRate;
    step = std::max (1, (int) std::lround (rate / 12000.0));
    hop = std::max (32, (int) std::lround (rate * 0.003));

    size_t size = 1;

    while (size < (size_t) (rate * 0.12))
        size *= 2;

    for (auto& h : history)
        h.assign (size, 0.0f);

    filtered.assign (size, 0.0f);

    const auto longest = (size_t) (rate / minFrequency / step) + 4;
    energy.assign (longest * 2 + 8, 0.0);
    scores.assign (longest + 2, 0.0);

    // Une ligne par position entre deux échantillons : sinus cardinal adouci sur 16 points.
    table.resize ((size_t) ((phases + 1) * taps));

    for (int p = 0; p <= phases; ++p)
    {
        double sum = 0.0;
        std::array<double, taps> line {};

        for (int i = 0; i < taps; ++i)
        {
            const auto x = (double) (i - taps / 2 + 1) - (double) p / phases, t = x / (taps / 2);
            const auto window = std::abs (t) >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos (pi * t) + 0.08 * std::cos (2.0 * pi * t);
            line[(size_t) i] = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (pi * x) / (pi * x)) * window;
            sum += line[(size_t) i];
        }

        for (int i = 0; i < taps; ++i)
            table[(size_t) (p * taps + i)] = (float) (line[(size_t) i] / sum);
    }

    centre = getLatencySamples (rate);
    clear();
}

void PitchCorrector::clear()
{
    for (auto& h : history)
        std::fill (h.begin(), h.end(), 0.0f);

    std::fill (filtered.begin(), filtered.end(), 0.0f);
    filters[0].set (true, 60.0, 0.707, rate);
    filters[1].set (false, 2200.0, 0.541, rate);
    filters[2].set (false, 2200.0, 1.307, rate);

    now = 0;
    untilNextHop = hop;
    period = pendingPeriod = 0.0;
    silent = true;
    hopsWithoutNote = 0;
    heldNote = -1;
    correction = 0.0;
    speedNow = 1.0;
    speedStep = 0.0;
    delay = oldDelay = centre;
    fadeLeft = 0;
    sungNote = targetNote = 0.0f;
}

//==============================================================================
float PitchCorrector::read (const std::vector<float>& v, double d) const
{
    const auto whole = (int) std::ceil (d);
    const auto position = ((double) whole - d) * phases;       // de l'échantillon le plus ancien vers le plus récent
    const auto phase = std::min (phases - 1, (int) position);
    const auto blend = (float) (position - phase);

    if (position == 0.0)
        return past (v, whole);

    const auto* a = table.data() + phase * taps;
    const auto* b = a + taps;
    float sum = 0.0f;

    for (int i = 0; i < taps; ++i)
        sum += past (v, whole + taps / 2 - 1 - i) * (a[i] + (b[i] - a[i]) * blend);

    return sum;
}

void PitchCorrector::process (float* left, float* right, int numSamples, const Settings& settings)
{
    for (int i = 0; i < numSamples; ++i)
    {
        now = (now + 1) & mask();
        history[0][now] = left[i];
        history[1][now] = right[i];

        double x = 0.5 * (left[i] + right[i]);

        for (auto& f : filters)
            x = f.process (x);

        filtered[now] = (float) x;

        if (--untilNextHop <= 0)
        {
            untilNextHop = hop;
            analyse (settings);
        }

        speedNow += speedStep;
        const auto limit = (double) (taps / 2);
        delay = std::max (limit, delay + 1.0 - speedNow);

        if (fadeLeft > 0)
        {
            oldDelay = std::max (limit, oldDelay + 1.0 - speedNow);
            const auto old = (float) fadeLeft / (float) (fadeLength + 1);
            left[i] = read (history[0], delay) * (1.0f - old) + read (history[0], oldDelay) * old;
            right[i] = read (history[1], delay) * (1.0f - old) + read (history[1], oldDelay) * old;
            --fadeLeft;
        }
        else
        {
            left[i] = read (history[0], delay);
            right[i] = read (history[1], delay);
        }
    }
}

//==============================================================================
/** Ressemblance (1 = identique) entre deux morceaux de la voix décalés de "lag". */
double PitchCorrector::similarity (int offset, int lag, int length) const
{
    double both = 0.0, first = 1.0e-12, second = 1.0e-12;

    for (int i = offset; i < offset + length; ++i)
    {
        const double a = past (filtered, i), b = past (filtered, i + lag);
        both += a * b;
        first += a * a;
        second += b * b;
    }

    return both / std::sqrt (first * second);
}

/** Cherche au bout de combien de temps la voix se répète. Renvoie 0 si ce n'est pas une note. */
double PitchCorrector::findPeriod()
{
    const auto shortest = (int) (rate / maxFrequency / step), longest = (int) (rate / minFrequency / step) + 1;
    const auto minimumLength = (int) (0.006 * rate / step);
    const auto needed = 2 * longest + 2;

    // Somme des énergies : évite de tout recalculer pour chaque durée essayée.
    energy[0] = 0.0;

    for (int i = 0; i < needed; ++i)
    {
        const double v = past (filtered, i * step);
        energy[(size_t) i + 1] = energy[(size_t) i] + v * v;
    }

    const auto loudness = energy[(size_t) needed] / needed;
    silent = loudness < 1.0e-6;         // -60 dB

    if (silent)
        return 0.0;

    double best = 0.0;

    for (int lag = shortest - 1; lag <= longest + 1; ++lag)
    {
        const auto length = std::min (std::max (lag, minimumLength), needed - lag);
        double both = 0.0;

        for (int i = 0; i < length; ++i)
            both += (double) past (filtered, i * step) * past (filtered, (i + lag) * step);

        const auto first = energy[(size_t) length], second = energy[(size_t) (length + lag)] - energy[(size_t) lag];
        auto score = both / std::sqrt (first * second + 1.0e-18);

        // Une voix ne saute pas d'une octave d'un instant à l'autre : léger avantage à la note en cours.
        if (period > 0.0 && std::abs (std::log2 (lag * step / period)) < 0.2)
            score += 0.05;

        scores[(size_t) lag] = score;
        best = std::max (best, score);
    }

    if (best < (period > 0.0 ? 0.70 : 0.85))
        return 0.0;

    // Deux vibrations se ressemblent autant qu'une seule : on garde la plus courte durée qui convient.
    for (int lag = shortest; lag <= longest; ++lag)
    {
        const auto s = scores[(size_t) lag];

        if (s >= best * 0.9 && s >= scores[(size_t) lag - 1] && s >= scores[(size_t) lag + 1])
            return refinePeriod (lag * step, step);
    }

    return 0.0;
}

double PitchCorrector::refinePeriod (int coarseLag, int range) const
{
    const auto length = std::max (coarseLag, (int) (0.006 * rate));
    int bestLag = coarseLag;
    double best = -2.0;

    for (int lag = std::max (2, coarseLag - range); lag <= coarseLag + range; ++lag)
        if (const auto s = similarity (0, lag, length); s > best)
        {
            best = s;
            bestLag = lag;
        }

    const auto before = similarity (0, bestLag - 1, length), after = similarity (0, bestLag + 1, length);
    const auto curve = before - 2.0 * best + after;
    return bestLag + (curve < -1.0e-12 ? std::clamp (0.5 * (before - after) / curve, -0.5, 0.5) : 0.0);
}

//==============================================================================
void PitchCorrector::analyse (const Settings& settings)
{
    auto found = findPeriod();

    // Un saut énorme doit se confirmer 3 ms plus tard, sinon c'est une erreur de lecture.
    if (found > 0.0 && period > 0.0 && std::abs (std::log2 (found / period)) > 0.4)
    {
        const bool confirmed = pendingPeriod > 0.0 && std::abs (std::log2 (found / pendingPeriod)) < 0.1;
        pendingPeriod = found;

        if (! confirmed)
            found = period;
    }
    else
    {
        pendingPeriod = 0.0;
    }

    setCorrection (found, settings);
    period = found;

    const auto wanted = std::exp2 (correction / 12.0);
    speedStep = (wanted - speedNow) / hop;

    if (fadeLeft == 0)
        jumpIfNeeded();
}

int PitchCorrector::chooseNote (double note, const Settings& s) const
{
    int best = -1;

    for (int n = (int) std::floor (note) - 2; n <= (int) std::ceil (note) + 2; ++n)
        if (isInScale (n, s.key, s.scale) && (best < 0 || std::abs (n - note) < std::abs (best - note)))
            best = n;

    // Entre deux notes, on reste sur celle en cours : sinon la voix tremble de l'une à l'autre.
    if (heldNote >= 0 && isInScale (heldNote, s.key, s.scale) && std::abs (heldNote - note) - std::abs (best - note) < 0.3)
        return heldNote;

    return best;
}

void PitchCorrector::setCorrection (double newPeriod, const Settings& s)
{
    if (newPeriod <= 0.0)
    {
        correction = 0.0;
        sungNote = targetNote = 0.0f;

        if (++hopsWithoutNote > 30)     // une respiration : la prochaine note se choisit de zéro
            heldNote = -1;

        return;
    }

    hopsWithoutNote = 0;
    const auto note = 69.0 + 12.0 * std::log2 (rate / newPeriod / 440.0);
    heldNote = chooseNote (note, s);

    const auto wanted = (heldNote - note) * s.amount;
    const auto glide = s.speedMs < 0.5f ? 1.0 : 1.0 - std::exp (-1000.0 * hop / (rate * s.speedMs));
    correction = std::clamp (correction + (wanted - correction) * glide, -3.0, 3.0);

    sungNote = (float) note;
    targetNote = (float) heldNote;
}

//==============================================================================
void PitchCorrector::jumpIfNeeded()
{
    if (period <= 0.0)
    {
        if (silent && delay != centre)      // personne ne chante : on se remet au milieu
            startJump (centre);

        return;
    }

    const auto offset = centre - delay;

    if (std::abs (offset) <= reach * period)
        return;

    // On saute d'un nombre entier de vibrations, ajusté pour que les deux morceaux se superposent.
    const auto count = std::max (1.0, std::round (std::abs (offset) / period));
    const auto expected = count * period;
    const auto range = (int) std::ceil (std::min (0.06 * expected + 2.0, 0.35 * period));
    const auto length = (int) period;
    const auto position = (int) std::lround (delay);
    const auto from = offset > 0.0 ? position : std::max (0, position - (int) std::lround (expected) - range);

    int bestLag = (int) std::lround (expected);
    double best = -2.0;

    for (int lag = std::max (1, bestLag - range), last = bestLag + range; lag <= last; ++lag)
        if (const auto s = similarity (from, lag, length); s > best)
        {
            best = s;
            bestLag = lag;
        }

    const auto before = similarity (from, bestLag - 1, length), after = similarity (from, bestLag + 1, length);
    const auto curve = before - 2.0 * best + after;
    const auto jump = bestLag + (curve < -1.0e-12 ? std::clamp (0.5 * (before - after) / curve, -0.5, 0.5) : 0.0);

    startJump (delay + (offset > 0.0 ? jump : -jump));
}

void PitchCorrector::startJump (double newDelay)
{
    oldDelay = delay;
    delay = std::max ((double) (taps / 2), newDelay);
    fadeLength = std::max (8, (int) std::min (fadeSamples (rate), period > 0.0 ? period : fadeSamples (rate)));
    fadeLeft = fadeLength;
}
