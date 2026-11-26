// Aardvark Kit's window (0.6, 26 Nov 2026): the Easy Suite's HOLOGRAM look.
//   MIXER   - a strip per drum and cymbal (meter, fader, pan, MUTE, SOLO, whether a sample plays), grouped under their
//             group's strip (meter, fader, MUTE, its Easy Strip: open it / ON), the OVERHEADS group (with SOLO and
//             WIDTH), and MASTER (volume, the output meter, PEAK / CLIP - click to clear, ride STICK, VARIATION).
//   SAMPLES - a row per channel: load / clear a sample, OFF / LAYER / REPLACE, its level.
// 0.6.1: KIT PRESETS in the header (the name - click for the list -, < >, SAVE, LOAD); bigger text throughout.
// Underneath, the ticker: what a control is set to while it moves, and how to use the window.
// (0.4-0.5 had a small tabbed window with the host's plain control list.)
#pragma once
#include "PluginProcessor.h"
#include "HoloLook.h"
#include "HoloControls.h"

class AardvarkKitEditor : public juce::AudioProcessorEditor, public Holo::Host, private juce::Timer {
public:
    explicit AardvarkKitEditor(AardvarkKitProcessor&);
    ~AardvarkKitEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    // Holo::Host
    void showValue(const juce::String& title, const juce::String& valueWithUnits) override;
    void valueShown() override;
    void typeValue(juce::Component& owner, juce::Rectangle<int> area, const juce::String& current, std::function<void(const juce::String&)> onEntered) override;

    void openStrip(int group);                                  // (a group's Easy Strip, in its own window)
    void setTicker(const juce::String& title, const juce::String& text, juce::Colour = Holo::Colours::cyan);

    struct ChannelStrip; struct GroupStrip; struct MasterStrip; struct MixerPage; struct SamplesPage; struct StripWindow; struct PresetBar;

private:
    void timerCallback() override;
    void showPage(int page);

    AardvarkKitProcessor& proc;
    Holo::Button mixerButton{"MIXER", Holo::Colours::selected, Holo::Button::Style::view}, samplesButton{"SAMPLES", Holo::Colours::selected, Holo::Button::Style::view};
    std::unique_ptr<PresetBar> presetBar;
    std::unique_ptr<MixerPage> mixer;
    std::unique_ptr<SamplesPage> samples;
    std::array<std::unique_ptr<StripWindow>, AardvarkKitProcessor::NUM_GROUPS> stripWindows;
    juce::Rectangle<int> header, ticker;
    juce::String tickerTitle, tickerText; juce::Colour tickerColour{Holo::Colours::cyan};
    bool showingValue = false;
    juce::TextEditor entry; std::function<void(const juce::String&)> onEntry;
    int page = 0, ticks = 0;
    std::array<int, AardvarkKitProcessor::NUM_GROUPS> modulesOn{-1, -1, -1, -1, -1};   // (modules on in each strip, last look: -1 = not looked yet)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AardvarkKitEditor)
};
