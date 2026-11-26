#include "PluginProcessor.h"
#include "KitData.h"
#include "PluginEditor.h"
#include <sstream>

namespace {
// listening balance (peak dB of a full stroke at 0 dB) and pan (-1 left .. +1 right, drummer's view)
const std::vector<AardvarkKitProcessor::ChannelDef> CHANNELS = {
    {"kick", "Kick", AardvarkKitProcessor::GKick, -4, 0},
    {"snare", "Snare", AardvarkKitProcessor::GSnare, -4, 0.05f},
    {"sidestick", "Side stick", AardvarkKitProcessor::GSnare, -6, 0.05f},
    {"tom10", "Tom 10", AardvarkKitProcessor::GToms, -6, -0.15f},
    {"tom12", "Tom 12", AardvarkKitProcessor::GToms, -6, 0.1f},
    {"tom14", "Tom 14", AardvarkKitProcessor::GToms, -6, 0.45f},
    {"hats", "Hi-hats", AardvarkKitProcessor::GCymbals, -15, -0.5f},
    {"ride", "Ride", AardvarkKitProcessor::GCymbals, -14, 0.55f},
    {"crash17", "Crash 17", AardvarkKitProcessor::GCymbals, -9, -0.6f},
    {"crash18", "Crash 18", AardvarkKitProcessor::GCymbals, -9, 0.4f},
    {"crash19", "Crash 19", AardvarkKitProcessor::GCymbals, -9, -0.35f},
    {"crash20", "Crash 20", AardvarkKitProcessor::GCymbals, -9, 0.6f},
    {"china", "China", AardvarkKitProcessor::GCymbals, -9, 0.75f}};
// (0.8) PLAYING per group: where the stick lands (spread, dB at full weight, at FEEL 100 %), and the second hand's /
// foot's consistent difference (the leading one is as measured): a touch softer, darker, a softer tick. Strokes on a
// group less than 0.25 s apart alternate hands (toms as one: a fill across them alternates too).
struct Playing { float posDb, otherLevel, otherTilt, otherTick; };
const Playing PLAYING[] = {
    {0.5f, -0.7f, -0.15f, -1.0f},  // kick: the double pedal's second beater
    {1.0f, -0.4f, -0.10f, -0.4f},  // snare (and side stick)    (first try -0.8 / -0.2 / -1.5 dB: ~2 dB weaker at the
    {1.5f, -0.4f, -0.10f, -0.4f},  // toms (wider: FEEL 150 %)   peak - an accent pattern, not two hands)
    {0, 0, 0, 0}, {0, 0, 0, 0}};

// which engine instrument plays through which channel
struct Route { const char* engine; const char* channel; };
const Route DRUM_ROUTES[] = {{"kick", "kick"}, {"kick_felt", "kick"}, {"snare", "snare"}, {"sidestick", "sidestick"},
                             {"tom10", "tom10"}, {"tom12", "tom12"}, {"tom14", "tom14"}};
const char* GROUP_IDS[] = {"kick", "snare", "toms", "cymbals", "overheads"};
const char* GROUP_LABELS[] = {"Kick", "Snare", "Toms", "Cymbals", "Overheads"};

int channelIndex(const std::string& id) { for (size_t i = 0; i < CHANNELS.size(); ++i) if (id == CHANNELS[i].id) return int(i); return -1; }

juce::String panText(float v, int) { int p = juce::roundToInt(v); return p == 0 ? juce::String("C") : (p < 0 ? "L" + juce::String(-p) : "R" + juce::String(p)); }
float panValue(const juce::String& t) {
    auto s = t.trim().toUpperCase(); if (s.isEmpty() || s == "C") return 0.f;
    if (s[0] == 'L') return -s.substring(1).getFloatValue(); if (s[0] == 'R') return s.substring(1).getFloatValue(); return s.getFloatValue();
}

juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto dB = juce::AudioParameterFloatAttributes().withLabel("dB");
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.f, 6.f, 0.1f), -6.f, dB));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"stick", 1}, "Ride stick", juce::NormalisableRange<float>(0.f, 6.f, 0.1f), 6.f, dB));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"vary", 1}, "Stroke variation", true));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"sticktype", 7}, "Ride stick tip", juce::StringArray{"Wood", "Nylon"}, 0));
    for (int g = 0; g < AardvarkKitProcessor::NUM_GROUPS; ++g) {
        juce::String id = juce::String("grp_") + GROUP_IDS[g], name = juce::String(GROUP_LABELS[g]) + " group";
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_vol", 2}, name + " volume", juce::NormalisableRange<float>(-60.f, 12.f, 0.1f, 2.5f), 0.f, dB));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id + "_mute", 2}, name + " mute", false));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id + "_strip", 5}, name + " strip", false));
        if (g == AardvarkKitProcessor::GKick || g == AardvarkKitProcessor::GSnare || g == AardvarkKitProcessor::GToms)   // (0.8: how human it plays)
            l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_feel", 8}, name + " feel",
                                                              juce::NormalisableRange<float>(0.f, g == AardvarkKitProcessor::GToms ? 500.f : 300.f, 1.f),   // (toms to 500 %: user, 26 Nov)
                                                              g == AardvarkKitProcessor::GToms ? 150.f : 100.f, juce::AudioParameterFloatAttributes().withLabel("%")));
        if (g == AardvarkKitProcessor::GOverheads) {
            l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id + "_solo", 3}, name + " solo", false));
            l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_width", 3}, name + " width", juce::NormalisableRange<float>(0.f, 150.f, 1.f), 100.f, juce::AudioParameterFloatAttributes().withLabel("%")));
        }
    }
    for (auto& c : CHANNELS) {
        juce::String id = juce::String("ch_") + c.id, name = c.label;
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_vol", 2}, name + " volume", juce::NormalisableRange<float>(-60.f, 12.f, 0.1f, 2.5f), 0.f, dB));
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_pan", 2}, name + " pan", juce::NormalisableRange<float>(-100.f, 100.f, 1.f), std::round(c.pan * 100.f),
                                                          juce::AudioParameterFloatAttributes().withStringFromValueFunction(panText).withValueFromStringFunction(panValue)));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id + "_mute", 2}, name + " mute", false));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id + "_solo", 2}, name + " solo", false));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{id + "_smpmode", 4}, name + " sample", juce::StringArray{"Off", "Layer", "Replace"}, 0));
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id + "_smpgain", 4}, name + " sample level", juce::NormalisableRange<float>(-30.f, 12.f, 0.1f), 0.f, dB));
    }
    return l;
}
float dbGain(float db) { return db <= -59.9f ? 0.f : std::pow(10.f, db / 20.f); }
}

