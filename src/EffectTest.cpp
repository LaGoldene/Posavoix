// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test du son des effets : Posavoix.exe --selftest-effets <dossier>
// Chaque effet reçoit des signaux connus, puis on mesure ce qui en sort. Aucun son n'est joué.
// Si « selftest-voix.wav » est à côté du dossier, l'anti-bruit est aussi essayé sur cette voix.
#include "TestTools.h"
#include "PitchCorrector.h"

#include <complex>

using namespace test;

namespace
{
    using Audio = juce::AudioBuffer<float>;

    Audio makeSine (double freq, float level, double seconds, double sr)
    {
        Audio b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr));

        return b;
    }

    Audio makeImpulse (double seconds, double sr)
    {
        Audio b (2, (int) (seconds * sr));
        b.clear();
        b.setSample (0, 0, 1.0f);
        b.setSample (1, 0, 1.0f);
        return b;
    }

    Audio makeNoise (float level, double seconds, double sr, bool stereo = false)
    {
        juce::Random random (1234);
        Audio b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto v = level * (random.nextFloat() * 2.0f - 1.0f);
            b.setSample (0, i, v);
            b.setSample (1, i, stereo ? level * (random.nextFloat() * 2.0f - 1.0f) : v);
        }

        return b;
    }

    float db (float gain)       { return juce::Decibels::gainToDecibels (gain, -200.0f); }

    float rmsDb (const Audio& b, double from, double to, double sr, int channel = 0)
    {
        const auto start = juce::jlimit (0, b.getNumSamples(), (int) (from * sr)), end = juce::jlimit (0, b.getNumSamples(), (int) (to * sr));
        return db (b.getRMSLevel (channel, start, end - start));
    }

    /** Passe un son dans l'effet, par blocs de tailles irrégulières comme en vrai. Renvoie la durée du calcul en ms. */
    double process (StudioEffect& effect, Audio& audio, double sr)
    {
        effect.baseClassInitialise ({ {}, sr, 1024 });
        juce::Random random (99);
        const auto began = juce::Time::getMillisecondCounterHiRes();

        for (int done = 0; done < audio.getNumSamples();)
        {
            const auto num = juce::jmin (audio.getNumSamples() - done, 1 + random.nextInt (1024));
            const auto time = te::TimeRange (te::TimePosition::fromSamples (done, sr), te::TimeDuration::fromSamples (num, sr));
            effect.applyToBuffer ({ &audio, juce::AudioChannelSet::stereo(), done, num, nullptr, 0.0, time, true, false, false, false });
            done += num;
        }

        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - began;
        effect.baseClassDeinitialise();
        return elapsed;
    }

    float largestDifference (const Audio& a, const Audio& b, int delay, int from = 0)
    {
        float worst = 0.0f;

        for (int c = 0; c < 2; ++c)
            for (int i = juce::jmax (from, delay); i < a.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (a.getSample (c, i) - b.getSample (c, i - delay)));

        return worst;
    }

    /** Décalage (en échantillons) qui fait le mieux correspondre deux sons. */
    int findDelay (const Audio& late, const Audio& original, int maximum)
    {
        double best = -1.0;
        int result = -1;

        for (int d = 0; d < maximum; ++d)
        {
            double sum = 0.0;

            for (int i = maximum; i < original.getNumSamples(); i += 3)
                sum += (double) late.getSample (0, i) * original.getSample (0, i - d);

            if (sum > best)
            {
                best = sum;
                result = d;
            }
        }

        return result;
    }

    /** Une voix chantée de synthèse : on connaît sa note exacte à chaque instant.
        "note" donne la hauteur (format MIDI) selon le temps ; 0 = silence. */
    Audio makeSinging (const std::function<double (double)>& note, double seconds, double sr, float breath = 0.0f)
    {
        Audio b (2, (int) (seconds * sr));
        juce::Random random (4321);
        double phase = 0.0, level = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto n = note (i / sr);
            const auto f = n > 0.0 ? 440.0 * std::exp2 ((n - 69.0) / 12.0) : 0.0;
            level += ((n > 0.0 ? 1.0 : 0.0) - level) * 0.002;
            phase += f / sr;
            double v = 0.0;

            // Harmoniques d'une corde vocale, renforcées autour de 600, 1100 et 2600 Hz comme un « a ».
            for (int h = 1; h <= 40 && f > 0.0 && h * f < 9000.0; ++h)
            {
                auto bump = [&] (double centre, double width) { return 1.0 / (1.0 + juce::square ((h * f - centre) / width)); };
                v += std::sin (juce::MathConstants<double>::twoPi * h * phase + h * h * 0.7) * (0.15 + bump (600, 120) + 0.6 * bump (1100, 150) + 0.25 * bump (2600, 250)) / h;
            }

            const auto out = (float) (v * 0.25 * level) + breath * (random.nextFloat() * 2.0f - 1.0f) * (float) level;
            b.setSample (0, i, out);
            b.setSample (1, i, out);
        }

        return b;
    }

    /** Hauteur mesurée par une méthode indépendante de celle de l'effet : on teste la voix contre des peignes d'harmoniques. */
    double measureNote (const Audio& b, double seconds, double around, double sr, double windowSeconds = 0.06)
    {
        const auto length = (int) (windowSeconds * sr), start = (int) (seconds * sr) - length / 2;
        double bestNote = 0.0, best = -1.0;

        auto score = [&] (double n)
        {
            const auto f = 440.0 * std::exp2 ((n - 69.0) / 12.0);
            double sum = 0.0;

            for (int h = 1; h <= 8; ++h)
            {
                std::complex<double> c;
                const auto turn = std::polar (1.0, -juce::MathConstants<double>::twoPi * h * f / sr);
                std::complex<double> w (1.0);

                for (int i = 0; i < length; ++i, w *= turn)
                    c += w * (double) b.getSample (0, start + i) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / length));

                sum += std::norm (c);
            }

            return sum;
        };

        for (const auto [range, step] : { std::pair (1.5, 0.1), std::pair (0.1, 0.01) })
        {
            const auto middle = bestNote > 0.0 ? bestNote : around;

            for (double n = middle - range; n <= middle + range; n += step)
                if (const auto s = score (n); s > best)
                {
                    best = s;
                    bestNote = n;
                }
        }

        return bestNote;
    }

    struct Spectrum
    {
        std::vector<float> db;      // par bandes d'un tiers d'octave environ, de 100 Hz à 10 kHz
        float total = -200.0f;
    };

    std::vector<Spectrum> makeBands (const Audio& b, int offset, double sr)
    {
        constexpr int order = 10, size = 1 << order;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<Spectrum> result;
        std::vector<float> data ((size_t) size * 2);

        for (int start = offset; start + size <= b.getNumSamples(); start += size / 2)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            std::copy (b.getReadPointer (0, start), b.getReadPointer (0, start) + size, data.begin());
            window.multiplyWithWindowingTable (data.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (data.data(), true);

            Spectrum s;
            double all = 1.0e-9;

            for (double low = 100.0; low < 10000.0; low *= 1.26)
            {
                double sum = 1.0e-4;        // plancher : on ne compare pas des silences entre eux

                for (int k = (int) std::ceil (low * size / sr); k < low * 1.26 * size / sr; ++k)
                    sum += juce::square ((double) data[(size_t) k]);

                s.db.push_back ((float) (10.0 * std::log10 (sum)));
                all += sum;
            }

            s.total = (float) (10.0 * std::log10 (all));
            result.push_back (std::move (s));
        }

        return result;
    }
}

