// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Plugins d'essai : 0 = règle le volume avec un retard connu, 1 = plante dès l'ouverture, 2 = reste bloqué une minute à l'ouverture.
#include <juce_audio_utils/juce_audio_utils.h>

class Essai  : public juce::AudioProcessor
{
public:
    static constexpr int delaySamples = 1000;

    Essai() : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo()).withOutput ("Output", juce::AudioChannelSet::stereo()))
    {
       #if ESSAI_GENRE == 1
        *reinterpret_cast<volatile int*> (juce::Time::getMillisecondCounter() == 0 ? 8 : 4) = 1;
       #elif ESSAI_GENRE == 2
        juce::Thread::sleep (60000);
       #endif

        addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", 0.0f, 2.0f, 0.5f));
        setLatencySamples (delaySamples);
    }

    const juce::String getName() const override                 { return JucePlugin_Name; }
    void prepareToPlay (double, int) override                   { line.setSize (2, delaySamples); line.clear(); position = 0; }
    void releaseResources() override                            {}

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int i = 0; i < b.getNumSamples(); ++i, position = (position + 1) % delaySamples)
            for (int c = 0; c < juce::jmin (2, b.getNumChannels()); ++c)
            {
                const auto old = line.getSample (c, position);
                line.setSample (c, position, b.getSample (c, i));
                b.setSample (c, i, old * gain->get());
            }
    }

    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override         { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override                             { return true; }
    bool acceptsMidi() const override                           { return false; }
    bool producesMidi() const override                          { return false; }
    double getTailLengthSeconds() const override                { return 0.0; }
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock& m) override    { juce::MemoryOutputStream (m, false).writeFloat (*gain); }
    void setStateInformation (const void* d, int n) override    { if (n >= 4) *gain = juce::MemoryInputStream (d, (size_t) n, false).readFloat(); }

private:
    juce::AudioParameterFloat* gain = nullptr;
    juce::AudioBuffer<float> line;
    int position = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()        { return new Essai(); }
