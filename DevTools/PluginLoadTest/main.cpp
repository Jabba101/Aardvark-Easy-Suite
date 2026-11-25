// DevTools: a tiny host that loads a VST3 the way a DAW does - find it, make it, prepare, play notes, save /
// restore its state, open / close its window - printing each step, so a crash shows where it happened.
// Built only with -DEASY_DEVHOST=ON (see .github/workflows/loadtest.yml).
// loads a VST3 the way a DAW does, and plays a few notes through it
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    juce::VST3PluginFormat fmt; juce::OwnedArray<juce::PluginDescription> found;
    fmt.findAllTypesForFile(found, argv[1]); std::printf("found %d\n", found.size()); std::fflush(stdout);
    if (found.isEmpty()) return 1;
    juce::String err; double sr = argc > 2 ? atof(argv[2]) : 44100; int blk = argc > 3 ? atoi(argv[3]) : 512;
    auto inst = fmt.createInstanceFromDescription(*found[0], sr, blk, err);
    std::printf("instance %s %s\n", inst ? "ok" : "FAILED", err.toRawUTF8()); std::fflush(stdout); if (!inst) return 2;
    inst->enableAllBuses();
    std::printf("buses in %d out %d\n", inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()); std::fflush(stdout);
    inst->prepareToPlay(sr, blk); std::printf("prepared, latency %d\n", inst->getLatencySamples()); std::fflush(stdout);
    juce::AudioBuffer<float> b(std::max(2, inst->getTotalNumOutputChannels()), blk); float pk = 0;
    for (int i = 0; i < 200; ++i) { juce::MidiBuffer m; if (i % 20 == 0) { m.addEvent(juce::MidiMessage::noteOn(10, 36 + (i / 20) % 8, 0.9f), 10); }
        b.clear(); inst->processBlock(b, m); pk = std::max(pk, b.getMagnitude(0, blk)); }
    std::printf("played, peak %.3f\n", pk); std::fflush(stdout);
    juce::MemoryBlock st; inst->getStateInformation(st); inst->setStateInformation(st.getData(), int(st.getSize())); std::printf("state %d bytes ok\n", int(st.getSize()));
    if (auto* ed = inst->createEditorIfNeeded()) { std::printf("editor %d x %d\n", ed->getWidth(), ed->getHeight()); delete ed; }
    inst->releaseResources(); inst.reset(); std::printf("closed ok\n");
}