//==============================================================================
int runEffectTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        session.createProject (folder, "Effets");
        auto& track = *session.getTracks()[1];
        const auto sr = 48000.0;

        auto make = [&] (const char* type) -> StudioEffect&
        {
            for (auto e : Session::getEffects (track))
                session.removeEffect (*e);

            return *session.addEffect (track, type);
        };

        auto set = [] (StudioEffect& e, std::initializer_list<std::pair<const char*, float>> values)
        {
            for (auto& [id, value] : values)
                for (size_t i = 0; i < e.info.params.size(); ++i)
                    if (e.info.params[i].id == id)
                        e.setValue ((int) i, value);
        };

        auto text = [] (double v, int digits = 1) { return juce::String (v, digits); };

        //======================================================================
        report.log ("-- Egaliseur");
        {
            auto& eq = make ("studioEq");
            auto noise = makeNoise (0.3f, 1.0, sr), out = noise;
            process (eq, out, sr);
            report.check (largestDifference (out, noise, 0) < 1.0e-5f, "sans reglage, le son ne change pas");

            set (eq, { { "mid2Freq", 3000.0f }, { "mid2Gain", 12.0f } });
            auto sine = makeSine (3000, 0.1f, 1.0, sr);
            process (eq, sine, sr);
            const auto boost = rmsDb (sine, 0.5, 1.0, sr) - rmsDb (makeSine (3000, 0.1f, 1.0, sr), 0.5, 1.0, sr);
            report.check (std::abs (boost - 12.0) < 0.1, "+12 dB a 3 kHz", text (boost, 2) + " dB");

            set (eq, { { "mid2Gain", 0.0f }, { "lowCut", 100.0f } });
            auto rumble = makeSine (40, 0.5f, 2.0, sr), voice = makeSine (400, 0.5f, 2.0, sr);
            process (eq, rumble, sr);
            process (eq, voice, sr);
            const auto cut = rmsDb (rumble, 1.0, 2.0, sr) - db (0.5f * 0.7071f), kept = rmsDb (voice, 1.0, 2.0, sr) - db (0.5f * 0.7071f);
            report.check (cut < -28.0 && std::abs (kept) < 0.1, "coupe-bas a 100 Hz", "40 Hz : " + text (cut) + " dB, 400 Hz : " + text (kept, 2) + " dB");

            set (eq, { { "lowCut", 20.0f }, { "lowGain", 9.0f }, { "highGain", -12.0f } });
            std::array<float, EqParams::count> values;

            for (int i = 0; i < EqParams::count; ++i)
                values[(size_t) i] = eq.getValue (i);

            double worst = 0.0;

            for (auto f : { 60.0, 120.0, 500.0, 2000.0, 9000.0, 16000.0 })
            {
                auto s = makeSine (f, 0.1f, 1.0, sr);
                process (eq, s, sr);
                worst = juce::jmax (worst, (double) std::abs (rmsDb (s, 0.5, 1.0, sr) - db (0.1f * 0.7071f) - getEqResponseDb (values.data(), f, sr)));
            }

            report.check (worst < 0.1 && std::abs (getEqResponseDb (values.data(), 30.0, sr) - 9.0f) < 0.3f
                            && std::abs (getEqResponseDb (values.data(), 20000.0, sr) + 12.0f) < 0.6f,
                          "la courbe dessinee est celle qu'on entend", "ecart " + text (worst, 3) + " dB");
        }

        //======================================================================
        report.log ("-- Autotune");
        {
            auto& tune = make ("studioAutotune");
            constexpr auto twoPi = juce::MathConstants<double>::twoPi;

            for (const auto r : { 44100.0, 48000.0, 96000.0 })
            {
                set (tune, { { "amount", 0.0f } });
                auto voice = makeSinging ([] (double t) { return 57.3 + 0.4 * std::sin (twoPi * 5.5 * t); }, 1.0, r, 0.02f), out = voice;
                process (tune, out, r);
                const auto latency = juce::roundToInt (tune.getLatencySeconds() * r);
                report.check (largestDifference (out, voice, latency, latency + (int) (0.02 * r)) < 1.0e-6f && tune.getLatencySeconds() < 0.0105,
                              "force 0 : la voix ne change pas, retard exact a " + juce::String (r) + " Hz", text (tune.getLatencySeconds() * 1000.0) + " ms");
            }

            // Des voix graves à aiguës, chantées 35 centièmes de demi-ton trop bas ou trop haut.
            for (const auto r : { 44100.0, 48000.0, 96000.0 })
            {
                set (tune, { { "amount", 100.0f }, { "speed", 0.0f }, { "scale", 0.0f } });
                double worst = 0.0;
                juce::StringArray details;

                for (const auto note : { 41.0, 45.0, 52.0, 57.0, 64.0, 69.0, 76.0, 81.0 })
                    for (const auto error : { -0.35, 0.35 })
                    {
                        auto voice = makeSinging ([&] (double) { return note + error; }, 0.7, r, 0.01f);
                        process (tune, voice, r);
                        const auto off = measureNote (voice, 0.5, note, r, 0.1) - note;
                        worst = juce::jmax (worst, std::abs (off));

                        if (std::abs (off) > 0.05)
                            details.add (juce::String (note + error) + " -> " + text (note + off, 2));
                    }

                report.check (worst < 0.05, "de 87 a 880 Hz, la voix tombe sur la note a " + juce::String (r) + " Hz",
                              "ecart maximal " + text (worst * 100.0) + " centiemes de demi-ton " + details.joinIntoString (", "));
            }

            // Une voix humaine n'est jamais droite : vibrato et glissades.
            auto spread = [&] (const Audio& b, double centreNote, double from, double to, double delay)
            {
                double lowest = 1000.0, highest = -1000.0;

                for (double t = from; t < to; t += 0.013)
                {
                    const auto n = measureNote (b, t + delay, centreNote, sr, 0.03);
                    lowest = juce::jmin (lowest, n);
                    highest = juce::jmax (highest, n);
                }

                return highest - lowest;
            };

            const auto wavy = makeSinging ([] (double t) { return 57.1 + 0.4 * std::sin (twoPi * 5.5 * t); }, 1.4, sr, 0.01f);
            auto robot = wavy, natural = wavy;
            set (tune, { { "speed", 0.0f } });
            process (tune, robot, sr);
            set (tune, { { "speed", 400.0f } });
            process (tune, natural, sr);
            const auto lag = tune.getLatencySeconds();
            const auto before = spread (wavy, 57.0, 0.4, 1.2, 0.0), flat = spread (robot, 57.0, 0.4, 1.2, lag), kept = spread (natural, 57.0, 0.4, 1.2, lag);
            report.check (flat < 0.2 && kept > before * 0.8, "vitesse 0 aplatit le vibrato, vitesse 400 le garde",
                          text (before, 2) + " demi-ton avant, " + text (flat, 2) + " a 0 ms, " + text (kept, 2) + " a 400 ms");

            // La mineur : un la# un peu faux doit aller sur la ou si, jamais rester entre les deux.
            set (tune, { { "speed", 0.0f }, { "key", 9.0f }, { "scale", 2.0f } });
            auto outside = makeSinging ([] (double) { return 58.3; }, 0.8, sr);
            process (tune, outside, sr);
            const auto inScale = measureNote (outside, 0.6, 58.5, sr, 0.1);
            report.check (std::abs (inScale - 59.0) < 0.05, "la gamme est respectee : la#3 devient si3 en la mineur", text (inScale, 2));

            // Pas de bruit ajouté : hors des harmoniques de la note, il ne doit rester presque rien.
            set (tune, { { "scale", 0.0f } });
            auto pure = makeSinging ([] (double) { return 57.35; }, 2.0, sr);
            process (tune, pure, sr);
            {
                const auto length = (int) sr, start = (int) (0.6 * sr);
                const auto f = 440.0 * std::exp2 ((57.0 - 69.0) / 12.0);
                std::vector<double> rest ((size_t) length);
                double total = 0.0, left = 0.0;

                for (int i = 0; i < length; ++i)
                    rest[(size_t) i] = pure.getSample (0, start + i);

                for (auto v : rest)
                    total += v * v;

                // On retire chaque harmonique en suivant sa petite dérive par morceaux de 50 ms.
                const auto part = length / 20;

                for (int p = 0; p < 20; ++p)
                    for (int h = 1; h * f < 9000.0; ++h)
                    {
                        std::complex<double> c;

                        for (int i = 0; i < part; ++i)
                            c += rest[(size_t) (p * part + i)] * std::polar (1.0, -twoPi * h * f * i / sr);

                        c *= 2.0 / part;

                        for (int i = 0; i < part; ++i)
                            rest[(size_t) (p * part + i)] -= std::real (c * std::polar (1.0, twoPi * h * f * i / sr));
                    }

                for (auto v : rest)
                    left += v * v;

                const auto dirt = 10.0 * std::log10 (left / total);
                report.check (dirt < -25.0, "la correction n'ajoute presque pas de bruit", text (dirt) + " dB");
            }

            // Ce qui n'est pas chanté passe sans être abîmé : souffle, consonnes, silence.
            auto hiss = makeNoise (0.2f, 1.5, sr, true), hissOut = hiss;
            process (tune, hissOut, sr);
            const auto latency = juce::roundToInt (tune.getLatencySeconds() * sr);
            report.check (largestDifference (hissOut, hiss, latency, latency + 1000) < 1.0e-6f, "un souffle ou une consonne n'est pas touche");

            // Phrase chantée fausse, avec des pauses : toujours la bonne note, et la voix reste calée dans le temps.
            static constexpr double melody[] = { 57.4, 59.3, 60.35, 0.0, 64.25, 62.4, 60.3, 57.25 };
            auto phrase = makeSinging ([] (double t) { return melody[juce::jlimit (0, 7, (int) (t / 0.4))]; }, 3.2, sr, 0.01f), sung = phrase;
            set (tune, { { "key", 9.0f }, { "scale", 2.0f } });
            process (tune, sung, sr);
            double worstNote = 0.0, loudest = 0.0;

            for (int i = 0; i < 8; ++i)
                if (melody[i] > 0.0)
                    worstNote = juce::jmax (worstNote, std::abs (measureNote (sung, 0.4 * i + 0.25 + lag, std::floor (melody[i]), sr) - std::floor (melody[i])));

            for (int i = 0; i < sung.getNumSamples(); ++i)
                loudest = juce::jmax (loudest, (double) std::abs (sung.getSample (0, i)));

            report.check (worstNote < 0.06, "une phrase fausse devient juste, note par note", "ecart maximal " + text (worstNote * 100.0) + " centiemes");
            report.check (loudest < phrase.getMagnitude (0, phrase.getNumSamples()) * 1.3, "pas de pic de volume", text (db ((float) loudest)) + " dB");
            // Une vraie forme de voix (synthèse vocale de Windows) : syllabes, consonnes, hauteur qui bouge sans arrêt.
            if (const auto voiceFile = folder.getSiblingFile ("selftest-voix.wav"); voiceFile.existsAsFile())
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (voiceFile));
                const auto r = reader->sampleRate;
                const auto mono = load (voiceFile);
                Audio spoken (2, mono.getNumSamples());
                spoken.copyFrom (0, 0, mono, 0, 0, mono.getNumSamples());
                spoken.copyFrom (1, 0, mono, 0, 0, mono.getNumSamples());
                Audio tuned (spoken);
                set (tune, { { "scale", 0.0f }, { "speed", 0.0f } });
                const auto ms = process (tune, tuned, r);

                // Écart moyen à la note la plus proche : 0,25 au hasard, 0 si tout est juste.
                auto distance = [r] (Audio b)
                {
                    PitchCorrector listener;
                    listener.prepare (r);
                    double sum = 0.0;
                    int count = 0;

                    for (int i = 0; i + 64 <= b.getNumSamples(); i += 64)
                    {
                        listener.process (b.getWritePointer (0, i), b.getWritePointer (1, i), 64, { 0, 0, 0.0f, 0.0f });

                        if (const auto n = listener.sungNote.load(); n > 0.0f)
                        {
                            sum += std::abs (n - std::round (n));
                            ++count;
                        }
                    }

                    return std::pair (sum / juce::jmax (1, count), count);
                };

                auto steepest = [] (const Audio& b)
                {
                    float most = 0.0f;
                    for (int i = 1; i < b.getNumSamples(); ++i) most = juce::jmax (most, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
                    return most;
                };

                const auto wild = distance (spoken), tidy = distance (tuned);
                const auto seconds = spoken.getNumSamples() / r;
                report.check (wild.second > 1000 && wild.first > 0.18 && tidy.first < 0.09, "voix parlee : la hauteur se pose sur les notes",
                              "ecart moyen " + text (wild.first, 3) + " puis " + text (tidy.first, 3) + " demi-ton");
                report.check (std::abs (rmsDb (tuned, 0, seconds, r) - rmsDb (spoken, 0, seconds, r)) < 0.3f, "voix parlee : meme volume",
                              text (rmsDb (tuned, 0, seconds, r) - rmsDb (spoken, 0, seconds, r), 2) + " dB");
                report.check (steepest (tuned) < steepest (spoken) * 1.35f, "voix parlee : pas de clic", text (steepest (tuned) / steepest (spoken), 2) + " fois la pente d'origine");
                report.check (ms < seconds * 30.0, "calcul leger", text (ms / (seconds * 10.0), 2) + " % d'un coeur");
                writeWav (folder.getChildFile ("voix-autotune.wav"), tuned);
            }

            writeWav (folder.getChildFile ("chant-faux.wav"), phrase);
            writeWav (folder.getChildFile ("chant-corrige.wav"), sung);
        }

        //======================================================================
        report.log ("-- Compresseur");
        {
            auto& comp = make ("studioCompressor");
            set (comp, { { "threshold", -20.0f }, { "ratio", 4.0f }, { "gain", 0.0f }, { "attack", 1.0f }, { "release", 1000.0f } });
            auto loud = makeSine (500, 0.5f, 2.0, sr), quiet = makeSine (500, 0.02f, 1.0, sr), quietIn = quiet;
            process (comp, loud, sr);
            process (comp, quiet, sr);
            const auto level = db (loud.getMagnitude (0, (int) sr, (int) sr));
            const auto expected = -20.0 + (db (0.5f) + 20.0) / 4.0;
            report.check (std::abs (level - expected) < 0.7, "un son fort est baisse comme prevu", text (level) + " dB, attendu " + text (expected));
            report.check (largestDifference (quiet, quietIn, 0) < 1.0e-5f, "un son faible n'est pas touche");
        }

        //======================================================================
        report.log ("-- Delay");
        {
            auto& delay = make ("studioDelay");
            session.setBpm (120.0);
            set (delay, { { "sync", 3.0f }, { "feedback", 50.0f }, { "tone", 16000.0f }, { "mix", 50.0f } });
            auto out = makeImpulse (3.0, sr);
            process (delay, out, sr);
            auto peakAt = [&] (const Audio& b, int channel, double seconds)
            {
                int best = 0;
                const auto start = (int) (seconds * sr) - 200;

                for (int i = 0; i < 400; ++i)
                    if (std::abs (b.getSample (channel, start + i)) > std::abs (b.getSample (channel, start + best)))
                        best = i;

                return std::pair (best - 200, std::abs (b.getSample (channel, start + best)));
            };
            const auto first = peakAt (out, 0, 0.5), second = peakAt (out, 0, 1.0);
            report.check (first.first == 0 && second.first == 0, "echos cales sur le tempo (120 BPM : toutes les 0,5 s)",
                          "ecart " + juce::String (first.first) + " et " + juce::String (second.first) + " echantillons");
            report.check (first.second > 0.6f && second.second / first.second > 0.35f && second.second / first.second < 0.55f, "chaque echo est plus faible",
                          text (first.second, 2) + " puis " + text (second.second, 2));
            report.check (std::abs (out.getSample (0, 0) - 1.0f) < 1.0e-5f, "la voix directe garde son volume");

            session.setBpm (90.0);
            out = makeImpulse (3.0, sr);
            process (delay, out, sr);
            report.check (std::abs (peakAt (out, 0, 60.0 / 90.0).first) <= 1, "le delay suit un changement de tempo");

            set (delay, { { "sync", 0.0f }, { "time", 300.0f }, { "pingpong", 1.0f } });
            out = makeImpulse (3.0, sr);
            process (delay, out, sr);
            const auto l1 = peakAt (out, 0, 0.3).second, r1 = peakAt (out, 1, 0.3).second, l2 = peakAt (out, 0, 0.6).second, r2 = peakAt (out, 1, 0.6).second;
            report.check (l1 > 0.5f && r1 < 0.01f && r2 > 0.2f && l2 < 0.01f, "gauche-droite : les echos alternent");
        }

        //======================================================================
        report.log ("-- Reverb");
        {
            auto& reverb = make ("studioReverb");

            for (const auto decay : { 0.8f, 2.5f, 10.0f })
            {
                set (reverb, { { "decay", decay }, { "predelay", 0.0f }, { "tone", 16000.0f }, { "mix", 100.0f } });
                auto out = makeImpulse (decay * 1.2 + 0.5, sr);
                process (reverb, out, sr);
                // Durée de -5 à -35 dB sur l'énergie restante, doublée : la mesure habituelle d'une salle.
                std::vector<double> rest ((size_t) out.getNumSamples() + 1, 0.0);

                for (int i = out.getNumSamples(); --i >= 0;)
                    rest[(size_t) i] = rest[(size_t) i + 1] + juce::square ((double) out.getSample (0, i));

                auto timeAt = [&] (double level)
                {
                    size_t i = 0;
                    while (i + 1 < rest.size() && 10.0 * std::log10 (rest[i] / rest[0] + 1.0e-30) > level) ++i;
                    return (double) i / sr;
                };
                const auto measured = 2.0 * (timeAt (-35.0) - timeAt (-5.0));
                report.check (std::abs (measured / decay - 1.0) < 0.2, "duree " + text (decay) + " s", "mesure " + text (measured, 2) + " s");
            }

            juce::StringArray levels;
            float lowest = 100.0f, highest = -100.0f, correlation = 0.0f;

            for (const auto decay : { 0.5f, 1.8f, 6.0f })
            {
                set (reverb, { { "decay", decay } });
                auto noise = makeNoise (0.2f, 8.0, sr, true), out = noise;
                process (reverb, out, sr);
                const auto change = rmsDb (out, 6.0, 8.0, sr) - rmsDb (noise, 6.0, 8.0, sr);
                lowest = juce::jmin (lowest, change);
                highest = juce::jmax (highest, change);
                levels.add (text (change));
            }

            report.check (lowest > -6.0f && highest < 3.0f, "volume semblable quelle que soit la duree", levels.joinIntoString (" / ") + " dB");

            auto mono = makeNoise (0.2f, 4.0, sr), out = mono;
            process (reverb, out, sr);
            double lr = 0.0, ll = 0.0, rr = 0.0;

            for (int i = (int) sr; i < out.getNumSamples(); ++i)
            {
                lr += out.getSample (0, i) * out.getSample (1, i);
                ll += juce::square (out.getSample (0, i));
                rr += juce::square (out.getSample (1, i));
            }

            correlation = (float) (lr / std::sqrt (ll * rr));
            report.check (std::abs (correlation) < 0.35f && std::abs (10.0 * std::log10 (ll / rr)) < 1.0, "une voix mono devient large et reste centree",
                          "ressemblance gauche-droite " + text (correlation, 2));
        }

        //======================================================================
        report.log ("-- Anti-bruit");
        {
            auto& denoise = make ("studioDenoise");

            for (const auto r : { 44100.0, 48000.0, 96000.0 })
            {
                set (denoise, { { "amount", 0.0f } });
                auto noise = makeNoise (0.3f, 1.5, r, true), out = noise;
                process (denoise, out, r);
                const auto latency = juce::roundToInt (denoise.getLatencySeconds() * r);
                report.check (largestDifference (out, noise, latency, latency + (int) (0.02 * r)) < 1.0e-6f, "retard annonce exact a " + juce::String (r) + " Hz",
                              text (denoise.getLatencySeconds() * 1000.0) + " ms");

                set (denoise, { { "amount", 100.0f } });
                auto hiss = makeNoise (0.03f, 5.0, r), cleaned = hiss;
                process (denoise, cleaned, r);
                const auto change = rmsDb (cleaned, 3.0, 5.0, r) - rmsDb (hiss, 3.0, 5.0, r);
                report.check (change < -25.0f, "un souffle disparait a " + juce::String (r) + " Hz", text (change) + " dB");
            }

            const auto voiceFile = folder.getSiblingFile ("selftest-voix.wav");

            if (voiceFile.existsAsFile())
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (voiceFile));
                const auto r = reader->sampleRate;
                const auto mono = load (voiceFile);
                Audio voice (2, mono.getNumSamples());
                voice.copyFrom (0, 0, mono, 0, 0, mono.getNumSamples());
                voice.copyFrom (1, 0, mono, 0, 0, mono.getNumSamples());
                const auto seconds = voice.getNumSamples() / r;
                const auto noise = makeNoise (0.03f, seconds, r);
                Audio noisy (voice);

                for (int c = 0; c < 2; ++c)
                    noisy.addFrom (c, 0, noise, c, 0, juce::jmin (noise.getNumSamples(), noisy.getNumSamples()));

                Audio cleaned (noisy);
                process (denoise, cleaned, r);
                const auto latency = juce::roundToInt (denoise.getLatencySeconds() * r);
                const auto delay = findDelay (cleaned, voice, latency * 2);
                report.check (std::abs (delay - latency) <= juce::roundToInt (0.0003 * r), "la voix nettoyee garde sa place",
                              "ecart " + text ((delay - latency) * 1000.0 / r, 3) + " ms");

                // Mesures sur le spectre, comme l'oreille : la forme exacte de l'onde change même quand le son est le même.
                const auto clean = makeBands (voice, 0, r), before = makeBands (noisy, 0, r), after = makeBands (cleaned, latency, r);
                float loudest = -200.0f;

                for (auto& f : clean)
                    loudest = juce::jmax (loudest, f.total);

                double noiseBefore = 0, noiseAfter = 0, farBefore = 0, farAfter = 0, levelChange = 0;
                int pauses = 0, spoken = 0, bands = 0;

                for (size_t i = 0; i < juce::jmin (clean.size(), after.size()); ++i)
                {
                    if (clean[i].total < loudest - 55.0f)
                    {
                        noiseBefore += before[i].total;
                        noiseAfter += after[i].total;
                        ++pauses;
                    }
                    else if (clean[i].total > loudest - 25.0f)
                    {
                        levelChange += after[i].total - clean[i].total;
                        ++spoken;

                        for (size_t k = 0; k < clean[i].db.size(); ++k, ++bands)
                        {
                            farBefore += juce::square (before[i].db[k] - clean[i].db[k]);
                            farAfter += juce::square (after[i].db[k] - clean[i].db[k]);
                        }
                    }
                }

                report.check (pauses > 10 && (noiseAfter - noiseBefore) / pauses < -25.0, "entre les phrases, le bruit disparait",
                              text ((noiseAfter - noiseBefore) / pauses) + " dB");
                report.check (spoken > 50 && std::abs (levelChange / spoken) < 1.0, "la voix garde son volume", text (levelChange / spoken, 2) + " dB");
                report.check (farAfter < farBefore * 0.5, "pendant les phrases, la voix est plus proche de l'originale",
                              "ecart de spectre : " + text (std::sqrt (farBefore / bands)) + " dB puis " + text (std::sqrt (farAfter / bands)) + " dB");
                writeWav (folder.getChildFile ("voix-bruitee.wav"), noisy);
                writeWav (folder.getChildFile ("voix-nettoyee.wav"), cleaned);
            }
        }

        //======================================================================
        report.log ("-- Tous les effets");

        for (auto& type : getEffectTypes())
        {
            auto& effect = make (type.type.toRawUTF8());
            auto noise = makeNoise (0.3f, 10.0, sr, true);
            const auto ms = process (effect, noise, sr);
            report.check (ms < 700.0, type.type + " : assez leger", text (ms / 100.0, 2) + " % d'un coeur");

            // Réglages au hasard, y compris les extrêmes : le son ne doit jamais s'emballer.
            juce::Random random (5);
            float loudest = 0.0f;
            bool finite = true;
            effect.baseClassInitialise ({ {}, sr, 512 });

            for (int block = 0; block < 1500; ++block)
            {
                if (block % 20 == 0)
                    for (size_t i = 0; i < type.params.size(); ++i)
                        effect.setValue ((int) i, juce::jmap (random.nextInt (3) == 0 ? (float) random.nextInt (2) : random.nextFloat(),
                                                              type.params[i].minimum, type.params[i].maximum));
                if (block % 150 == 149)
                    effect.setOn (! effect.isOn());

                auto audio = makeNoise (0.25f, 512.0 / sr, sr, true);
                effect.applyToBuffer ({ &audio, juce::AudioChannelSet::stereo(), 0, audio.getNumSamples(), nullptr, 0.0, {}, true, false, false, false });
                loudest = juce::jmax (loudest, audio.getMagnitude (0, audio.getNumSamples()));

                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < audio.getNumSamples(); ++i)
                        finite = finite && std::isfinite (audio.getSample (c, i));
            }

            effect.baseClassDeinitialise();
            effect.setOn (true);
            report.check (finite && db (loudest) < 45.0f, type.type + " : stable avec des reglages au hasard", "pic " + text (db (loudest)) + " dB");

            // Éteindre l'effet rend exactement le son d'origine.
            effect.setOn (false);
            auto original = makeNoise (0.3f, 0.5, sr, true), out = original;
            process (effect, out, sr);
            report.check (largestDifference (out, original, 0) == 0.0f && effect.getLatencySeconds() == 0.0, type.type + " : eteint, il ne fait rien");
        }

        session.close();
        studio.engine.getDeviceManager().closeDevices();
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
