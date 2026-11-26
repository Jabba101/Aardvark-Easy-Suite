// Aardvark Kit - the modelled drum kit as a VST3 instrument.
// 0.1 (25 Nov 2026) PLAYABLE CORE: plays the user's modelled kit from MIDI (General MIDI note numbers), with the
// measured strength layers and per-stroke variation, the shared cymbal resonators, the ride's STICK and the open hat
// choked by the closed / pedal hat.
// 0.2 MIXER: a channel per drum and cymbal (volume, pan, mute, solo), summed into group buses (kick, snare, toms,
// cymbals - each with a volume and mute), then the master. The group buses are where each group's Easy Strip goes later.
// 0.3 OVERHEADS: the drums heard by the overhead pair (each drum's measured response + noise layer), their own group
// with volume, mute, solo and width. They come out 7.7 ms late (the response starts before the close sound arrives,
// and the convolution works in blocks), so everything else is delayed to match and the host is told (latency).
// 0.4 SAMPLES + WINDOW: a sample slot per channel - Off, Layer (with the model) or Replace (the model drum silent,
// overheads too) - with its own level; velocity scales it as the model's strokes. Loaded on the message thread and
// swapped in under a lock the audio thread only ever TRIES (if it's busy, that one block plays without samples); the
// file paths are saved with the project. A small window with
// two tabs: Mixer (all the controls) and Samples.
// 0.5 GROUP STRIPS: an Easy Strip on each group (kick, snare, toms, cymbals, overheads) - the real Easy Strip, every
// module, its own window - running on the group bus at the engine's 48 kHz. Their delays differ (the EQ's MASTER
// mode), so each group waits for the slowest and the host is told the total. Each strip's settings are saved with
// the project. A strip only runs while its group's STRIP switch is on: an Easy Strip delays the sound by all its
// modules' delays (16 ms, even with every module off), so with every switch off the kit keeps its own 7.7 ms.
// 0.8 NATURAL PLAYING: FEEL per group (kick, snare, toms; 0 = machine, 100 % = as measured from the takes), every
// random draw kept within 2 spreads, two hands / feet alternating on fast strokes (the second consistently a touch
// softer and darker), and where the stick lands (the higher rings' balance) varying per stroke.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Kit/OhEngine.h"
#include "../EasyStrip/PluginProcessor.h"

// an Easy Strip inside the kit: it keeps the Easy Strip's own name, so your Easy Strip presets are found
struct KitStrip : public EasyStripAudioProcessor {
    juce::String getPresetFolderName() const override { return "Easy Strip"; }
    const juce::String getName() const override { return "Easy Strip"; }
};

// a loaded sample: mono, at the engine's 48 kHz
struct KitSample { std::vector<float> data; float peak = 1; juce::String path; };

// (0.9) a channel's samples: sorted by loudness into strengths - files within 1.5 dB of each other are alternatives
// (round robin) for one strength. Velocity picks the strength as the model picks its layers.
struct SampleSet {
    std::vector<std::unique_ptr<KitSample>> all;          // (quietest first)
    std::vector<std::vector<int>> layers; std::vector<float> layerDb;   // each strength: its samples, its peak (dB)
    float maxDb = 0; int last = -1;                       // (the loudest peak; the sample played last - not again next)
    void build();
    juce::StringArray paths() const { juce::StringArray a; for (auto& k : all) a.add(k->path); return a; }
};

