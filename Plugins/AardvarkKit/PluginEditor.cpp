#include "PluginEditor.h"

namespace {
const juce::Colour BG(0xff1d1f23), ROW(0xff262a30), TEXT(0xffe6e6e6), DIM(0xff9aa0a8), ACCENT(0xffe0a040);
}

// ---- the Samples tab: one row per channel ----------------------------------------------------------------------
struct AardvarkKitEditor::SamplesPage : public juce::Component {
    struct Row {
        juce::Label name, file; juce::TextButton load{"Load..."}, clear{"Clear"}; juce::ComboBox mode; juce::Slider level;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAtt;
    };
    AardvarkKitProcessor& proc; std::vector<std::unique_ptr<Row>> rows; juce::Label help, header[4];
    std::unique_ptr<juce::FileChooser> chooser; juce::File lastFolder;

    explicit SamplesPage(AardvarkKitProcessor& p) : proc(p) {
        help.setText("Load a WAV, AIFF or FLAC onto a drum or cymbal. Layer plays it with the modelled drum; Replace plays only "
                     "the sample (and that drum leaves the overheads too). It goes through the drum's own mixer channel. "
                     "Stereo files are made mono - pan them in the mixer.", juce::dontSendNotification);
        help.setColour(juce::Label::textColourId, DIM); help.setJustificationType(juce::Justification::topLeft); addAndMakeVisible(help);
        const char* hd[] = {"Channel", "Sample", "Use", "Level"};
        for (int i = 0; i < 4; ++i) { header[i].setText(hd[i], juce::dontSendNotification); header[i].setColour(juce::Label::textColourId, DIM); addAndMakeVisible(header[i]); }
        const auto& defs = AardvarkKitProcessor::channelDefs();
        for (size_t i = 0; i < defs.size(); ++i) {
            auto r = std::make_unique<Row>(); const int ch = int(i); juce::String id = juce::String("ch_") + defs[i].id;
            r->name.setText(defs[i].label, juce::dontSendNotification); r->name.setColour(juce::Label::textColourId, TEXT);
            r->file.setColour(juce::Label::textColourId, DIM);
            r->mode.addItemList({"Off", "Layer", "Replace"}, 1);
            r->modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.params, id + "_smpmode", r->mode);
            r->level.setSliderStyle(juce::Slider::LinearHorizontal); r->level.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
            r->level.setTextValueSuffix(" dB");
            r->levelAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, id + "_smpgain", r->level);
            r->load.onClick = [this, ch] { choose(ch); };
            r->clear.onClick = [this, ch] { proc.clearSample(ch); };
            for (juce::Component* c : std::initializer_list<juce::Component*>{&r->name, &r->file, &r->load, &r->clear, &r->mode, &r->level}) addAndMakeVisible(c);
            rows.push_back(std::move(r));
        }
        lastFolder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        refresh();
    }
    void choose(int ch) {
        chooser = std::make_unique<juce::FileChooser>("Load a sample for " + juce::String(AardvarkKitProcessor::channelDefs()[size_t(ch)].label),
                                                      lastFolder, "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, ch](const juce::FileChooser& fc) {
            auto f = fc.getResult(); if (f == juce::File()) return;
            lastFolder = f.getParentDirectory(); juce::String err;
            if (!proc.loadSample(ch, f, &err))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Aardvark Kit", err);
        });
    }
    void refresh() {
        for (size_t i = 0; i < rows.size(); ++i) {
            juce::String p = proc.samplePath(int(i)); auto& r = *rows[i];
            r.file.setText(p.isEmpty() ? juce::String("(none)") : juce::File(p).getFileName(), juce::dontSendNotification);
            r.file.setTooltip(p); r.file.setColour(juce::Label::textColourId, p.isEmpty() ? DIM : ACCENT);
            r.clear.setEnabled(p.isNotEmpty());
        }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(BG);
        for (size_t i = 0; i < rows.size(); ++i) if (i % 2 == 0) g.setColour(ROW), g.fillRect(rows[i]->name.getBounds().withX(8).withRight(getWidth() - 8).expanded(0, 2));
    }
    void resized() override {
        auto a = getLocalBounds().reduced(12, 8);
        help.setBounds(a.removeFromTop(40));
        auto h = a.removeFromTop(22);
        const int wName = 110, wFile = 250, wBtn = 70, wMode = 100;
        header[0].setBounds(h.removeFromLeft(wName)); header[1].setBounds(h.removeFromLeft(wFile + 2 * wBtn + 8)); header[2].setBounds(h.removeFromLeft(wMode + 8)); header[3].setBounds(h);
        for (auto& r : rows) {
            auto row = a.removeFromTop(30).reduced(0, 3);
            r->name.setBounds(row.removeFromLeft(wName)); r->file.setBounds(row.removeFromLeft(wFile));
            r->load.setBounds(row.removeFromLeft(wBtn).reduced(2, 0)); r->clear.setBounds(row.removeFromLeft(wBtn).reduced(2, 0)); row.removeFromLeft(8);
            r->mode.setBounds(row.removeFromLeft(wMode)); row.removeFromLeft(8); r->level.setBounds(row);
        }
    }
};

