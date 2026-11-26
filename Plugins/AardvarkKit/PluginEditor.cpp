#include "PluginEditor.h"

using namespace Holo;

namespace {
constexpr int W = 1710, H = 760;                 // (the window at 100%)
constexpr int CH_W = 66, GROUP_W = 96, MASTER_W = 190, GAP = 14;

const juce::Colour GROUP_TINT[AardvarkKitProcessor::NUM_GROUPS] = {Colours::amp, Colours::eq, Colours::gate, Colours::ds, Colours::delay};

const char* HELP = "Drag a control up or down. Double-click its number to type one, anywhere else on it to reset. FEEL: how human a group plays (0 = machine). "
                   "A group's STRIP opens its Easy Strip; ON puts it in (about 16 ms of delay, made up for by your DAW).";

float toDb(float g) { return g > 1.0e-6f ? juce::Decibels::gainToDecibels(g) : -120.f; }

juce::RangedAudioParameter& P(AardvarkKitProcessor& p, const juce::String& id) {
    auto* r = dynamic_cast<juce::RangedAudioParameter*>(p.params.getParameter(id)); jassert(r != nullptr); return *r;
}

// a thin two-bar meter: -60 dB at the bottom, +6 at the top, 0 marked; falls back at 20 dB a second
struct ThinMeter : juce::Component {
    float shown[2] = {-120.f, -120.f}; juce::Colour tint = Colours::cyan;
    ThinMeter() { setInterceptsMouseClicks(false, false); }
    static float pos(float db) { return 1.f - juce::jlimit(0.f, 1.f, (db + 60.f) / 66.f); }
    void set(float l, float r, float dt) {
        float in[2] = {l, r}; bool changed = false;
        for (int c = 0; c < 2; ++c) { float v = std::max(in[c], shown[c] - 20.f * dt); if (std::abs(v - shown[c]) > 0.05f) changed = true; shown[c] = v; }
        if (changed) repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat(); const float bw = (r.getWidth() - 2.f) / 2.f;
        for (int c = 0; c < 2; ++c) {
            auto b = juce::Rectangle<float>(r.getX() + c * (bw + 2.f), r.getY(), bw, r.getHeight());
            g.setColour(juce::Colour(0xff0a1826)); g.fillRect(b);
            const float top = b.getY() + b.getHeight() * pos(shown[c]);
            if (top < b.getBottom()) {
                const float zero = b.getY() + b.getHeight() * pos(0.f);
                g.setGradientFill(juce::ColourGradient(tint.withAlpha(0.9f), 0, b.getBottom(), tint.brighter(0.4f), 0, b.getY(), false));
                g.fillRect(b.withTop(std::max(top, zero)));
                if (top < zero) { g.setColour(Colours::warn); g.fillRect(b.withTop(top).withBottom(zero)); }
            }
        }
        g.setColour(Colours::ink.withAlpha(0.35f)); g.fillRect(r.getX(), r.getY() + r.getHeight() * pos(0.f), r.getWidth(), 1.f);
    }
};

// a value you drag or type, drawn as a small glass box (the sample's level)
struct NumberBox : ParamControl {
    NumberBox(juce::RangedAudioParameter& p, const juce::String& title, Format f, const juce::String& unit, juce::Colour t) : ParamControl(p, title, f, unit) { tint = t; }
    juce::Rectangle<float> getNumberArea() const override { return getLocalBounds().toFloat(); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(juce::Colour(0xcc04101e)); g.fillPath(chamfered(r, 5.f));
        g.setColour(tint.withAlpha(0.7f)); g.strokePath(chamfered(r, 5.f), juce::PathStrokeType(1.f));
        const float frac = getNormalised(); g.setColour(tint.withAlpha(0.18f)); g.fillRect(r.reduced(3.f).withWidth((r.getWidth() - 6.f) * frac));
        drawGlowText(g, getValueText() + " " + getUnit(), r, juce::Justification::centred, text(18.f, 1), Colours::value, 0.4f);
    }
};
}

// ---- a channel: one drum or cymbal ---------------------------------------------------------------------------------
struct AardvarkKitEditor::ChannelStrip : juce::Component {
    AardvarkKitProcessor& proc; int ch; juce::String label; juce::Colour tint;
    ThinMeter meter; Bar fader; Ring pan;
    Button mute{"M", Colours::warn}, solo{"S", Colours::hazard};
    ButtonLink muteLink, soloLink;
    juce::String sampleText;