const std::vector<AardvarkKitProcessor::ChannelDef>& AardvarkKitProcessor::channelDefs() { return CHANNELS; }
const char* AardvarkKitProcessor::groupId(int g) { return GROUP_IDS[g]; }
const char* AardvarkKitProcessor::groupLabel(int g) { return GROUP_LABELS[g]; }

AardvarkKitProcessor::AardvarkKitProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "AardvarkKit", makeLayout()) {
    pVolume = params.getRawParameterValue("volume"); pStick = params.getRawParameterValue("stick"); pVary = params.getRawParameterValue("vary");
    pStickType = params.getRawParameterValue("sticktype");
    channels.resize(CHANNELS.size());
    for (size_t i = 0; i < CHANNELS.size(); ++i) {
        juce::String id = juce::String("ch_") + CHANNELS[i].id; Channel& c = channels[i];
        c.vol = params.getRawParameterValue(id + "_vol"); c.pan = params.getRawParameterValue(id + "_pan");
        c.mute = params.getRawParameterValue(id + "_mute"); c.solo = params.getRawParameterValue(id + "_solo"); c.group = CHANNELS[i].group;
    }
    for (int g = 0; g < NUM_GROUPS; ++g) {
        juce::String id = juce::String("grp_") + GROUP_IDS[g];
        groups[size_t(g)].vol = params.getRawParameterValue(id + "_vol"); groups[size_t(g)].mute = params.getRawParameterValue(id + "_mute");
        groups[size_t(g)].stripOn = params.getRawParameterValue(id + "_strip");
        groups[size_t(g)].feel = params.getRawParameterValue(id + "_feel");   // (nullptr: cymbals, overheads)
    }
    formats.registerBasicFormats();
    // the group strips (a sidechain isn't used inside the kit)
    for (int g = 0; g < NUM_GROUPS; ++g) {
        strips[size_t(g)] = std::make_unique<KitStrip>();
        auto& st = *strips[size_t(g)];
        if (auto* sc = st.getBus(true, 1)) sc->enable(false);
        TrackProperties tp; tp.name = juce::String("Kit ") + GROUP_LABELS[g]; st.updateTrackProperties(tp);
    }
    slots.resize(CHANNELS.size());
    for (size_t i = 0; i < CHANNELS.size(); ++i) {
        juce::String id = juce::String("ch_") + CHANNELS[i].id; SampleSlot& sl = slots[i];
        sl.mode = params.getRawParameterValue(id + "_smpmode"); sl.gainDb = params.getRawParameterValue(id + "_smpgain");
        sl.norm = std::pow(10.f, CHANNELS[i].levelDb / 20.f);    // (a full-velocity sample peaks where the model's full stroke does)
    }
    pOhSolo = params.getRawParameterValue("grp_overheads_solo"); pOhWidth = params.getRawParameterValue("grp_overheads_width");
    { std::istringstream in(std::string(KitData::kitdata_txt, size_t(KitData::kitdata_txtSize))); kit.load(in); }
    { std::istringstream in(std::string(KitData::cymdata_txt, size_t(KitData::cymdata_txtSize))); cymbals.load(in); }
    { std::istringstream in(std::string(KitData::ohdata_txt, size_t(KitData::ohdata_txtSize))); oh.load(in, KitData::ohir_bin, size_t(KitData::ohir_binSize)); }
    setLatencySamples(oh.latency());
    if (const char* m = std::getenv("KIT_OH_MUTE")) { std::string ms = m; oh.muteConv = ms.find("conv") != std::string::npos; oh.muteNoise = ms.find("noise") != std::string::npos; }   // (the checker)
    int maxRings = 0; for (auto& kv : kit.drums) for (auto& l : kv.second.layers) maxRings = std::max(maxRings, int(l.f.size()));
    // each instrument scaled so a full stroke peaks at its channel's listening level (as kit.py)
    std::vector<float> tmp(static_cast<size_t>(kit::SR), 0.f);
    for (auto& r : DRUM_ROUTES) {
        auto it = kit.drums.find(r.engine); int ch = channelIndex(r.channel); if (it == kit.drums.end() || ch < 0) continue;
        DrumSlot& s = drums[r.engine]; s.drum = &it->second; s.ch = ch; s.name = r.engine;
        { auto o = oh.drums.find(r.engine); if (o != oh.drums.end()) s.oh = o->second.get(); }
        for (auto& v : s.v) v.reserve(maxRings);
        scratch.reserve(maxRings); x0.assign(1024, 0.f);
        float g = 1; const kit::Layer* L = kit.pick(*s.drum, 1.f, g); kit::DrumVoice probe; probe.reserve(maxRings);
        std::fill(tmp.begin(), tmp.end(), 0.f); probe.start(*L, g, kit::Human{}, rng); probe.render(tmp.data(), int(0.6 * kit::SR));
        float pk = 1e-9f; for (float x : tmp) pk = std::max(pk, std::fabs(x));
        s.gain = std::pow(10.f, CHANNELS[size_t(ch)].levelDb / 20.f) / pk;
    }
    for (size_t ch = 0; ch < CHANNELS.size(); ++ch) {
        auto it = cymbals.all.find(CHANNELS[ch].id); if (it == cymbals.all.end()) continue;
        CymSlot& s = cyms[CHANNELS[ch].id]; s.cym = &it->second; s.ch = int(ch);
        const kit::CymFit* F = s.cym->fits.empty() ? nullptr : &s.cym->fits[0]; if (!F) continue;
        std::fill(tmp.begin(), tmp.end(), 0.f); s.cym->hit(F, 0.9f); s.cym->render(tmp.data(), int(0.3 * kit::SR));
        float pk = 1e-9f; for (int i = 0; i < int(0.3 * kit::SR); ++i) pk = std::max(pk, std::fabs(tmp[size_t(i)]));
        s.gain = std::pow(10.f, CHANNELS[ch].levelDb / 20.f) / pk;
        s.cym->strokes.clear(); for (auto& o : s.cym->osc) o.amp = 0; std::fill(s.cym->washAmp.begin(), s.cym->washAmp.end(), 0.f);
    }
    updateTargets();
    for (auto& c : channels) { c.gl = c.tl; c.gr = c.tr; }
    for (auto& g : groups) g.g = g.t;
    masterG = dbGain(pVolume->load());
}

