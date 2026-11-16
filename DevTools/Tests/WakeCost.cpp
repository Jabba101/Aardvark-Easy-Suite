// How long the first blocks take when a sleeping strip wakes (not shipped).
#include "PluginProcessor.h"
#include "BenchCommon.h"
using namespace bench;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String wanted = argc > 1 ? argv[1] : "Midnight Jazz";
    const auto audio = music (20.0);
    const int strips = 8;
    std::vector<std::unique_ptr<EasyStripAudioProcessor>> all;
    for (int s = 0; s < strips; ++s)
    {
        auto p = std::make_unique<EasyStripAudioProcessor>();
        auto layout = p->getBusesLayout();
        if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
        p->setBusesLayout (layout); p->setRateAndBufferSizeDetails (sr, block); p->prepareToPlay (sr, block);
        for (auto& preset : p->getBuiltInPresets()) if (preset.name.startsWith (wanted)) { p->loadPreset (preset); break; }
        all.push_back (std::move (p));
    }
    juce::MidiBuffer midi; juce::AudioBuffer<float> work (2, block);
    std::vector<char> junk (64 * 1024 * 1024);
    const auto oneBlock = [&] (int pos, bool quiet)
    {
        const auto t0 = std::chrono::steady_clock::now();
        for (auto& p : all)
        {
            for (int ch = 0; ch < 2; ++ch) { if (quiet) work.clear (ch, 0, block); else work.copyFrom (ch, 0, audio, ch, pos, block); }
            p->processBlock (work, midi);
        }
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    };
    for (bool allowed : { true, false })
    {
        EasyStripAudioProcessor::setSleepAllowedForTesting (allowed);
        for (auto& p : all) p->reset();
        double steady = 0.0; int count = 0;
        for (int b = 0; b < 300; ++b) { const double t = oneBlock (b * block, false); if (b > 100) { steady += t; ++count; } }
        for (int b = 0; b < 900; ++b) oneBlock (0, true);                     // ~10 s of silence
        for (size_t i = 0; i < junk.size(); i += 64) junk[i] = (char) i;       // (other programs' work: push the strips out of the processor's cache)
        std::cout << (allowed ? "SLEEP allowed" : "never sleeps ") << " (" << strips << " strips, " << wanted << "): steady " << juce::String (steady / count, 3)
                  << " ms a block (a block lasts " << juce::String (1000.0 * block / sr, 2) << " ms); asleep now: " << (all[0]->isAsleep() ? "yes" : "no") << "; after the silence:";
        for (int b = 0; b < 6; ++b) std::cout << " " << juce::String (oneBlock (b * block, false), 3);
        std::cout << " ms\n";
    }
    return 0;
}