    ChannelStrip(AardvarkKitProcessor& p, int c, juce::Colour t)
        : proc(p), ch(c), label(AardvarkKitProcessor::channelDefs()[size_t(c)].label), tint(t),
          fader(P(p, id("_vol")), label, Format::db, "dB", t), pan(P(p, id("_pan")), label + " pan", Format::asText, "", Ring::small, t, false),
          muteLink(P(p, id("_mute")), mute), soloLink(P(p, id("_solo")), solo) {
        fader.showLabels = false; fader.valueFontSize = 20.f; pan.textScale = 1.2f; meter.tint = t;
        mute.fontSize = solo.fontSize = 18.f;
        for (juce::Component* x : std::initializer_list<juce::Component*>{&meter, &fader, &pan, &mute, &solo}) addAndMakeVisible(x);
        refreshSample();
    }
    juce::String id(const char* suffix) const { return juce::String("ch_") + AardvarkKitProcessor::channelDefs()[size_t(ch)].id + suffix; }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawGlowText(g, label.toUpperCase(), r.removeFromTop(22.f), juce::Justification::centred, text(label.length() > 8 ? 15.f : 17.f, 2), Colours::ink, 0.4f);
        if (sampleText.isNotEmpty())
            drawGlowText(g, sampleText, getLocalBounds().toFloat().removeFromBottom(16.f), juce::Justification::centred, text(14.f, 2), Colours::selected, 0.5f);
    }
    void resized() override {
        auto r = getLocalBounds(); r.removeFromTop(24);
        r.removeFromBottom(16);
        auto buttons = r.removeFromBottom(30); mute.setBounds(buttons.removeFromLeft(r.getWidth() / 2).reduced(3, 1)); solo.setBounds(buttons.reduced(3, 1));
        r.removeFromBottom(4);
        pan.setBounds(r.removeFromBottom(60).withSizeKeepingCentre(60, 60));
        r.removeFromBottom(4);
        meter.setBounds(r.removeFromLeft(12).reduced(0, 4)); r.removeFromLeft(2);
        fader.setBounds(r);
    }
    void refresh(float dt) {
        auto& L = proc.chLevel[size_t(ch)];
        meter.set(toDb(L.l.exchange(0.f)), toDb(L.r.exchange(0.f)), dt);
    }
    void refreshSample() {
        const bool has = proc.samplePath(ch).isNotEmpty();
        const int mode = juce::roundToInt(proc.params.getRawParameterValue(id("_smpmode"))->load());
        juce::String t = has && mode == 1 ? "+ SAMPLE" : has && mode == 2 ? "SAMPLE" : "";
        if (t != sampleText) { sampleText = t; repaint(); }
    }
};

// ---- a group: its fader, MUTE, and its Easy Strip --------------------------------------------------------------------
struct AardvarkKitEditor::GroupStrip : juce::Component {
    AardvarkKitEditor& ed; AardvarkKitProcessor& proc; int group; juce::Colour tint;
    ThinMeter meter; Bar fader;
    Button mute{"MUTE", Colours::warn}, stripButton{"STRIP", Colours::cyan}, on{"ON", Colours::delayMode, Button::Style::power};
    ButtonLink muteLink, onLink;
    std::unique_ptr<Button> solo; std::unique_ptr<ButtonLink> soloLink; std::unique_ptr<Ring> width, feel;

    GroupStrip(AardvarkKitEditor& e, AardvarkKitProcessor& p, int g)
        : ed(e), proc(p), group(g), tint(GROUP_TINT[g]),
          fader(P(p, id("_vol")), juce::String(AardvarkKitProcessor::groupLabel(g)) + " group", Format::db, "dB", GROUP_TINT[g]),
          muteLink(P(p, id("_mute")), mute), onLink(P(p, id("_strip")), on) {
        fader.showLabels = false; fader.valueFontSize = 20.f; meter.tint = tint;
        mute.fontSize = stripButton.fontSize = on.fontSize = 17.f;
        stripButton.onClick = [this] { ed.openStrip(group); };
        for (juce::Component* x : std::initializer_list<juce::Component*>{&meter, &fader, &mute, &stripButton, &on}) addAndMakeVisible(x);
        if (g == AardvarkKitProcessor::GOverheads) {
            solo = std::make_unique<Button>("SOLO", Colours::hazard); solo->fontSize = 17.f; addAndMakeVisible(*solo);
            soloLink = std::make_unique<ButtonLink>(P(p, id("_solo")), *solo);
            width = std::make_unique<Ring>(P(p, id("_width")), "WIDTH", Format::percent, "%", Ring::small, tint, true); width->textScale = 1.15f; addAndMakeVisible(*width);
        }
        if (g == AardvarkKitProcessor::GKick || g == AardvarkKitProcessor::GSnare || g == AardvarkKitProcessor::GToms) {   // (0.8)
            feel = std::make_unique<Ring>(P(p, id("_feel")), "FEEL", Format::percent, "%", Ring::small, tint, true); feel->textScale = 1.15f; addAndMakeVisible(*feel);
        }
    }
    juce::String id(const char* suffix) const { return juce::String("grp_") + AardvarkKitProcessor::groupId(group) + suffix; }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawGlowText(g, juce::String(AardvarkKitProcessor::groupLabel(group)).toUpperCase(), r.removeFromTop(24.f), juce::Justification::centred, display(14.f), tint, 0.7f);
    }
    void resized() override {
        auto r = getLocalBounds(); r.removeFromTop(26);
        auto row = [&](int h) { auto x = r.removeFromBottom(h); r.removeFromBottom(4); return x.reduced(4, 0); };
        { auto b = row(30); stripButton.setBounds(b.removeFromLeft(b.getWidth() * 3 / 5).reduced(1, 0)); on.setBounds(b.reduced(1, 0)); }
        if (solo) { auto b = row(30); mute.setBounds(b.removeFromLeft(b.getWidth() / 2).reduced(1, 0)); solo->setBounds(b.reduced(1, 0)); }
        else mute.setBounds(row(30));
        if (width) width->setBounds(row(width->getIdealHeight()).withSizeKeepingCentre(width->getIdealWidth(), width->getIdealHeight()));
        if (feel) feel->setBounds(row(feel->getIdealHeight()).withSizeKeepingCentre(feel->getIdealWidth(), feel->getIdealHeight()));
        r.reduce(8, 0);
        meter.setBounds(r.removeFromLeft(14).reduced(0, 4)); r.removeFromLeft(4);
        fader.setBounds(r);
    }
    void refresh(float dt) { auto& L = proc.groupLevel[size_t(group)]; meter.set(toDb(L.l.exchange(0.f)), toDb(L.r.exchange(0.f)), dt); }
};