class AardvarkKitProcessor : public juce::AudioProcessor {
public:
    AardvarkKitProcessor();
    const juce::String getName() const override { return "Aardvark Kit"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { double t = 6.0; for (auto& st : strips) if (st) t = std::max(t, st->getTailLengthSeconds()); return t; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override;
    void setStateInformation(const void* d, int n) override;

    juce::AudioProcessorValueTreeState params;

    enum Group { GKick, GSnare, GToms, GCymbals, GOverheads, NUM_GROUPS };
    struct ChannelDef { const char* id; const char* label; Group group; float levelDb, pan; };   // levelDb: a full stroke's peak at 0 dB
    static const std::vector<ChannelDef>& channelDefs();
    static const char* groupId(int g);
    static const char* groupLabel(int g);

    // samples (message thread): load a file into a channel's slot (true if it worked), clear it, what's loaded
    bool loadSample(int ch, const juce::File& f, juce::String* error = nullptr, bool turnOn = true);   // (turnOn: OFF -> LAYER)
    // several at once (0.9); add: to what's loaded already. problems: files that couldn't be read. True if any loaded.
    bool loadSamples(int ch, const juce::Array<juce::File>& files, bool add, juce::StringArray* problems = nullptr, bool turnOn = true);
    void clearSample(int ch);
    juce::String samplePath(int ch) const;                     // (all of them, joined by |)
    juce::StringArray samplePaths(int ch) const;
    juce::String sampleSummary(int ch) const;                  // (one file's name, or "5 samples, 3 strengths")
    std::function<void()> onSamplesChanged;                    // (the window refreshes its names)

    // kit presets (message thread): the whole kit - every control, the samples by path, the group strips
    static juce::File presetFolder();                          // Documents\Aardvark Kit\Presets
    bool saveKitPreset(const juce::File&);
    bool loadKitPreset(const juce::File&, juce::StringArray* missing = nullptr);
    juce::String presetName;                                   // (the last preset saved or loaded; saved with the project)

    // levels for the window's meters (peaks since the window last looked: it takes them with exchange(0))
    struct Level { std::atomic<float> l{0}, r{0}; void feed(float a, float b) { if (a > l.load(std::memory_order_relaxed)) l.store(a, std::memory_order_relaxed); if (b > r.load(std::memory_order_relaxed)) r.store(b, std::memory_order_relaxed); } };
    std::array<Level, 13> chLevel; std::array<Level, NUM_GROUPS> groupLevel; Level outLevel;
    std::atomic<float> outHighest{0};                          // (the loudest output peak since CLIP was last cleared)
    std::atomic<bool> outClipped{false};                       // (the output went over 0 dBFS: lit until cleared)

    // each group's Easy Strip (for the window: open its own window)
    EasyStripAudioProcessor& getStrip(int g) { return *strips[size_t(g)]; }
    enum SampleMode { SmpOff, SmpLayer, SmpReplace };

private:
    static constexpr int VOICES = 12;                          // strokes per drum that can ring at once
    struct DrumSlot { const kit::Drum* drum = nullptr; std::array<kit::DrumVoice, VOICES> v; float gain = 1; int ch = 0, next = 0; kit::OhDrum* oh = nullptr; std::string name; };
    struct CymSlot { kit::Cymbal* cym = nullptr; float gain = 1; int ch = 0; };
    struct Channel {
        std::atomic<float>* vol = nullptr; std::atomic<float>* pan = nullptr; std::atomic<float>* mute = nullptr; std::atomic<float>* solo = nullptr;
        float gl = 0, gr = 0, tl = 0, tr = 0;                  // gains now / at the block's end (ramped: no zipper noise)
        int group = 0;
    };
    struct GroupBus {
        std::atomic<float>* vol = nullptr; std::atomic<float>* mute = nullptr; float g = 0, t = 0; std::vector<float> L, R, dL, dR; int dPos = 0;   // dL/dR: the delay line (see 0.3)
        std::vector<float> cL, cR; int cPos = 0, cDelay = 0;    // after the strip: waits for the slowest strip (0.5)
        std::atomic<float>* stripOn = nullptr; bool wasOn = false;
        std::atomic<float>* feel = nullptr; int64_t lastStroke = -1; int hand = 0;   // (0.8: FEEL, and which hand played last)
    };
    std::array<std::unique_ptr<KitStrip>, NUM_GROUPS> strips;
    int stripLatency = 0, reportedLatency = -1; double stripRate = 0; int stripBlock = 0;
    void alignStrips(int m);

    kit::Kit kit; kit::Cymbals cymbals; kit::Overheads oh;
    std::vector<float> ohL, ohR, ohNoise;                               // (the overheads' convolution, already late by the latency)
    std::atomic<float>* pOhSolo = nullptr; std::atomic<float>* pOhWidth = nullptr; float ohWidth = 1;
    std::map<std::string, DrumSlot> drums; std::map<std::string, CymSlot> cyms;
    std::vector<Channel> channels; std::array<GroupBus, NUM_GROUPS> groups;
    std::mt19937 rng{2026};
    std::vector<float> mono, outL, outR;                       // (at the engine's 48 kHz)
    juce::LagrangeInterpolator interpL, interpR; double hostRate = 48000, fracCarry = 0; int blockLen = 1;
    std::atomic<float>* pVolume = nullptr; std::atomic<float>* pStick = nullptr; std::atomic<float>* pVary = nullptr; std::atomic<float>* pStickType = nullptr;
    float masterG = 0;
    int64_t engineTime = 0; int curPos = 0;                    // (engine samples since start; the block offset being played)
    kit::DrumVoice scratch; std::vector<float> x0;             // (a new stroke's start, worked out ahead for the overheads)

    struct SampleSlot { std::unique_ptr<SampleSet> active; std::atomic<float>* mode = nullptr; std::atomic<float>* gainDb = nullptr; float norm = 1; };
    struct SampleVoice { const KitSample* s = nullptr; size_t pos = 0; float gain = 0, fade = 1, fadeStep = 0; int ch = -1; };
    std::vector<SampleSlot> slots; std::array<SampleVoice, 64> svoices; juce::AudioFormatManager formats;
    juce::SpinLock sampleLock; bool samplesOn = false;          // (samplesOn: this block holds the lock)
    void setSample(int ch, std::unique_ptr<SampleSet> s);      // (message thread)
    std::unique_ptr<KitSample> readSample(const juce::File& f, juce::String* error);
    juce::ValueTree makeState();
    void applyState(const juce::ValueTree&, juce::StringArray* missing);
    void playSample(int ch, float v, bool chokeOthers, float extraDb = 0.f);   // (extraDb: FEEL and the hands, 0.9)
    struct StrokeFeel { float feel = 1; int hand = 0; };
    StrokeFeel nextStroke(int group);                          // (which hand plays this stroke, and the group's FEEL)
    void renderSamples(int from, int to);
    int sampleMode(int ch) const;

    int preparedBlock = 0;                                     // (the largest block the host said it would send)
    void processChunk(juce::AudioBuffer<float>&, juce::MidiBuffer&);

    void noteOn(int note, float velocity);
    void renderEngine(int from, int to);                       // engine samples [from, to) into the group buses
    void updateTargets();
    void mixInto(int ch, const float* src, int from, int n);
    void delayBus(GroupBus& g, int m);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AardvarkKitProcessor)
};