void AardvarkKitProcessor::prepareToPlay(double sampleRate, int maxBlock) {
    hostRate = sampleRate; fracCarry = 0; interpL.reset(); interpR.reset(); preparedBlock = std::max(1, maxBlock);
    size_t m = size_t(std::ceil(maxBlock * kit::SR / sampleRate)) + 64;
    mono.assign(m, 0.f); outL.assign(m, 0.f); outR.assign(m, 0.f); ohNoise.assign(m, 0.f);
    for (auto& g : groups) { g.L.assign(m, 0.f); g.R.assign(m, 0.f); g.dL.assign(size_t(oh.latency()), 0.f); g.dR.assign(size_t(oh.latency()), 0.f); g.dPos = 0; }
    ohL.assign(m, 0.f); ohR.assign(m, 0.f);
    // the strips run on the group buses at the engine's rate
    stripRate = kit::SR; stripBlock = int(m);
    for (auto& st : strips) { st->setPlayConfigDetails(2, 2, kit::SR, int(m)); st->prepareToPlay(kit::SR, int(m)); }
    for (auto& g : groups) { g.cL.assign(8192, 0.f); g.cR.assign(8192, 0.f); g.cPos = 0; }
    reportedLatency = -1; alignStrips(0);
}

// General MIDI drum notes (remapping comes later)
void AardvarkKitProcessor::noteOn(int note, float v) {
    const bool vary = pVary->load() > 0.5f;
    auto drum = [&](const char* name) {
        auto it = drums.find(name); if (it == drums.end()) return;
        DrumSlot& s = it->second; const int mode = sampleMode(s.ch);
        const int grp = CHANNELS[size_t(s.ch)].group; const Playing& pl = PLAYING[grp];
        StrokeFeel sf; if (vary) sf = nextStroke(grp);          // (0.8: FEEL and the hands - see PLAYING)
        if (mode != SmpOff) {
            // a sample stroke: its level varies with FEEL (0.5 dB spread at 100 %, within 2 spreads), the second hand softer
            float extra = 0;
            if (vary) { std::normal_distribution<float> nd(0.f, 1.f); extra = 0.5f * std::clamp(nd(rng), -2.f, 2.f) * sf.feel + (sf.hand ? pl.otherLevel * std::min(sf.feel, 1.5f) : 0.f); }
            playSample(s.ch, v, false, extra);
        }
        if (mode == SmpReplace) return;                        // (the sample instead of the model: its overheads too)
        float g = 1; const kit::Layer* L = kit.pick(*s.drum, v, g);
        kit::Human h;
        if (vary) {
            h = kit::drawHuman(*L, rng, sf.feel, pl.posDb);
            if (sf.hand == 1) {
                const float k = std::min(sf.feel, 1.5f);
                h.level += pl.otherLevel * k; h.tilt += pl.otherTilt * k; h.tick += pl.otherTick * k;
            }
        }
        // a free voice, or the oldest
        int k = -1; for (int i = 0; i < VOICES; ++i) if (!s.v[size_t(i)].active) { k = i; break; }
        if (k < 0) { k = s.next; s.next = (s.next + 1) % VOICES; }
        s.v[size_t(k)].start(*L, g, h, rng);
        if (s.oh) {
            oh.hit(s.name, L->name, g);                         // (the overheads' noise layer for this strength)
            // (this stroke's start, ahead: its overheads begin at its onset, as in the Python model - see OhDrum)
            scratch = s.v[size_t(k)]; const int pre = std::min(s.oh->pre, int(x0.size()));
            std::fill(x0.begin(), x0.begin() + pre, 0.f); scratch.render(x0.data(), pre);
            s.oh->anticipate(x0.data(), engineTime + curPos);
        }
    };
    auto cym = [&](const char* name, const char* fit, bool open = false, bool chokes = false, bool stick = false, bool tipped = false) {
        auto it = cyms.find(name); if (it == cyms.end()) return;
        const int mode = sampleMode(it->second.ch);
        if (mode != SmpOff) playSample(it->second.ch, v, std::string(name) == "hats");   // (one hi-hat: a new hat sample cuts the last)
        if (mode == SmpReplace) return;
        if (const kit::CymFit* F = it->second.cym->fit(fit))
            it->second.cym->hit(F, v, stick ? pStick->load() : 0.f, open, chokes, 0.f, tipped && pStickType->load() > 0.5f);   // (the bow's tip: wood or nylon)
    };
    switch (note) {
        case 36: drum("kick"); break;                 // Bass Drum 1: the synthetic beater
        case 35: drum("kick_felt"); break;            // Acoustic Bass Drum: the felt beater
        case 38: case 40: drum("snare"); break;       // Snare (acoustic / electric)
        case 37: drum("sidestick"); break;            // Side Stick
        case 48: case 50: drum("tom10"); break;       // High / Hi-Mid Tom
        case 45: case 47: drum("tom12"); break;       // Low / Low-Mid Tom
        case 41: case 43: drum("tom14"); break;       // Low / High Floor Tom
        case 42: cym("hats", v >= 0.7f ? "HatEdge" : "HatTip", false, true); break;   // Closed Hi-Hat (harder = the stick's shoulder)
        case 44: cym("hats", "HatFoot", false, true); break;                          // Pedal Hi-Hat
        case 46: cym("hats", "HatOpen", true, false); break;                          // Open Hi-Hat
        case 51: cym("ride", "RideMTip", false, false, true, true); break;            // Ride Cymbal 1: the bow (WOOD / NYLON tip)
        case 53: cym("ride", "RideMBell", false, false, true); break;                 // Ride Bell (always the wood: played with the shoulder - user, 26 Nov)
        case 59: cym("ride", "RideMCrash"); break;                                    // Ride Cymbal 2: crashed
        case 49: cym("crash17", "CrashAC17"); break;  // Crash 1: A Custom 17"
        case 57: cym("crash18", "CrashAC18"); break;  // Crash 2: A Custom 18"
        case 55: cym("crash19", "CrashSK19"); break;  // (Splash): Sweet K 19"
        case 56: cym("crash20", "CrashSK20"); break;  // (Cowbell): Sweet K 20" - for now
        case 52: cym("china", "China20"); break;      // Chinese Cymbal
        default: break;
    }
}