// ---- MASTER: the volume, the output meter, PEAK / CLIP, and the kit's playing settings ----------------------------
struct AardvarkKitEditor::MasterStrip : juce::Component {
    AardvarkKitProcessor& proc;
    Bar volume; BigMeter out; Ring stick; Choice tip;
    Button vary{"VARIATION", Colours::gold, Button::Style::power}, clip{"", Colours::warn};
    ButtonLink varyLink;
    float shownPeak = -1000.f; bool shownClip = false;

    explicit MasterStrip(AardvarkKitProcessor& p)
        : proc(p), volume(P(p, "volume"), "Master volume", Format::db, "dB", Colours::cyan),
          stick(P(p, "stick"), "RIDE STICK", Format::signedDb, "dB", Ring::small, Colours::gold, true),
          tip(P(p, "sticktype"), juce::StringArray{"WOOD", "NYLON"}, Colours::gold, true), varyLink(P(p, "vary"), vary) {
        tip.segmentHeight = 28; tip.fontSize = 15.f;
        stick.textScale = 1.15f; volume.valueFontSize = 20.f;
        volume.showLabels = false; vary.fontSize = 17.f; clip.fontSize = 18.f;
        clip.onClick = [this] { proc.outHighest.store(0.f); proc.outClipped.store(false); update(true); };
        for (juce::Component* x : std::initializer_list<juce::Component*>{&volume, &out, &stick, &tip, &vary, &clip}) addAndMakeVisible(x);
        update(true);
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawGlowText(g, "MASTER", r.removeFromTop(24.f), juce::Justification::centred, display(15.f), Colours::cyan, 0.7f);
        auto labels = getLocalBounds().toFloat().removeFromTop(46.f).removeFromBottom(18.f);
        drawGlowText(g, "VOLUME", labels.removeFromLeft(r.getWidth() * 0.45f), juce::Justification::centred, text(15.f, 2), Colours::dim, 0.2f);
        drawGlowText(g, "OUTPUT", labels, juce::Justification::centred, text(15.f, 2), Colours::dim, 0.2f);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(6, 0); r.removeFromTop(48);
        auto bottomRow = r.removeFromBottom(30); vary.setBounds(bottomRow.reduced(4, 0)); r.removeFromBottom(6);
        tip.setBounds(r.removeFromBottom(30).reduced(4, 0)); r.removeFromBottom(2);
        stick.setBounds(r.removeFromBottom(stick.getIdealHeight()).withSizeKeepingCentre(stick.getIdealWidth(), stick.getIdealHeight())); r.removeFromBottom(4);
        clip.setBounds(r.removeFromBottom(34).reduced(4, 0)); r.removeFromBottom(6);
        volume.setBounds(r.removeFromLeft(int(r.getWidth() * 0.45f)));
        out.setBounds(r.reduced(10, 0));
    }
    void update(bool force = false) {
        const float pk = toDb(proc.outHighest.load()); const bool cl = proc.outClipped.load();
        if (force || std::abs(pk - shownPeak) > 0.05f || cl != shownClip) {
            shownPeak = pk; shownClip = cl;
            clip.setButtonText(cl ? "CLIP  " + juce::String(pk, 1) : pk < -100.f ? juce::String("PEAK  --") : "PEAK  " + juce::String(pk, 1));
            clip.setToggleState(cl, juce::dontSendNotification);
        }
    }
    void refresh() {
        out.setLevels(toDb(proc.outLevel.l.exchange(0.f)), toDb(proc.outLevel.r.exchange(0.f)));
        update();
    }
};

