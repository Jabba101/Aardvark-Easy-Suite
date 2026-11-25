// Aardvark Kit's small window (0.4): two tabs - Mixer (every control, as the host's plain list) and Samples (a row
// per channel: load / clear a sample, Off / Layer / Replace, its level). 0.5: a third tab, Strips - each group's
// Easy Strip, opened in its own window. The full window comes later.
#pragma once
#include "PluginProcessor.h"

class AardvarkKitEditor : public juce::AudioProcessorEditor {
public:
    explicit AardvarkKitEditor(AardvarkKitProcessor&);
    ~AardvarkKitEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct SamplesPage; struct StripsPage;
    AardvarkKitProcessor& proc;
    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    std::unique_ptr<juce::GenericAudioProcessorEditor> mixer;
    std::unique_ptr<SamplesPage> samples;
    std::unique_ptr<StripsPage> stripsPage;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AardvarkKitEditor)
};
