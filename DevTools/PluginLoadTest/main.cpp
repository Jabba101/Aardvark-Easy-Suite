// DevTools: a tiny host that loads a VST3 the way a DAW does - find it, make it, prepare, play notes, save /
// restore its state, open / close its window - printing each step, so a crash shows where it happened.
// Built only with -DEASY_DEVHOST=ON (see .github/workflows/loadtest.yml).
// loads a VST3 the way a DAW does, and plays a few notes through it
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
static int run(int argc, char** argv);
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    // argument 4: run it all on a thread with this much stack (kB) - DAWs don't always give a plugin the usual 1 MB
    if (argc > 4) {
        struct T : juce::Thread { int ac; char** av; int rc = -1; T(int a, char** v, size_t kb) : juce::Thread("load", kb * 1024), ac(a), av(v) {} void run() override { rc = ::run(ac, av); } };
        T t(argc, argv, size_t(atoi(argv[4]))); std::printf("on a thread with %s kB of stack\n", argv[4]); std::fflush(stdout);
        t.startThread(); while (t.isThreadRunning()) juce::MessageManager::getInstance()->runDispatchLoopUntil(50); return t.rc;   // (the message loop keeps running, as in a DAW)
    }
    return run(argc, argv);
}
static int run(int argc, char** argv) {
    juce::VST3PluginFormat fmt; juce::OwnedArray<juce::PluginDescription> found;
    std::unique_ptr<juce::AudioPluginInstance> other;   // argument 5: another plugin, loaded first and kept running alongside
    if (argc > 5) { juce::OwnedArray<juce::PluginDescription> f2; fmt.findAllTypesForFile(f2, argv[5]); juce::String e2;
        if (!f2.isEmpty()) other = fmt.createInstanceFromDescription(*f2[0], 44100, 512, e2);
        std::printf("other plugin %s: %s\n", argv[5], other ? "loaded" : "FAILED"); std::fflush(stdout);
        if (other) { other->prepareToPlay(44100, 512); juce::AudioBuffer<float> b(std::max(2, other->getTotalNumOutputChannels()), 512); juce::MidiBuffer m; other->processBlock(b, m); } }
    fmt.findAllTypesForFile(found, argv[1]); std::printf("found %d\n", found.size()); std::fflush(stdout);
    if (found.isEmpty()) return 1;
    juce::String err; double sr = argc > 2 ? atof(argv[2]) : 44100; int blk = argc > 3 ? atoi(argv[3]) : 512;
    auto inst = fmt.createInstanceFromDescription(*found[0], sr, blk, err);
    std::printf("instance %s %s\n", inst ? "ok" : "FAILED", err.toRawUTF8()); std::fflush(stdout); if (!inst) return 2;
    inst->enableAllBuses();
    { juce::AudioBuffer<float> early(2, blk); juce::MidiBuffer m; inst->processBlock(early, m); std::printf("played before prepare ok\n"); std::fflush(stdout); }
    std::printf("buses in %d out %d\n", inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()); std::fflush(stdout);
    inst->prepareToPlay(sr, blk); std::printf("prepared, latency %d\n", inst->getLatencySamples()); std::fflush(stdout);
    juce::AudioBuffer<float> b(std::max(2, inst->getTotalNumOutputChannels()), blk); float pk = 0;
    for (int i = 0; i < 200; ++i) { juce::MidiBuffer m; if (i % 20 == 0) { m.addEvent(juce::MidiMessage::noteOn(10, 36 + (i / 20) % 8, 0.9f), 10); }
        b.clear(); inst->processBlock(b, m); pk = std::max(pk, b.getMagnitude(0, blk)); }
    std::printf("played, peak %.3f\n", pk); std::fflush(stdout);
    juce::MemoryBlock st; inst->getStateInformation(st); inst->setStateInformation(st.getData(), int(st.getSize())); std::printf("state %d bytes ok\n", int(st.getSize()));
    if (auto* ed = inst->createEditorIfNeeded()) { std::printf("editor %d x %d\n", ed->getWidth(), ed->getHeight()); delete ed; }
    { juce::String e3; auto second = fmt.createInstanceFromDescription(*found[0], sr, blk, e3); std::printf("second kit %s\n", second ? "ok" : "FAILED"); std::fflush(stdout); }
    inst->releaseResources(); inst.reset(); std::printf("closed ok\n"); std::fflush(stdout);
    return 0;
}