// ---- the MIXER page ------------------------------------------------------------------------------------------------
struct AardvarkKitEditor::MixerPage : juce::Component {
    std::vector<std::unique_ptr<ChannelStrip>> channels; std::vector<std::unique_ptr<GroupStrip>> groups; MasterStrip master;
    std::vector<juce::Rectangle<int>> blocks; std::vector<juce::Colour> blockTints;

    MixerPage(AardvarkKitEditor& ed, AardvarkKitProcessor& p) : master(p) {
        const auto& defs = AardvarkKitProcessor::channelDefs();
        for (size_t i = 0; i < defs.size(); ++i) { channels.push_back(std::make_unique<ChannelStrip>(p, int(i), GROUP_TINT[defs[i].group])); addAndMakeVisible(*channels.back()); }
        for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) { groups.push_back(std::make_unique<GroupStrip>(ed, p, g)); addAndMakeVisible(*groups.back()); }
        addAndMakeVisible(master);
    }
    void paint(juce::Graphics& g) override {
        for (size_t b = 0; b < blocks.size(); ++b) drawModule(g, blocks[b].toFloat(), blockTints[b]);
        paintGlows(g, *this);
    }
    void resized() override {
        blocks.clear(); blockTints.clear();
        auto r = getLocalBounds().reduced(GAP, 6); const auto& defs = AardvarkKitProcessor::channelDefs();
        for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) {
            int n = 0; for (auto& d : defs) if (d.group == g) ++n;
            auto block = r.removeFromLeft(n * CH_W + GROUP_W + 16); r.removeFromLeft(GAP);
            blocks.push_back(block); blockTints.push_back(GROUP_TINT[g]);
            auto in = block.reduced(8, 10);
            for (size_t i = 0; i < defs.size(); ++i) if (defs[i].group == g) channels[i]->setBounds(in.removeFromLeft(CH_W));
            groups[size_t(g)]->setBounds(in.removeFromRight(GROUP_W));
        }
        auto m = r.removeFromLeft(MASTER_W); blocks.push_back(m); blockTints.push_back(Colours::cyan);
        master.setBounds(m.reduced(8, 10));
    }
    void refresh(float dt) { for (auto& c : channels) c->refresh(dt); for (auto& g : groups) g->refresh(dt); master.refresh(); }
};

// ---- the SAMPLES page: a row per channel ---------------------------------------------------------------------------
struct AardvarkKitEditor::SamplesPage : juce::Component {
    struct Row {
        int ch = 0; juce::String label; Button load{"LOAD...", Colours::cyan}, add{"ADD...", Colours::cyan}, clear{"CLEAR", Colours::warn};
        std::unique_ptr<Choice> mode; std::unique_ptr<NumberBox> level; juce::String file; juce::Rectangle<int> band, nameArea, fileArea;
    };
    AardvarkKitEditor& ed; AardvarkKitProcessor& proc; std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<juce::FileChooser> chooser; juce::File lastFolder;
    juce::Rectangle<int> panel, help;