// the mixer's settings now -> the gains each channel and group ramps to over this block
void AardvarkKitProcessor::updateTargets() {
    const bool ohSolo = pOhSolo->load() > 0.5f;
    bool anySolo = ohSolo; for (auto& c : channels) anySolo |= c.solo->load() > 0.5f;
    for (auto& c : channels) {
        bool on = c.mute->load() < 0.5f && (!anySolo || c.solo->load() > 0.5f);
        float g = on ? dbGain(c.vol->load()) : 0.f, p = juce::jlimit(-1.f, 1.f, c.pan->load() / 100.f);
        c.tl = g * std::sqrt(2.f) * std::cos((p + 1) * 0.78539816f); c.tr = g * std::sqrt(2.f) * std::sin((p + 1) * 0.78539816f);
    }
    for (auto& g : groups) g.t = g.mute->load() > 0.5f ? 0.f : dbGain(g.vol->load());
    if (anySolo && !ohSolo) groups[GOverheads].t = 0.f;        // (soloing a drum or cymbal silences the overheads too)
    ohWidth = pOhWidth->load() / 100.f;
}

// the strips' delays: each group waits for the slowest strip (only changes when a strip's delay does - the EQ's
// MASTER mode); the host is told the whole kit's delay
void AardvarkKitProcessor::alignStrips(int m) {
    int mx = 0; std::array<int, NUM_GROUPS> lat{};
    for (size_t g = 0; g < strips.size(); ++g) { lat[g] = groups[g].stripOn && groups[g].stripOn->load() > 0.5f ? strips[g]->getLatencySamples() : 0; mx = std::max(mx, lat[g]); }
    mx = std::min(mx, 8000);
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        GroupBus& g = groups[gi]; g.cDelay = std::min(mx - lat[gi], 8000); if (g.cL.empty()) continue;
        const int N = int(g.cL.size());
        for (int i = 0; i < m; ++i) {
            g.cL[size_t(g.cPos)] = g.L[size_t(i)]; g.cR[size_t(g.cPos)] = g.R[size_t(i)];
            int rp = g.cPos - g.cDelay; if (rp < 0) rp += N;
            g.L[size_t(i)] = g.cL[size_t(rp)]; g.R[size_t(i)] = g.cR[size_t(rp)];
            if (++g.cPos == N) g.cPos = 0;
        }
    }
    stripLatency = mx;
    const int total = juce::roundToInt((oh.latency() + mx) * (hostRate / kit::SR));
    if (total != reportedLatency) { reportedLatency = total; setLatencySamples(total); }
}

// a group bus through its delay line (everything waits for the overheads: see 0.3)
void AardvarkKitProcessor::delayBus(GroupBus& g, int m) {
    const int D = int(g.dL.size()); if (D == 0) return;
    int p = g.dPos;
    for (int i = 0; i < m; ++i) {
        float l = g.dL[size_t(p)], r = g.dR[size_t(p)]; g.dL[size_t(p)] = g.L[size_t(i)]; g.dR[size_t(p)] = g.R[size_t(i)];
        g.L[size_t(i)] = l; g.R[size_t(i)] = r; if (++p == D) p = 0;
    }
    g.dPos = p;
}

