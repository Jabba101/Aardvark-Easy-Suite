// Aardvark Kit - the modelled drum kit as a VST3 instrument. PLAYABLE CORE (25 Nov 2026): plays the user's modelled
// kit from MIDI (General MIDI note numbers), with the measured strength layers and per-stroke variation, the shared
// cymbal resonators, the ride's STICK and the open hat choked by the closed / pedal hat. No mixer or custom window yet.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Kit/CymEngine.h"

class AardvarkKitProcessor : public juce::AudioProcessor {
public:
    AardvarkKitProcessor();
    const juce::String getName() const override { return "Aardvark Kit"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override;
    void setStateInformation(const void* d, int n) override;

    juce::AudioProcessorValueTreeState params;

private:
    static constexpr int VOICES = 12;                          // strokes per drum that can ring at once
    struct DrumSlot { const kit::Drum* drum = nullptr; std::array<kit::DrumVoice, VOICES> v; float gain = 1, pan = 0; int next = 0; };
    struct CymSlot { kit::Cymbal* cym = nullptr; float gain = 1, pan = 0; };

    kit::Kit kit; kit::Cymbals cymbals;
    std::map<std::string, DrumSlot> drums; std::map<std::string, CymSlot> cyms;
    std::mt19937 rng{2026};
    std::vector<float> mono, outL, outR;                       // (at the engine's 48 kHz)
    juce::LagrangeInterpolator interpL, interpR; double hostRate = 48000, fracCarry = 0;
    std::atomic<float>* pVolume = nullptr; std::atomic<float>* pStick = nullptr; std::atomic<float>* pVary = nullptr;

    void noteOn(int note, float velocity);
    void renderEngine(int from, int to);                       // engine samples [from, to) into outL / outR
    static void addPanned(const float* src, float* L, float* R, int n, float gain, float pan);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AardvarkKitProcessor)
};