    SamplesPage(AardvarkKitEditor& e, AardvarkKitProcessor& p) : ed(e), proc(p) {
        const auto& defs = AardvarkKitProcessor::channelDefs();
        for (size_t i = 0; i < defs.size(); ++i) {
            auto r = std::make_unique<Row>(); r->ch = int(i); r->label = defs[i].label; const juce::String id = juce::String("ch_") + defs[i].id;
            const auto t = GROUP_TINT[defs[i].group];
            r->mode = std::make_unique<Choice>(P(p, id + "_smpmode"), juce::StringArray{"OFF", "LAYER", "REPLACE"}, t, true);
            r->mode->segmentHeight = 28; r->mode->fontSize = 15.f;
            r->level = std::make_unique<NumberBox>(P(p, id + "_smpgain"), r->label + " sample level", Format::signedDb, "dB", t);
            const int ch = int(i);
            r->load.onClick = [this, ch] { choose(ch, false); };
            r->add.onClick = [this, ch] { choose(ch, true); };
            r->clear.onClick = [this, ch] { proc.clearSample(ch); };
            r->load.fontSize = r->add.fontSize = r->clear.fontSize = 15.f;
            for (juce::Component* x : std::initializer_list<juce::Component*>{&r->load, &r->add, &r->clear, r->mode.get(), r->level.get()}) addAndMakeVisible(x);
            rows.push_back(std::move(r));
        }
        lastFolder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        refresh();
    }
    // (0.9) pick one or several files (Ctrl / Shift-click); add: to those already loaded
    void choose(int ch, bool add) {
        const juce::String drum = AardvarkKitProcessor::channelDefs()[size_t(ch)].label;
        chooser = std::make_unique<juce::FileChooser>((add ? "Add samples to " : "Load samples for ") + drum + " (Ctrl / Shift-click for several)", lastFolder, "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                             [this, ch, add, drum](const juce::FileChooser& fc) {
            auto files = fc.getResults(); if (files.isEmpty()) return;
            lastFolder = files[0].getParentDirectory(); juce::StringArray problems;
            const bool ok = proc.loadSamples(ch, files, add, &problems);
            if (!ok) ed.setTicker("CAN'T LOAD", problems.joinIntoString(",  "), Colours::warn);
            else if (!problems.isEmpty()) ed.setTicker("SOME NOT LOADED", problems.joinIntoString(",  "), Colours::warn);
            else ed.setTicker("LOADED", proc.sampleSummary(ch) + " on " + drum, Colours::selected);
        });
    }
    void refresh() {
        for (auto& r : rows) {
            juce::String p = proc.samplePath(r->ch), f = p.isEmpty() ? juce::String("(none)") : proc.sampleSummary(r->ch);
            if (f != r->file) { r->file = f; r->clear.setEnabled(p.isNotEmpty()); repaint(); }
        }
    }
    void paint(juce::Graphics& g) override {
        drawModule(g, panel.toFloat(), Colours::cyan);
        g.setColour(Colours::dim); g.setFont(text(17.f, 0));
        g.drawFittedText("Load WAV, AIFF or FLAC files onto a drum or cymbal - several at once if you like: they're sorted by loudness into strengths "
                         "(velocity picks one, as for the model) and alternatives that take turns. LAYER plays them with the modelled drum, REPLACE instead of it. "
                         "On kick, snare and toms FEEL and the two hands apply to them too. Stereo files are made mono - pan them in the mixer.", help, juce::Justification::topLeft, 3);
        const auto& defs = AardvarkKitProcessor::channelDefs();
        // (0.9.1) a band behind each instrument: blue-grey, see-through, in four steps - a tall light one, then three darker
        static const juce::Colour bandTint(0xff8aa4c4);
        static const float stepH[] = {0.44f, 0.18f, 0.19f, 0.19f}, stepA[] = {0.11f, 0.085f, 0.06f, 0.035f};
        for (auto& r : rows) {
            auto b = r->band.toFloat(); juce::Path clip; clip.addRoundedRectangle(b, 5.f);
            juce::Graphics::ScopedSaveState ss(g); g.reduceClipRegion(clip);
            float y = b.getY();
            for (int k = 0; k < 4; ++k) { const float h = b.getHeight() * stepH[k]; g.setColour(bandTint.withAlpha(stepA[k])); g.fillRect(b.getX(), y, b.getWidth(), h + (k < 3 ? 0.5f : 0.f)); y += h; }
        }
        for (auto& r : rows) {
            drawGlowText(g, r->label.toUpperCase(), r->nameArea.toFloat(), juce::Justification::centredLeft, text(19.f, 2), GROUP_TINT[defs[size_t(r->ch)].group], 0.4f);
            drawGlowText(g, r->file, r->fileArea.toFloat(), juce::Justification::centredLeft, text(18.f, 0), r->file == "(none)" ? Colours::dim : Colours::selected, 0.3f);
        }
        paintGlows(g, *this);
    }
    void resized() override {
        panel = getLocalBounds().reduced(GAP, 6);
        auto r = panel.reduced(24, 14);
        help = r.removeFromTop(48); r.removeFromTop(6);
        const int rowH = std::min(42, r.getHeight() / int(rows.size()));
        for (auto& row : rows) {
            auto full = r.removeFromTop(rowH);
            row->band = full.expanded(10, 0).reduced(0, 2);
            auto x = full.reduced(0, 5); x.removeFromLeft(8);
            row->nameArea = x.removeFromLeft(132);
            row->fileArea = x.removeFromLeft(500).withTrimmedRight(16);
            x = x.withSizeKeepingCentre(x.getWidth(), 30);
            row->load.setBounds(x.removeFromLeft(100)); x.removeFromLeft(8);
            row->add.setBounds(x.removeFromLeft(84)); x.removeFromLeft(8);
            row->clear.setBounds(x.removeFromLeft(90)); x.removeFromLeft(24);
            row->mode->setBounds(x.removeFromLeft(300)); x.removeFromLeft(20);
            row->level->setBounds(x.removeFromLeft(130));
        }
    }
};

// ---- the kit preset: its name (click: the presets in the folder), < >, SAVE, LOAD ---------------------------------
struct AardvarkKitEditor::PresetBar : juce::Component {
    AardvarkKitEditor& ed; AardvarkKitProcessor& proc;
    Button prev{"<", Colours::selected}, next{">", Colours::selected}, save{"SAVE", Colours::cyan}, load{"LOAD", Colours::cyan};
    juce::Rectangle<int> nameArea; std::unique_ptr<juce::FileChooser> chooser;

