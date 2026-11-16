// Hunting a pop at the start of a track (not shipped): every strip preset, silence then sound,
// with SLEEP allowed against a strip that never sleeps.
#include "PluginProcessor.h"
#include "BenchCommon.h"
using namespace bench;

namespace
{
    std::unique_ptr<EasyStripAudioProcessor> fresh()
    {
        auto p = std::make_unique<EasyStripAudioProcessor>();
        auto layout = p->getBusesLayout();
        if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
        p->setBusesLayout (layout); p->setRateAndBufferSizeDetails (sr, block); p->prepareToPlay (sr, block);
        return p;
    }

    juce::AudioBuffer<float> run (EasyStripAudioProcessor& p, const juce::AudioBuffer<float>& in, int* firstAsleep = nullptr)
    {
        juce::AudioBuffer<float> out (2, in.getNumSamples()), work (2, block);
        juce::MidiBuffer midi;
        for (int start = 0; start + block <= in.getNumSamples(); start += block)
        {
            for (int ch = 0; ch < 2; ++ch) work.copyFrom (ch, 0, in, ch, start, block);
            p.processBlock (work, midi);
            if (firstAsleep != nullptr && *firstAsleep < 0 && p.isAsleep()) *firstAsleep = start;
            for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, start, work, ch, 0, block);
        }
        return out;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::cout << std::unitbuf;
    const int second = (int) sr, quiet = 6 * second, total = 9 * second;
    auto song = music (9.0);
    for (int ch = 0; ch < 2; ++ch) song.clear (ch, 0, quiet);

    auto keeper = fresh();
    const auto presets = keeper->getBuiltInPresets();
    int bad = 0;
    for (size_t i = 0; i < presets.size(); ++i)
    {
        auto a = fresh(); a->loadPreset (presets[i]);
        int asleepAt = -1;
        const auto slept = run (*a, song, &asleepAt);

        EasyStripAudioProcessor::setSleepAllowedForTesting (false);
        auto b = fresh(); b->loadPreset (presets[i]);
        const auto awake = run (*b, song);
        EasyStripAudioProcessor::setSleepAllowedForTesting (true);

        // The first 40 ms from the moment sound arrives (the strip's delay included): how different, relative to how loud it gets there
        const int from = quiet - 64, to = quiet + a->getLatencySamples() + (int) (0.040 * sr);
        float worst = 0.0f, loudest = 0.0f, jumpSlept = 0.0f, jumpAwake = 0.0f; int at = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int s = from; s < to; ++s)
            {
                const float d = std::abs (slept.getSample (ch, s) - awake.getSample (ch, s));
                loudest = std::max (loudest, std::abs (awake.getSample (ch, s)));
                jumpSlept = std::max (jumpSlept, std::abs (slept.getSample (ch, s) - slept.getSample (ch, s - 1)));
                jumpAwake = std::max (jumpAwake, std::abs (awake.getSample (ch, s) - awake.getSample (ch, s - 1)));
                if (d > worst) { worst = d; at = s; }
            }
        const float db = juce::Decibels::gainToDecibels (worst / std::max (1.0e-9f, loudest), -200.0f);
        if (db > -50.0f)
        {
            ++bad;
            std::cout << "  " << presets[i].name.paddedRight (' ', 44) << juce::String (db, 1).paddedLeft (' ', 7) << " dB at "
                      << juce::String ((at - quiet) * 1000.0 / sr, 2) << " ms (delay " << a->getLatencySamples() << " samples); biggest step slept " << jumpSlept << " awake " << jumpAwake
                      << (asleepAt < 0 ? "  NEVER SLEPT" : "") << "\n";
        }
    }
    std::cout << presets.size() << " presets, " << bad << " to look at\n";
    return 0;
}
