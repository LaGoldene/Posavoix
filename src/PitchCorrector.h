// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <vector>

//==============================================================================
/** Le cœur de l'autotune : trouve la note chantée et ramène la voix sur la note voulue.

    La voix est relue un peu plus vite ou un peu plus lentement. Quand la lecture prend trop d'avance
    ou de retard, elle saute d'exactement une vibration : l'oreille n'entend pas le saut, et le retard
    reste d'environ 9 ms, assez court pour s'entendre en chantant.
*/
class PitchCorrector
{
public:
    struct Settings
    {
        int key = 0;                // 0 = do ... 11 = si
        int scale = 0;              // 0 = toutes les notes, 1 = majeure, 2 = mineure
        float speedMs = 20.0f;      // temps pour rejoindre la note ; 0 = tout de suite
        float amount = 1.0f;        // 0 = ne change rien, 1 = pile sur la note
    };

    void prepare (double sampleRate);
    void clear();
    void process (float* left, float* right, int numSamples, const Settings&);

    static int getLatencySamples (double sampleRate);

    /** Notes au format MIDI (69 = la 440 Hz), 0 quand personne ne chante. */
    std::atomic<float> sungNote { 0.0f }, targetNote { 0.0f };

    static constexpr double minFrequency = 70.0, maxFrequency = 1000.0;

private:
    struct Filter
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set (bool highPass, double frequency, double q, double sampleRate);
        double process (double);
    };

    static constexpr int taps = 16, phases = 512;

    size_t mask() const                                     { return history[0].size() - 1; }
    /** delay = 0 : le dernier échantillon reçu. */
    float past (const std::vector<float>& v, int delay) const   { return v[(now - (size_t) delay) & mask()]; }
    float read (const std::vector<float>&, double delay) const;

    void analyse (const Settings&);
    double findPeriod();
    double refinePeriod (int coarseLag, int range) const;
    double similarity (int offset, int lag, int length) const;
    void setCorrection (double period, const Settings&);
    int chooseNote (double note, const Settings&) const;
    void jumpIfNeeded();
    void startJump (double newDelay);

    double rate = 48000.0;
    int step = 4, hop = 144, untilNextHop = 0;
    size_t now = 0;
    std::array<std::vector<float>, 2> history;      // la voix telle quelle, gauche et droite
    std::vector<float> filtered;                    // sans grondement ni souffle, pour trouver la note
    std::array<Filter, 3> filters;
    std::vector<float> table;                       // interpolation entre deux échantillons
    std::vector<double> energy, scores;             // mémoires de travail de findPeriod()

    double period = 0.0, pendingPeriod = 0.0;       // en échantillons, 0 = pas de note
    bool silent = true;
    int hopsWithoutNote = 0, heldNote = -1;
    double correction = 0.0;                        // en demi-tons
    double speedNow = 1.0, speedStep = 0.0;         // vitesse de lecture

    double centre = 0.0, delay = 0.0, oldDelay = 0.0;
    int fadeLeft = 0, fadeLength = 1;
};