    PresetBar(AardvarkKitEditor& e, AardvarkKitProcessor& p) : ed(e), proc(p) {
        for (auto* b : {&prev, &next, &save, &load}) { b->fontSize = 17.f; addAndMakeVisible(b); }
        prev.onClick = [this] { step(-1); }; next.onClick = [this] { step(1); };
        save.onClick = [this] { saveAs(); }; load.onClick = [this] { loadFromFile(); };
    }
    static juce::Array<juce::File> presets() {
        auto all = AardvarkKitProcessor::presetFolder().findChildFiles(juce::File::findFiles, false, "*.aardkit");
        std::sort(all.begin(), all.end(), [](const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });
        return all;
    }
    void open(const juce::File& f) {
        juce::StringArray missing;
        if (!proc.loadKitPreset(f, &missing)) { ed.setTicker("CAN'T LOAD", f.getFileName() + " isn't an Aardvark Kit preset", Colours::warn); return; }
        if (missing.isEmpty()) ed.setTicker("LOADED", f.getFileNameWithoutExtension(), Colours::selected);
        else ed.setTicker("SAMPLES NOT FOUND", missing.joinIntoString(",  ") + "  (moved or renamed? load them again on the SAMPLES page)", Colours::warn);
        repaint();
    }
    void step(int dir) {
        auto all = presets(); if (all.isEmpty()) { ed.setTicker("NO PRESETS YET", "SAVE one first: it goes in Documents\\Aardvark Kit\\Presets", Colours::selected); return; }
        int at = -1; for (int i = 0; i < all.size(); ++i) if (all[i].getFileNameWithoutExtension() == proc.presetName) at = i;
        at = at < 0 ? (dir > 0 ? 0 : all.size() - 1) : (at + dir + all.size()) % all.size();
        open(all[at]);
    }
    void saveAs() {
        auto start = AardvarkKitProcessor::presetFolder().getChildFile((proc.presetName.isEmpty() ? juce::String("My kit") : proc.presetName) + ".aardkit");
        chooser = std::make_unique<juce::FileChooser>("Save the kit as a preset", start, "*.aardkit");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                             [this](const juce::FileChooser& fc) {
            auto f = fc.getResult(); if (f == juce::File()) return;
            f = f.withFileExtension(".aardkit");
            if (proc.saveKitPreset(f)) { ed.setTicker("SAVED", f.getFileNameWithoutExtension() + "  (every setting, the samples' locations and the group strips)", Colours::selected); repaint(); }
            else ed.setTicker("CAN'T SAVE", f.getFullPathName(), Colours::warn);
        });
    }
    void loadFromFile() {
        chooser = std::make_unique<juce::FileChooser>("Load a kit preset", AardvarkKitProcessor::presetFolder(), "*.aardkit");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
            auto f = fc.getResult(); if (f != juce::File()) open(f);
        });
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!nameArea.contains(e.getPosition())) return;
        auto all = presets(); juce::PopupMenu m;
        if (all.isEmpty()) m.addItem(-1, "No presets yet - SAVE one first", false);
        for (int i = 0; i < all.size(); ++i) m.addItem(i + 1, all[i].getFileNameWithoutExtension(), true, all[i].getFileNameWithoutExtension() == proc.presetName);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [this, all](int r) { if (r > 0 && r <= all.size()) open(all[r - 1]); });
    }
    void paint(juce::Graphics& g) override {
        auto r = nameArea.toFloat();
        g.setColour(juce::Colour(0xcc04101e)); g.fillPath(chamfered(r, 6.f));
        g.setColour(Colours::selected.withAlpha(0.6f)); g.strokePath(chamfered(r.reduced(0.5f), 6.f), juce::PathStrokeType(1.f));
        const bool none = proc.presetName.isEmpty();
        drawGlowText(g, none ? juce::String("NO PRESET") : proc.presetName, r.reduced(12.f, 0), juce::Justification::centred, text(19.f, 2), none ? Colours::dim : Colours::selected, 0.5f);
    }
    void resized() override {
        auto r = getLocalBounds();
        load.setBounds(r.removeFromRight(86)); r.removeFromRight(6); save.setBounds(r.removeFromRight(86)); r.removeFromRight(14);
        prev.setBounds(r.removeFromLeft(36)); next.setBounds(r.removeFromRight(36));
        nameArea = r.reduced(6, 0);
    }
};

