// What AMP, TAPE and CLIP put out when OVERSAMPLING switches 4x -> 8x (the start of an export) during near-silence
// (not shipped). Built twice: with the new oversampler, and (EASY_USE_JUCE_OVERSAMPLER) with JUCE's, as before 0.17.1.
#include "ValveAmp.h"
#include "TapeMachine.h"
#include "Clipper.h"
#include <iostream>

namespace
{
    constexpr double sr = 48000.0;
    constexpr int block = 512;

    template <typename Engine, typename Settings>
    void run (const char* name, Settings settings)
    {
        Engine e;
        e.prepare (sr, 2, settings);
        juce::Random random (3);
        juce::AudioBuffer<float> work (2, block);
        const auto feed = [&] (float level)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    work.setSample (ch, i, level * (random.nextFloat() * 2.0f - 1.0f));
            e.process (work);
            return work.getMagnitude (0, block);
        };
        for (int b = 0; b < 200; ++b) feed (0.3f);      // sound
        float before = 0.0f;
        for (int b = 0; b < 200; ++b) before = feed (1.0e-4f);   // near-silence, settled
        settings.quality = Engine::Quality::times8;     // the export starts
        e.setSettings (settings);
        float peak = 0.0f; int at = 0;
        for (int b = 0; b < 40; ++b) { const float p = feed (1.0e-4f); if (p > peak) { peak = p; at = b; } }
        std::cout << "  " << juce::String (name).paddedRight (' ', 26) << "settled " << juce::String (juce::Decibels::gainToDecibels (before, -200.0f), 1).paddedLeft (' ', 7)
                  << " dBFS; after the switch, peak " << juce::String (juce::Decibels::gainToDecibels (peak, -200.0f), 1).paddedLeft (' ', 7) << " dBFS ("
                  << juce::String (at * block * 1000.0 / sr, 0) << " ms later)\n";
    }
}

namespace
{
    /** A fresh start (prepare, or a reset), then near-silence straight away: the first 400 ms. */
    template <typename Engine, typename Settings>
    void fromFresh (const char* name, Settings settings, bool resetInstead)
    {
        Engine e;
        e.prepare (sr, 2, settings);
        juce::Random random (3);
        juce::AudioBuffer<float> work (2, block);
        const auto feed = [&] (float level)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    work.setSample (ch, i, level * (random.nextFloat() * 2.0f - 1.0f));
            e.process (work);
            return work.getMagnitude (0, block);
        };
        if (resetInstead)
        {
            for (int b = 0; b < 200; ++b) feed (0.3f);
            for (int b = 0; b < 200; ++b) feed (1.0e-4f);
            e.resetState();
        }
        float peak = 0.0f; int at = 0;
        for (int b = 0; b < 40; ++b) { const float p = feed (1.0e-4f); if (p > peak) { peak = p; at = b; } }
        std::cout << "  " << juce::String (name).paddedRight (' ', 26) << (resetInstead ? "after a reset:   " : "freshly prepared:") << " peak "
                  << juce::String (juce::Decibels::gainToDecibels (peak, -200.0f), 1).paddedLeft (' ', 7) << " dBFS (" << juce::String (at * block * 1000.0 / sr, 0) << " ms in)\n";
    }
}

int main()
{
   #if EASY_USE_JUCE_OVERSAMPLER
    std::cout << "JUCE's oversampler (as before 0.17.1):\n";
   #else
    std::cout << "the new oversampler:\n";
   #endif
    for (float drive : { 0.3f, 0.7f, 1.0f })
    {
        ValveAmp::Settings a; a.drive = drive;
        run<ValveAmp> (("AMP, DRIVE " + juce::String (juce::roundToInt (drive * 100)) + "%").toRawUTF8(), a);
        fromFresh<ValveAmp> (("AMP, DRIVE " + juce::String (juce::roundToInt (drive * 100)) + "%").toRawUTF8(), a, false);
        fromFresh<ValveAmp> (("AMP, DRIVE " + juce::String (juce::roundToInt (drive * 100)) + "%").toRawUTF8(), a, true);
    }
    for (float db : { 0.0f, 9.0f, 18.0f })
    {
        TapeMachine::Settings t; t.driveDb = db;
        run<TapeMachine> (("TAPE, DRIVE +" + juce::String ((int) db)).toRawUTF8(), t);
    }
    for (float push : { 0.0f, 12.0f })
    {
        Clipper::Settings c; c.pushDb = push;
        run<Clipper> (("CLIP, PUSH +" + juce::String ((int) push)).toRawUTF8(), c);
        c.bias = 0.5f;
        run<Clipper> (("CLIP, PUSH +" + juce::String ((int) push) + ", BIAS 50").toRawUTF8(), c);
    }
    return 0;
}