// ---- the Strips tab: each group's Easy Strip ---------------------------------------------------------------------
struct AardvarkKitEditor::StripsPage : public juce::Component, private juce::Timer {
    struct StripWindow : public juce::DocumentWindow {
        StripWindow(const juce::String& title, juce::AudioProcessorEditor* ed)
            : DocumentWindow(title, BG, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton) {
            setUsingNativeTitleBar(true); setContentOwned(ed, true); setResizable(ed->isResizable(), false);
            centreWithSize(getWidth(), getHeight()); setVisible(true);
        }
        void closeButtonPressed() override { setVisible(false); if (onClose) onClose(); }
        std::function<void()> onClose;
    };
    AardvarkKitProcessor& proc; juce::Label help; std::array<juce::TextButton, AardvarkKitProcessor::NUM_GROUPS> buttons;
    std::array<juce::ToggleButton, AardvarkKitProcessor::NUM_GROUPS> ins;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, AardvarkKitProcessor::NUM_GROUPS> inAtt;
    std::array<std::unique_ptr<StripWindow>, AardvarkKitProcessor::NUM_GROUPS> windows;

    explicit StripsPage(AardvarkKitProcessor& p) : proc(p) {
        help.setText("Each group can run through its own Easy Strip - every module, presets and all - before its group fader. "
                     "ON puts the strip in (it adds about 16 ms of delay, which your DAW makes up for); switching on any of "
                     "its modules ticks it for you. "
                     "Settings are saved with your project.", juce::dontSendNotification);
        help.setColour(juce::Label::textColourId, DIM); help.setJustificationType(juce::Justification::topLeft); addAndMakeVisible(help);
        for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) {
            auto& b = buttons[size_t(g)]; b.setButtonText(juce::String(AardvarkKitProcessor::groupLabel(g)).toUpperCase() + " STRIP");
            b.onClick = [this, g] { open(g); }; addAndMakeVisible(b);
            auto& t = ins[size_t(g)]; t.setButtonText("ON"); t.setColour(juce::ToggleButton::textColourId, TEXT); addAndMakeVisible(t);
            inAtt[size_t(g)] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, juce::String("grp_") + AardvarkKitProcessor::groupId(g) + "_strip", t);
        }
        startTimer(300);
    }
    ~StripsPage() override { stopTimer(); for (auto& w : windows) w.reset(); }
    // (a module switched on in a strip that isn't in yet: put it in)
    void timerCallback() override {
        for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) {
            auto* p = proc.params.getParameter(juce::String("grp_") + AardvarkKitProcessor::groupId(g) + "_strip");
            if (!p || p->getValue() > 0.5f) continue;
            auto& st = proc.getStrip(g); bool any = false;
            for (int m = 0; m < EasyStripAudioProcessor::numModules; ++m) any |= st.isModuleOn(m);
            if (any) { p->beginChangeGesture(); p->setValueNotifyingHost(1.f); p->endChangeGesture(); }
        }
    }
    void open(int g) {
        auto& w = windows[size_t(g)];
        if (w) { w->setVisible(true); w->toFront(true); return; }
        auto* ed = proc.getStrip(g).createEditorAndMakeActive(); if (!ed) return;
        w = std::make_unique<StripWindow>(juce::String("Aardvark Kit - ") + AardvarkKitProcessor::groupLabel(g) + " strip", ed);
        juce::Component::SafePointer<StripsPage> self(this);
        w->onClose = [self, g] { juce::MessageManager::callAsync([self, g] { if (self) self->windows[size_t(g)].reset(); }); };
    }
    void paint(juce::Graphics& g) override { g.fillAll(BG); }
    void resized() override {
        auto a = getLocalBounds().reduced(12, 8); help.setBounds(a.removeFromTop(40)); a.removeFromTop(10);
        for (size_t g = 0; g < buttons.size(); ++g) { auto r = a.removeFromTop(44); buttons[g].setBounds(r.removeFromLeft(260)); r.removeFromLeft(16); ins[g].setBounds(r.removeFromLeft(80)); a.removeFromTop(10); }
    }
};

// ---- the window ------------------------------------------------------------------------------------------------
AardvarkKitEditor::AardvarkKitEditor(AardvarkKitProcessor& p) : AudioProcessorEditor(p), proc(p) {
    kitLog("window: mixer page");
    mixer = std::make_unique<juce::GenericAudioProcessorEditor>(p);
    kitLog("window: samples page");
    samples = std::make_unique<SamplesPage>(p);
    kitLog("window: strips page");
    tabs.addTab("Mixer", BG, mixer.get(), false);
    tabs.addTab("Samples", BG, samples.get(), false);
    stripsPage = std::make_unique<StripsPage>(p);
    tabs.addTab("Strips", BG, stripsPage.get(), false);
    tabs.setTabBarDepth(30);
    addAndMakeVisible(tabs);
    proc.onSamplesChanged = [this] { juce::MessageManager::callAsync([sp = juce::Component::SafePointer<SamplesPage>(samples.get())] { if (sp) sp->refresh(); }); };
    setResizable(true, true); setResizeLimits(700, 450, 1600, 1000);
    setSize(820, 560);
    kitLog("window: made");
}

AardvarkKitEditor::~AardvarkKitEditor() { proc.onSamplesChanged = nullptr; stripsPage.reset(); }

void AardvarkKitEditor::paint(juce::Graphics& g) { static bool once = false; if (!once) { once = true; kitLog("window: first paint"); } g.fillAll(BG); }
void AardvarkKitEditor::resized() { tabs.setBounds(getLocalBounds()); }