// ---- a group's Easy Strip, in its own window ----------------------------------------------------------------------
struct AardvarkKitEditor::StripWindow : juce::DocumentWindow {
    StripWindow(const juce::String& title, juce::AudioProcessorEditor* e)
        : DocumentWindow(title, Colours::background, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton) {
        setUsingNativeTitleBar(true); setContentOwned(e, true); setResizable(e->isResizable(), false);
        centreWithSize(getWidth(), getHeight()); setVisible(true);
    }
    void closeButtonPressed() override { setVisible(false); }
};

// ---- the window ----------------------------------------------------------------------------------------------------
AardvarkKitEditor::AardvarkKitEditor(AardvarkKitProcessor& p) : AudioProcessorEditor(p), proc(p) {
    presetBar = std::make_unique<PresetBar>(*this, p); addAndMakeVisible(*presetBar);
    mixer = std::make_unique<MixerPage>(*this, p);
    samples = std::make_unique<SamplesPage>(*this, p);
    addAndMakeVisible(*mixer); addChildComponent(*samples);
    for (auto* b : {&mixerButton, &samplesButton}) { b->fontSize = 17.f; b->setClickingTogglesState(false); addAndMakeVisible(b); }
    mixerButton.onClick = [this] { showPage(0); };
    samplesButton.onClick = [this] { showPage(1); };
    entry.setJustification(juce::Justification::centred); entry.setFont(text(19.0f, 1));
    entry.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff04101e)); entry.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    entry.setColour(juce::TextEditor::outlineColourId, Colours::selected); entry.setColour(juce::TextEditor::focusedOutlineColourId, Colours::selected);
    entry.setColour(juce::TextEditor::highlightColourId, Colours::selected.withAlpha(0.4f));
    entry.onReturnKey = [this] { const auto t = entry.getText(); entry.setVisible(false); if (onEntry) onEntry(t); onEntry = nullptr; valueShown(); };
    entry.onEscapeKey = [this] { entry.setVisible(false); onEntry = nullptr; valueShown(); };
    entry.onFocusLost = [this] { if (entry.isVisible()) entry.onReturnKey(); };
    addChildComponent(entry);
    proc.onSamplesChanged = [sp = juce::Component::SafePointer<AardvarkKitEditor>(this)] { juce::MessageManager::callAsync([sp] { if (sp) { sp->samples->refresh(); sp->presetBar->repaint(); } }); };
    showPage(0); valueShown();
    setResizable(true, true); setResizeLimits(W / 2, H / 2, W * 2, H * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(W) / H);
    setSize(W, H);
    startTimerHz(30);
}

AardvarkKitEditor::~AardvarkKitEditor() { stopTimer(); proc.onSamplesChanged = nullptr; for (auto& w : stripWindows) w.reset(); }

void AardvarkKitEditor::showPage(int pg) {
    page = pg; mixer->setVisible(pg == 0); samples->setVisible(pg == 1);
    mixerButton.setToggleState(pg == 0, juce::dontSendNotification); samplesButton.setToggleState(pg == 1, juce::dontSendNotification);
    if (pg == 1) samples->refresh();
}

void AardvarkKitEditor::paint(juce::Graphics& g) {
    const auto all = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0d2338), all.getCentreX(), all.getHeight() * 0.08f, juce::Colour(0xff02050a), all.getCentreX(), all.getHeight() * 1.1f, true));
    g.fillAll();
    // (the faint projection grid)
    g.setColour(Colours::cyan.withAlpha(0.025f));
    for (float x = 0; x < all.getWidth(); x += 24.f) g.fillRect(x, 0.f, 1.f, all.getHeight());
    for (float y = 0; y < all.getHeight(); y += 24.f) g.fillRect(0.f, y, all.getWidth(), 1.f);

    juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::scale(getWidth() / float(W)));
    // the header: the name, its version
    auto h = header.toFloat();
    drawGlowText(g, "AARDVARK KIT", h.withTrimmedLeft(24.f), juce::Justification::centredLeft, display(26.f), Colours::cyan, 0.8f);
    drawGlowText(g, juce::String("MODELLED DRUMS  ") + JucePlugin_VersionString, h.withTrimmedLeft(290.f), juce::Justification::centredLeft, text(17.f, 1), Colours::dim, 0.3f);
    // the ticker
    const auto t = ticker.toFloat();
    g.setColour(juce::Colour(0xbf040c16)); g.fillPath(chamfered(t, 7.f));
    g.setColour(Colours::cyan.withAlpha(0.45f)); g.strokePath(chamfered(t.reduced(0.5f), 7.f), juce::PathStrokeType(1.f));
    float x = t.getX() + 18.f;
    if (tickerTitle.isNotEmpty()) {
        const auto f = text(20.f, 2);
        drawGlowText(g, tickerTitle, {x, t.getY(), 2000.f, t.getHeight()}, juce::Justification::centredLeft, f, tickerColour, 0.6f);
        x += widthOf(f, tickerTitle) + 14.f;
    }
    g.reduceClipRegion(t.toNearestInt().reduced(10, 2));
    drawGlowText(g, tickerText, {x, t.getY(), t.getRight() - x - 12.f, t.getHeight()}, juce::Justification::centredLeft, text(19.f, 0), juce::Colour(0xff9fe9ff), 0.4f);
}