void AardvarkKitProcessor::mixInto(int ch, const float* src, int from, int n) {
    Channel& c = channels[size_t(ch)]; GroupBus& G = groups[size_t(c.group)];
    if (c.gl == 0 && c.gr == 0 && c.tl == 0 && c.tr == 0) return;
    const float inv = 1.f / float(std::max(1, blockLen));
    float* L = G.L.data() + from; float* R = G.R.data() + from; float pl = 0, pr = 0;
    for (int i = 0; i < n; ++i) {
        float u = float(from + i) * inv, gl = c.gl + (c.tl - c.gl) * u, gr = c.gr + (c.tr - c.gr) * u;
        const float a = src[i] * gl, b = src[i] * gr; L[i] += a; R[i] += b;
        pl = std::max(pl, std::fabs(a)); pr = std::max(pr, std::fabs(b));
    }
    if (ch < int(chLevel.size())) chLevel[size_t(ch)].feed(pl, pr);   // (the channel's meter: after its fader and pan)
}

void AardvarkKitProcessor::renderEngine(int from, int to) {
    const int n = to - from; if (n <= 0) return;
    if (samplesOn) renderSamples(from, to);
    for (auto& kv : drums) {
        DrumSlot& s = kv.second; bool any = false; for (auto& v : s.v) any |= v.active;
        std::fill(mono.begin(), mono.begin() + n, 0.f);
        if (any) for (auto& v : s.v) v.render(mono.data(), n);
        if (s.oh) {
            const float cg = oh.muteConv ? 0.f : s.gain;
            s.oh->conv.process(mono.data(), ohL.data() + from, ohR.data() + from, n, cg);   // (the close sound as the overheads hear it)
            s.oh->applyCorrections(engineTime + from, ohL.data() + from, ohR.data() + from, n, cg);
            for (int side = 0; side < 2; ++side) if (auto* c = s.oh->noise[side]) {
                if (c->strokes.empty() && std::all_of(c->washAmp.begin(), c->washAmp.end(), [](float a) { return a <= 0; })) { c->now += n; continue; }
                std::fill(ohNoise.begin(), ohNoise.begin() + n, 0.f); c->render(ohNoise.data(), n);
                float* dst = (side ? groups[GOverheads].R : groups[GOverheads].L).data() + from;
                for (int i = 0; i < n; ++i) dst[i] += ohNoise[size_t(i)] * s.gain;
            }
        }
        if (!any) continue;
        for (int i = 0; i < n; ++i) mono[size_t(i)] *= s.gain;
        mixInto(s.ch, mono.data(), from, n);
    }
    for (auto& kv : cyms) {
        CymSlot& s = kv.second; if (s.cym->strokes.empty() && std::all_of(s.cym->osc.begin(), s.cym->osc.end(), [](const kit::Cymbal::Osc& o) { return o.amp <= 0; })) { s.cym->now += n; continue; }
        std::fill(mono.begin(), mono.begin() + n, 0.f);
        s.cym->render(mono.data(), n);
        for (int i = 0; i < n; ++i) mono[size_t(i)] *= s.gain;
        mixInto(s.ch, mono.data(), from, n);
    }
}

void AardvarkKitProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const int n = buffer.getNumSamples();
    if (outL.empty() || preparedBlock <= 0 || buffer.getNumChannels() < 2) { buffer.clear(); return; }   // (not prepared yet)
    if (n <= preparedBlock) { processChunk(buffer, midi); return; }
    // a bigger block than the host said it would send: in pieces, each with its own notes
    for (int start = 0; start < n; start += preparedBlock) {
        const int len = std::min(preparedBlock, n - start);
        float* ch[2] = {buffer.getWritePointer(0) + start, buffer.getWritePointer(1) + start};
        juce::AudioBuffer<float> part(ch, 2, len); juce::MidiBuffer pm;
        for (const auto meta : midi) if (meta.samplePosition >= start && meta.samplePosition < start + len) pm.addEvent(meta.getMessage(), meta.samplePosition - start);
        processChunk(part, pm);
    }
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void AardvarkKitProcessor::processChunk(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;                       // (fading rings would otherwise crawl - see the speed test)
    const int n = buffer.getNumSamples(); buffer.clear();
    // the engine runs at 48 kHz (the recordings' rate); other host rates are converted after
    const double ratio = kit::SR / hostRate;
    double want = n * ratio + fracCarry; int m = int(std::floor(want)); fracCarry = want - m;
    m = std::min(m, int(outL.size()) - 8); blockLen = std::max(1, m);
    for (auto& g : groups) { std::fill(g.L.begin(), g.L.begin() + m, 0.f); std::fill(g.R.begin(), g.R.begin() + m, 0.f); }
    std::fill(ohL.begin(), ohL.begin() + m, 0.f); std::fill(ohR.begin(), ohR.begin() + m, 0.f);
    updateTargets();
    juce::SpinLock::ScopedTryLockType sampleGuard(sampleLock); samplesOn = sampleGuard.isLocked();   // (loading a sample right now: this block without them)
    int pos = 0;
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        int at = std::min(m, int(std::lround(meta.samplePosition * ratio)));
        if (at > pos) { renderEngine(pos, at); pos = at; }
        curPos = pos;
        if (msg.isNoteOn()) noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
    }
    renderEngine(pos, m);
    engineTime += m;
    for (auto& c : channels) { c.gl = c.tl; c.gr = c.tr; }
    // everything waits for the overheads' convolution; then the overheads bus gets it, and its width (mid / side)
    for (auto& g : groups) delayBus(g, m);
    {
        GroupBus& O = groups[GOverheads];
        for (int i = 0; i < m; ++i) {
            float l = O.L[size_t(i)] + ohL[size_t(i)], r = O.R[size_t(i)] + ohR[size_t(i)], mid = 0.5f * (l + r), side = 0.5f * (l - r) * ohWidth;
            O.L[size_t(i)] = mid + side; O.R[size_t(i)] = mid - side;
        }
    }
    // each group's Easy Strip, then everyone waits for the slowest
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        GroupBus& g = groups[gi]; const bool on = g.stripOn->load() > 0.5f;
        if (on && !g.wasOn) strips[gi]->reset();               // (switched on: start from rest)
        g.wasOn = on; if (!on) continue;
        float* ch[2] = {g.L.data(), g.R.data()};
        juce::AudioBuffer<float> b(ch, 2, m); juce::MidiBuffer none; strips[gi]->processBlock(b, none);
    }
    alignStrips(m);
    // group buses -> the master
    std::fill(outL.begin(), outL.begin() + m, 0.f); std::fill(outR.begin(), outR.begin() + m, 0.f);
    const float masterT = dbGain(pVolume->load()), inv = 1.f / float(blockLen);
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        GroupBus& g = groups[gi];
        if (g.g == 0 && g.t == 0) continue;
        float pl = 0, pr = 0;
        for (int i = 0; i < m; ++i) {
            float u = float(i) * inv, gg = g.g + (g.t - g.g) * u, k = gg * (masterG + (masterT - masterG) * u);
            const float a = g.L[size_t(i)], b = g.R[size_t(i)];
            outL[size_t(i)] += a * k; outR[size_t(i)] += b * k;
            pl = std::max(pl, std::fabs(a * gg)); pr = std::max(pr, std::fabs(b * gg));
        }
        groupLevel[gi].feed(pl, pr);                             // (the group's meter: after its strip and fader)
        g.g = g.t;
    }
    masterG = masterT;
    float* L = buffer.getWritePointer(0); float* R = buffer.getWritePointer(1);
    if (std::abs(hostRate - kit::SR) < 0.5) {
        for (int i = 0; i < n; ++i) { L[i] = outL[size_t(i)]; R[i] = outR[size_t(i)]; }
    } else {
        interpL.process(double(m) / n, outL.data(), L, n); interpR.process(double(m) / n, outR.data(), R, n);
    }
    // the output meter (what leaves the kit), and CLIP
    float pl = 0, pr = 0; for (int i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(L[i])); pr = std::max(pr, std::fabs(R[i])); }
    outLevel.feed(pl, pr);
    const float hi = std::max(pl, pr); if (hi > outHighest.load(std::memory_order_relaxed)) outHighest.store(hi, std::memory_order_relaxed);
    if (hi > 1.0f) outClipped.store(true, std::memory_order_relaxed);
}

// the whole kit as a tree: every control, the sample files (by path), each group's Easy Strip, the preset's name
juce::ValueTree AardvarkKitProcessor::makeState() {
    auto st = params.copyState();
    for (size_t i = 0; i < CHANNELS.size(); ++i) st.setProperty(juce::String("smp_") + CHANNELS[i].id, samplePath(int(i)), nullptr);
    for (int g = 0; g < NUM_GROUPS; ++g) { juce::MemoryBlock mb; strips[size_t(g)]->getStateInformation(mb); st.setProperty(juce::String("strip_") + GROUP_IDS[g], mb.toBase64Encoding(), nullptr); }
    st.setProperty("presetName", presetName, nullptr);
    return st;
}

// ... and back; missing: the sample files that couldn't be loaded (moved or renamed)
void AardvarkKitProcessor::applyState(const juce::ValueTree& st, juce::StringArray* missing) {
    params.replaceState(st);
    for (int g = 0; g < NUM_GROUPS; ++g) {
        juce::String b64 = st.getProperty(juce::String("strip_") + GROUP_IDS[g]).toString(); if (b64.isEmpty()) continue;
        juce::MemoryBlock mb; if (mb.fromBase64Encoding(b64)) strips[size_t(g)]->setStateInformation(mb.getData(), int(mb.getSize()));
    }
    for (size_t i = 0; i < CHANNELS.size(); ++i) {
        juce::String p = st.getProperty(juce::String("smp_") + CHANNELS[i].id).toString();   // (0.9: several, joined by |)
        if (p.isEmpty()) { clearSample(int(i)); continue; }
        if (p == samplePath(int(i))) continue;
        juce::StringArray paths; paths.addTokens(p, "|", ""); paths.removeEmptyStrings();
        juce::Array<juce::File> files; for (auto& x : paths) files.add(juce::File(x));
        juce::StringArray problems;
        if (!loadSamples(int(i), files, false, &problems, false)) clearSample(int(i));
        if (missing) for (auto& pr : problems) missing->add(juce::String(CHANNELS[i].label) + ": " + pr);
    }
    presetName = st.getProperty("presetName").toString();
    if (onSamplesChanged) onSamplesChanged();
}

void AardvarkKitProcessor::getStateInformation(juce::MemoryBlock& d) {
    if (auto x = makeState().createXml()) copyXmlToBinary(*x, d);
}
void AardvarkKitProcessor::setStateInformation(const void* d, int n) {
    auto x = getXmlFromBinary(d, n); if (!x) return;
    applyState(juce::ValueTree::fromXml(*x), nullptr);
}

