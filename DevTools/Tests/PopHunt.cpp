// The thump at the start of an export (not shipped). In the user's file: from near-silence at the very start, a
// full-scale, sub-bass swing lasting ~80 ms, before the music. Here: a strip in real time (sound, then silence),
// then an export begins with 150 ms of very quiet noise (-80 dBFS) before the sound. How loud is that lead-in?
#include "PluginProcessor.h"
#include "BenchCommon.h"
using namespace bench;
using S = EasyStripAudioProcessor;

namespace
{
    std::unique_ptr<S> fresh (const Preset& preset)
    {
        auto p = std::make_unique<S>();
        auto layout = p->getBusesLayout();
        if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
        p->setBusesLayout (layout); p->setRateAndBufferSizeDetails (sr, block); p->prepareToPlay (sr, block);
        p->loadPreset (preset);
        return p;
    }

    /** Returns the lead-in's peak (dBFS) in the export. */
    float leadInPeak (S& p, const juce::AudioBuffer<float>& sound, bool exportMode, bool* rested)
    {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> work (2, block);
        juce::Random random (3);
        const auto feed = [&] (int from, int kind)   // 0 sound, 1 digital silence, 2 very quiet noise
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                if (kind == 0) work.copyFrom (ch, 0, sound, ch, from, block);
                else if (kind == 1) work.clear (ch, 0, block);
                else for (int i = 0; i < block; ++i) work.setSample (ch, i, 1.0e-4f * (random.nextFloat() * 2.0f - 1.0f));
            }
            p.processBlock (work, midi);
        };
        for (int b = 0; b < (int) (3.0 * sr / block); ++b) feed (b * block, 0);
        for (int b = 0; b < (int) (6.0 * sr / block); ++b) feed (0, 1);
        if (rested != nullptr) *rested = p.isAsleep();

        p.setNonRealtime (exportMode);
        float peak = 0.0f;
        for (int b = 0; b < (int) (0.15 * sr / block) + 1; ++b)
        {
            feed (0, 2);
            peak = std::max (peak, work.getMagnitude (0, block));
        }
        // (and the strip's delay's worth more, with the sound now arriving: only what comes out before the sound does)
        const int more = p.getLatencySamples() / block;
        for (int b = 0; b < more; ++b)
        {
            feed (b * block, 0);
            peak = std::max (peak, work.getMagnitude (0, block));
        }
        return juce::Decibels::gainToDecibels (peak, -200.0f);
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::cout << std::unitbuf;
    const auto sound = music (8.0);
    std::cout << "the lead-in's peak, dBFS (it goes in at -80):\n  " << juce::String ("preset").paddedRight (' ', 44)
              << "export, as 0.17   export, now   export, never rests   real time, rests   just started\n";

    S keeper;
    int shown = 0, count = 0;
    for (auto& preset : keeper.getBuiltInPresets())
    {
        ++count;
        bool rested = false;
        S::setExportMayRestForTesting (true);
        auto a = fresh (preset); const float as017 = leadInPeak (*a, sound, true, &rested);
        S::setExportMayRestForTesting (false);
        auto b = fresh (preset); const float now = leadInPeak (*b, sound, true, nullptr);
        S::setSleepAllowedForTesting (false);
        auto c = fresh (preset); const float never = leadInPeak (*c, sound, true, nullptr);
        S::setSleepAllowedForTesting (true);
        auto d = fresh (preset); const float realTime = leadInPeak (*d, sound, false, nullptr);

        // (and a strip that has only just been started: near-silence straight away)
        float freshPeak = 0.0f;
        {
            auto e = fresh (preset);
            juce::MidiBuffer midi; juce::AudioBuffer<float> work (2, block); juce::Random random (5);
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < block; ++i) work.setSample (ch, i, 1.0e-4f * (random.nextFloat() * 2.0f - 1.0f));
                e->processBlock (work, midi);
                freshPeak = std::max (freshPeak, work.getMagnitude (0, block));
            }
        }
        const float freshDb = juce::Decibels::gainToDecibels (freshPeak, -200.0f);

        if (std::max ({ as017, now, never, realTime, freshDb }) > -45.0f)
        {
            ++shown;
            std::cout << "  " << preset.name.paddedRight (' ', 44) << juce::String (as017, 1).paddedLeft (' ', 10) << juce::String (now, 1).paddedLeft (' ', 16)
                      << juce::String (never, 1).paddedLeft (' ', 18) << juce::String (realTime, 1).paddedLeft (' ', 20) << juce::String (freshDb, 1).paddedLeft (' ', 16) << (rested ? "" : "   (wasn't resting)") << "\n";
        }
    }
    std::cout << shown << " of " << count << " presets put out more than -45 dBFS before the sound starts\n";
    return 0;
}
