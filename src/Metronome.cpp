// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Metronome.h"

/** Ajoute les coups à ce qui part vers le casque, après tout le reste. */
struct Metronome::Output  : public juce::AudioProcessor
{
    explicit Output (Metronome& m) : metronome (m) {}

    void prepareToPlay (double rate, int) override                              { metronome.prepare (rate); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { metronome.process (b); }
    void releaseResources() override {}

    const juce::String getName() const override                 { return "Metronome"; }
    double getTailLengthSeconds() const override                { return 0.0; }
    bool acceptsMidi() const override                           { return false; }
    bool producesMidi() const override                          { return false; }
    juce::AudioProcessorEditor* createEditor() override         { return nullptr; }
    bool hasEditor() const override                             { return false; }
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    Metronome& metronome;
};

//==============================================================================
Metronome::Metronome (te::Engine& e) : engine (e)
{
    engine.getDeviceManager().setGlobalOutputAudioProcessor (std::make_unique<Output> (*this));
}

Metronome::~Metronome()
{
    attach (nullptr);
    engine.getDeviceManager().setGlobalOutputAudioProcessor (nullptr);
}

void Metronome::attach (te::Edit* newEdit)
{
    // Le moteur attend la fin du bloc en cours avant de nous retirer.
    if (edit != nullptr)
        edit->removeModifierTimer (*this);

    edit = newEdit;
    stopCounting();

    if (edit != nullptr)
        edit->addModifierTimer (*this);
}

void Metronome::setGrid (double beatSeconds, double newAnchor)
{
    beat = beatSeconds;
    anchor = newAnchor - beatSeconds * std::floor (newAnchor / beatSeconds);
}

void Metronome::countIn (te::TimePosition start, int numBeats)
{
    // Le premier temps de la prise : c'est la musique qui le joue, pas nous.
    const auto next = (juce::int64) std::ceil ((start.inSeconds() - 0.01 - anchor) / beat);
    firstCounted = next - numBeats;
    lastCounted = next - 1;
}

int Metronome::getCount (te::TimePosition now) const
{
    const auto number = (juce::int64) std::floor ((now.inSeconds() - anchor) / beat + 1.0e-6);
    return number > lastCounted ? 0 : (int) (lastCounted - juce::jmax (number, firstCounted.load())) + 1;
}

double Metronome::getNearestBeat (double seconds) const     { return getBeatTime ((juce::int64) std::round ((seconds - anchor) / beat)); }

//==============================================================================
void Metronome::prepare (double newSampleRate)
{
    if (sampleRate == newSampleRate)
        return;

    const auto length = (int) (0.045 * newSampleRate);
    clicks.setSize (2, length);

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < length; ++i)
        {
            const auto t = i / newSampleRate;
            clicks.setSample (ch, i, (float) (0.5 * std::exp (-t * 110.0) * juce::jmin (1.0, t * 4000.0) * std::sin (juce::MathConstants<double>::twoPi * (ch == 0 ? 1760.0 : 1175.0) * t)));
        }

    sampleRate = newSampleRate;
}

/** Appelé pendant le calcul de chaque bloc, y compris deux fois quand une boucle revient au début au milieu d'un bloc. */
void Metronome::updateStreamTime (te::TimePosition start, int numSamples)
{
    // L'export passe aussi par ici, depuis un autre thread.
    if (edit == nullptr || edit->isRendering() || sampleRate <= 0.0)
        return;

    const auto context = edit->getCurrentPlaybackContext();
    isPlaying = context != nullptr && context->isPlaying();

    if (! isPlaying || numSamples <= 0)
        return;

    latency = juce::jlimit (0, ringSize / 2, context->getLatencySamples());
    const auto from = (juce::int64) std::llround (start.inSeconds() * sampleRate);
    const auto toSample = [this] (juce::int64 number) { return (juce::int64) std::llround (getBeatTime (number) * sampleRate); };
    const auto clickLength = clicks.getNumSamples();

    for (auto number = (juce::int64) std::floor ((start.inSeconds() - anchor) / beat) - 1;; ++number)
    {
        const auto at = toSample (number) - from;

        if (at >= numSamples)
            break;

        const bool counted = number >= firstCounted && number <= lastCounted;

        if (at < 0 || ! (counted || on))
            continue;

        const auto source = clicks.getReadPointer (counted && number == firstCounted ? 0 : 1);

        for (int i = 0; i < clickLength; ++i)
            ring[(size_t) ((readPosition + written + latency + (int) at + i) & (ringSize - 1))] += source[i];

        isRingEmpty = false;
    }

    written += numSamples;
}

void Metronome::process (juce::AudioBuffer<float>& output)
{
    const auto numSamples = output.getNumSamples();
    written = 0;

    if (! std::exchange (isPlaying, false))
    {
        if (! std::exchange (isRingEmpty, true))
            std::fill (ring.begin(), ring.end(), 0.0f);

        return;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        auto& value = ring[(size_t) ((readPosition + i) & (ringSize - 1))];

        if (value != 0.0f)
            for (int ch = juce::jmin (2, output.getNumChannels()); --ch >= 0;)
                if (auto dest = output.getWritePointer (ch))
                    dest[i] += value;

        value = 0.0f;
    }

    readPosition = (readPosition + numSamples) & (ringSize - 1);
}