// ---- kit presets: the whole kit in a file (Documents\Aardvark Kit\Presets\<name>.aardkit, readable XML) ----------
juce::File AardvarkKitProcessor::presetFolder() {
    auto f = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Aardvark Kit").getChildFile("Presets");
    f.createDirectory(); return f;
}
bool AardvarkKitProcessor::saveKitPreset(const juce::File& f) {
    const juce::String old = presetName; presetName = f.getFileNameWithoutExtension();
    auto x = makeState().createXml();
    if (!x || !x->writeTo(f)) { presetName = old; return false; }
    return true;
}
bool AardvarkKitProcessor::loadKitPreset(const juce::File& f, juce::StringArray* missing) {
    auto x = juce::XmlDocument::parse(f); if (!x) return false;
    auto st = juce::ValueTree::fromXml(*x); if (!st.isValid() || st.getType() != params.state.getType()) return false;
    st.setProperty("presetName", f.getFileNameWithoutExtension(), nullptr);
    applyState(st, missing);
    return true;
}

// ---- samples -------------------------------------------------------------------------------------------------
juce::AudioProcessorEditor* AardvarkKitProcessor::createEditor() { return new AardvarkKitEditor(*this); }

int AardvarkKitProcessor::sampleMode(int ch) const {
    const SampleSlot& sl = slots[size_t(ch)]; if (!samplesOn || !sl.active) return SmpOff;
    return juce::jlimit(0, 2, int(sl.mode->load() + 0.5f));
}

void SampleSet::build() {
    std::sort(all.begin(), all.end(), [](const auto& x, const auto& y) { return x->peak < y->peak; });
    layers.clear(); layerDb.clear(); last = -1;
    for (int i = 0; i < int(all.size()); ++i) {
        const float db = juce::Decibels::gainToDecibels(all[size_t(i)]->peak);
        if (layers.empty() || db - juce::Decibels::gainToDecibels(all[size_t(layers.back().front())]->peak) > 1.5f) { layers.push_back({}); layerDb.push_back(0.f); }
        layers.back().push_back(i);
    }
    for (size_t l = 0; l < layers.size(); ++l) { float sum = 0; for (int i : layers[l]) sum += juce::Decibels::gainToDecibels(all[size_t(i)]->peak); layerDb[l] = sum / float(layers[l].size()); }
    maxDb = all.empty() ? 0.f : juce::Decibels::gainToDecibels(all.back()->peak);
}

std::unique_ptr<KitSample> AardvarkKitProcessor::readSample(const juce::File& f, juce::String* error) {
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (!r) { if (error) *error = f.existsAsFile() ? "can't read " + f.getFileName() + " (WAV, AIFF or FLAC please)" : f.getFileName() + " not found"; return nullptr; }
    const double secs = double(r->lengthInSamples) / r->sampleRate;
    if (secs > 30.0) { if (error) *error = f.getFileName() + " is longer than 30 seconds"; return nullptr; }
    juce::AudioBuffer<float> b(int(r->numChannels), int(r->lengthInSamples)); r->read(&b, 0, b.getNumSamples(), 0, true, true);
    // mono (you pan it in the mixer), then to the engine's 48 kHz
    std::vector<float> mono(size_t(b.getNumSamples()), 0.f);
    for (int c = 0; c < b.getNumChannels(); ++c) { const float* src = b.getReadPointer(c); for (size_t i = 0; i < mono.size(); ++i) mono[i] += src[i] / float(b.getNumChannels()); }
    auto smp = std::make_unique<KitSample>(); smp->path = f.getFullPathName();
    const double ratio = r->sampleRate / kit::SR;
    if (std::abs(ratio - 1.0) < 1e-9) smp->data = std::move(mono);
    else {
        const int out = int(std::floor(mono.size() / ratio)); mono.resize(mono.size() + 64, 0.f);
        smp->data.assign(size_t(out), 0.f); juce::LagrangeInterpolator li; li.process(ratio, mono.data(), smp->data.data(), out);
    }
    float pk = 0; for (float x : smp->data) pk = std::max(pk, std::fabs(x));
    if (pk <= 0) { if (error) *error = f.getFileName() + " is silent"; return nullptr; }
    smp->peak = pk;
    return smp;
}

bool AardvarkKitProcessor::loadSample(int ch, const juce::File& f, juce::String* error, bool turnOn) {
    juce::StringArray problems; const bool ok = loadSamples(ch, {f}, false, &problems, turnOn);
    if (!ok && error) *error = problems.joinIntoString(", ");
    return ok;
}

bool AardvarkKitProcessor::loadSamples(int ch, const juce::Array<juce::File>& files, bool add, juce::StringArray* problems, bool turnOn) {
    if (ch < 0 || ch >= int(slots.size())) return false;
    auto set = std::make_unique<SampleSet>();
    if (add) {   // (keep what's loaded: copies of it)
        const juce::SpinLock::ScopedLockType l(sampleLock);
        if (auto& cur = slots[size_t(ch)].active) for (auto& k : cur->all) set->all.push_back(std::make_unique<KitSample>(*k));
    }
    int loaded = 0;
    for (auto& f : files) {
        if (set->all.size() >= 64) { if (problems) problems->add("64 samples is the most a drum takes"); break; }
        bool dup = false; for (auto& k : set->all) dup |= k->path == f.getFullPathName(); if (dup) continue;
        juce::String err; if (auto smp = readSample(f, &err)) { set->all.push_back(std::move(smp)); ++loaded; } else if (problems) problems->add(err);
    }
    if (set->all.empty()) return false;
    set->build();
    setSample(ch, std::move(set));
    if (loaded > 0) if (auto* p = params.getParameter(juce::String("ch_") + CHANNELS[size_t(ch)].id + "_smpmode"))
        if (turnOn && p->getValue() < 0.25f) p->setValueNotifyingHost(p->convertTo0to1(float(SmpLayer)));   // (loading turns it on, as a layer)
    if (onSamplesChanged) onSamplesChanged();
    return loaded > 0 || add;
}