void AardvarkKitEditor::resized() {
    // everything is laid out at 100% (W x H) and scaled to the window's size
    const float s = getWidth() / float(W);
    auto r = juce::Rectangle<int>(0, 0, W, H);
    header = r.removeFromTop(54);
    ticker = r.removeFromBottom(46).reduced(GAP, 6);
    {
        auto b = header.reduced(GAP, 10); samplesButton.setBounds(b.removeFromRight(130)); b.removeFromRight(8); mixerButton.setBounds(b.removeFromRight(130));
    }
    presetBar->setBounds(header.withTrimmedLeft(470).withTrimmedRight(310).reduced(0, 10));
    for (juce::Component* c : std::initializer_list<juce::Component*>{&mixerButton, &samplesButton, presetBar.get()}) c->setTransform(juce::AffineTransform::scale(s));
    mixer->setBounds(r); mixer->setTransform(juce::AffineTransform::scale(s));
    samples->setBounds(r); samples->setTransform(juce::AffineTransform::scale(s));
    entry.setTransform(juce::AffineTransform::scale(s));
}

void AardvarkKitEditor::setTicker(const juce::String& title, const juce::String& t, juce::Colour c) {
    tickerTitle = title; tickerText = t; tickerColour = c;
    repaint(ticker.toFloat().transformedBy(juce::AffineTransform::scale(getWidth() / float(W))).getSmallestIntegerContainer());
}

void AardvarkKitEditor::showValue(const juce::String& title, const juce::String& v) { showingValue = true; setTicker(title.toUpperCase(), v, Colours::value); }
void AardvarkKitEditor::valueShown() { showingValue = false; setTicker("AARDVARK KIT", HELP); }

void AardvarkKitEditor::typeValue(juce::Component& owner, juce::Rectangle<int> area, const juce::String& current, std::function<void(const juce::String&)> onEntered) {
    // (the typing box lives at 100% like the pages; place it over the control)
    const auto onScreen = getLocalArea(&owner, area); const float s = getWidth() / float(W);
    const auto at = onScreen.toFloat().transformedBy(juce::AffineTransform::scale(1.f / s)).toNearestInt();
    const int w = juce::jmax(90, at.getWidth() + 24);
    entry.setBounds(at.getCentreX() - w / 2, at.getCentreY() - 15, w, 30);
    entry.setText(current, false); entry.setVisible(true); entry.toFront(true);
    if (entry.isShowing()) entry.grabKeyboardFocus();
    entry.selectAll(); onEntry = std::move(onEntered);
    setTicker("TYPE A VALUE", "and press Enter (Esc cancels). Units are optional.", Colours::selected);
}

void AardvarkKitEditor::openStrip(int g) {
    // (0.6.3: closing a strip's window only hides it - STRIP shows the same window again; they go when this window does)
    auto& w = stripWindows[size_t(g)];
    if (w) { w->setVisible(true); w->setMinimised(false); w->toFront(true); return; }
    auto& strip = proc.getStrip(g);
    if (auto* existing = strip.getActiveEditor()) {   // (a window of it still about, somehow: bring that one up)
        if (auto* top = existing->getTopLevelComponent()) { top->setVisible(true); top->toFront(true); }
        return;
    }
    auto* e = strip.createEditorAndMakeActive(); if (!e) return;
    w = std::make_unique<StripWindow>(juce::String("Aardvark Kit - ") + AardvarkKitProcessor::groupLabel(g) + " strip", e);
}

void AardvarkKitEditor::timerCallback() {
    const float dt = 1.f / 30.f;
    if (page == 0) mixer->refresh(dt);
    if (++ticks % 15 == 0) {
        for (auto& c : mixer->channels) c->refreshSample();
        // (a module just switched on in a strip that isn't in: put it in. Only at that moment - ON stays yours to
        //  switch off again while modules are on: 0.6.3)
        for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) {
            auto& st = proc.getStrip(g); int count = 0;
            for (int m = 0; m < EasyStripAudioProcessor::numModules; ++m) count += st.isModuleOn(m) ? 1 : 0;
            const bool moreOn = modulesOn[size_t(g)] >= 0 && count > modulesOn[size_t(g)];
            modulesOn[size_t(g)] = count;
            auto* p = proc.params.getParameter(juce::String("grp_") + AardvarkKitProcessor::groupId(g) + "_strip");
            if (moreOn && p && p->getValue() < 0.5f) { p->beginChangeGesture(); p->setValueNotifyingHost(1.f); p->endChangeGesture(); }
        }
    }
}