void AardvarkKitProcessor::setSample(int ch, std::unique_ptr<SampleSet> s) {
    std::unique_ptr<SampleSet> old;
    {
        const juce::SpinLock::ScopedLockType l(sampleLock);      // (waits for the audio block in progress, at most)
        for (auto& v : svoices) if (v.ch == ch) v = SampleVoice{};
        old = std::move(slots[size_t(ch)].active); slots[size_t(ch)].active = std::move(s);
    }
}   // (the old one is deleted here, outside the lock)

void AardvarkKitProcessor::clearSample(int ch) {
    if (ch < 0 || ch >= int(slots.size())) return;
    setSample(ch, nullptr);
    if (onSamplesChanged) onSamplesChanged();
}

juce::StringArray AardvarkKitProcessor::samplePaths(int ch) const {
    if (ch < 0 || ch >= int(slots.size())) return {};
    const juce::SpinLock::ScopedLockType l(const_cast<juce::SpinLock&>(sampleLock));
    return slots[size_t(ch)].active ? slots[size_t(ch)].active->paths() : juce::StringArray();
}
juce::String AardvarkKitProcessor::samplePath(int ch) const { return samplePaths(ch).joinIntoString("|"); }

juce::String AardvarkKitProcessor::sampleSummary(int ch) const {
    const juce::SpinLock::ScopedLockType l(const_cast<juce::SpinLock&>(sampleLock));
    const auto& set = slots[size_t(ch)].active; if (!set || set->all.empty()) return {};
    if (set->all.size() == 1) return juce::File(set->all[0]->path).getFileName();
    return juce::String(int(set->all.size())) + " samples, " + juce::String(int(set->layers.size())) + (set->layers.size() == 1 ? " strength" : " strengths")
           + "  (" + juce::File(set->all.back()->path).getFileName() + " ...)";
}

AardvarkKitProcessor::StrokeFeel AardvarkKitProcessor::nextStroke(int grp) {
    GroupBus& G = groups[size_t(grp)]; StrokeFeel f;
    f.feel = G.feel ? G.feel->load() / 100.f : 1.f;
    const int64_t t = engineTime + curPos;
    G.hand = (G.lastStroke >= 0 && t - G.lastStroke < int64_t(0.25 * kit::SR)) ? 1 - G.hand : 0;   // (fast: the other hand; else the leading one)
    G.lastStroke = t; f.hand = G.hand;
    return f;
}

void AardvarkKitProcessor::playSample(int ch, float v, bool chokeOthers, float extraDb) {
    SampleSlot& sl = slots[size_t(ch)]; if (!sl.active || sl.active->all.empty()) return;
    SampleSet& set = *sl.active;
    // the strength: the one whose peak is nearest the asked-for level (as the model's layers: hardest + 40 log10 v dB)
    const float want = set.maxDb + 40.f * std::log10(std::max(v, 1e-3f));
    size_t li = 0; for (size_t l = 1; l < set.layers.size(); ++l) if (std::abs(set.layerDb[l] - want) < std::abs(set.layerDb[li] - want)) li = l;
    // ... and one of its alternatives - never the one played last
    const auto& layer = set.layers[li]; int pick = layer.front();
    if (layer.size() > 1) { std::uniform_int_distribution<int> d(0, int(layer.size()) - 1); do pick = layer[size_t(d(rng))]; while (pick == set.last); }
    set.last = pick;
    const KitSample& k = *set.all[size_t(pick)];
    // its level: the channel's full-stroke level at full velocity, then the remaining difference, the sample's level, FEEL
    const float g = sl.norm * juce::Decibels::decibelsToGain(want - set.maxDb + sl.gainDb->load() + extraDb) / k.peak;
    for (auto& w : svoices) if (w.ch == ch && w.s && chokeOthers && w.fadeStep == 0) w.fadeStep = 1.f / (0.025f * float(kit::SR));
    // a free voice, or the one furthest through
    SampleVoice* best = nullptr;
    for (auto& w : svoices) if (!w.s) { best = &w; break; }
    if (!best) { size_t far = 0; for (auto& w : svoices) if (w.pos >= far) { far = w.pos; best = &w; } }
    *best = SampleVoice{}; best->s = &k; best->ch = ch; best->gain = g;
}

void AardvarkKitProcessor::renderSamples(int from, int to) {
    const int n = to - from;
    for (auto& w : svoices) {
        if (!w.s) continue;
        std::fill(mono.begin(), mono.begin() + n, 0.f);
        const auto& d = w.s->data; int i = 0;
        for (; i < n && w.pos < d.size(); ++i, ++w.pos) {
            mono[size_t(i)] = d[w.pos] * w.gain * w.fade;
            if (w.fadeStep > 0) { w.fade -= w.fadeStep; if (w.fade <= 0) { w.fade = 0; w.pos = d.size(); ++i; break; } }
        }
        mixInto(w.ch, mono.data(), from, i);
        if (w.pos >= d.size()) w = SampleVoice{};
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AardvarkKitProcessor(); }
