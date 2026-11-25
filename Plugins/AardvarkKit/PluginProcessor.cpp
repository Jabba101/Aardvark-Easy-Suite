#include "PluginProcessor.h"
#include "KitData.h"
#include <sstream>

namespace {
juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.f, 6.f, 0.1f), -6.f, juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"stick", 1}, "Ride stick", juce::NormalisableRange<float>(0.f, 6.f, 0.1f), 6.f, juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"vary", 1}, "Stroke variation", true));
    return l;
}
// listening balance (dB at a full stroke) and pan (-1 left .. +1 right, drummer's view) - the mixer comes next
struct Place { const char* name; float levelDb, pan; };
const Place DRUM_PLACES[] = {{"kick", -4, 0}, {"kick_felt", -4, 0}, {"snare", -4, 0.05f}, {"sidestick", -6, 0.05f},
                             {"tom10", -6, -0.15f}, {"tom12", -6, 0.1f}, {"tom14", -6, 0.45f}};
const Place CYM_PLACES[] = {{"hats", -15, -0.5f}, {"ride", -14, 0.55f}, {"crash17", -9, -0.6f}, {"crash18", -9, 0.4f},
                            {"crash19", -9, -0.35f}, {"crash20", -9, 0.6f}, {"china", -9, 0.75f}};
}

AardvarkKitProcessor::AardvarkKitProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "AardvarkKit", makeLayout()) {
    pVolume = params.getRawParameterValue("volume"); pStick = params.getRawParameterValue("stick"); pVary = params.getRawParameterValue("vary");
    { std::istringstream in(std::string(KitData::kitdata_txt, size_t(KitData::kitdata_txtSize))); kit.load(in); }
    { std::istringstream in(std::string(KitData::cymdata_txt, size_t(KitData::cymdata_txtSize))); cymbals.load(in); }
    int maxRings = 0; for (auto& kv : kit.drums) for (auto& l : kv.second.layers) maxRings = std::max(maxRings, int(l.f.size()));
    // each instrument scaled so a full stroke peaks at its listening level (as kit.py)
    std::vector<float> tmp(static_cast<size_t>(kit::SR), 0.f);
    for (auto& p : DRUM_PLACES) {
        auto it = kit.drums.find(p.name); if (it == kit.drums.end()) continue;
        DrumSlot& s = drums[p.name]; s.drum = &it->second; s.pan = p.pan;
        for (auto& v : s.v) v.reserve(maxRings);
        float g = 1; const kit::Layer* L = kit.pick(*s.drum, 1.f, g); kit::DrumVoice probe; probe.reserve(maxRings);
        std::fill(tmp.begin(), tmp.end(), 0.f); probe.start(*L, g, kit::Human{}, rng); probe.render(tmp.data(), int(0.6 * kit::SR));
        float pk = 1e-9f; for (float x : tmp) pk = std::max(pk, std::fabs(x));
        s.gain = std::pow(10.f, p.levelDb / 20.f) / pk;
    }
    for (auto& p : CYM_PLACES) {
        auto it = cymbals.all.find(p.name); if (it == cymbals.all.end()) continue;
        CymSlot& s = cyms[p.name]; s.cym = &it->second; s.pan = p.pan;
        const kit::CymFit* F = s.cym->fits.empty() ? nullptr : &s.cym->fits[0]; if (!F) continue;
        std::fill(tmp.begin(), tmp.end(), 0.f); s.cym->hit(F, 0.9f); s.cym->render(tmp.data(), int(0.3 * kit::SR));
        float pk = 1e-9f; for (int i = 0; i < int(0.3 * kit::SR); ++i) pk = std::max(pk, std::fabs(tmp[size_t(i)]));
        s.gain = std::pow(10.f, p.levelDb / 20.f) / pk;
        s.cym->strokes.clear(); for (auto& o : s.cym->osc) o.amp = 0; std::fill(s.cym->washAmp.begin(), s.cym->washAmp.end(), 0.f);
    }
}

void AardvarkKitProcessor::prepareToPlay(double sampleRate, int maxBlock) {
    hostRate = sampleRate; fracCarry = 0; interpL.reset(); interpR.reset();
    size_t m = size_t(std::ceil(maxBlock * kit::SR / sampleRate)) + 64;
    mono.assign(m, 0.f); outL.assign(m, 0.f); outR.assign(m, 0.f);
}

// General MIDI drum notes (remapping comes later)
void AardvarkKitProcessor::noteOn(int note, float v) {
    const bool vary = pVary->load() > 0.5f;
    auto drum = [&](const char* name) {
        auto it = drums.find(name); if (it == drums.end()) return;
        DrumSlot& s = it->second; float g = 1; const kit::Layer* L = kit.pick(*s.drum, v, g);
        kit::Human h = vary ? kit::drawHuman(*L, rng) : kit::Human{};
        // a free voice, or the oldest
        int k = -1; for (int i = 0; i < VOICES; ++i) if (!s.v[size_t(i)].active) { k = i; break; }
        if (k < 0) { k = s.next; s.next = (s.next + 1) % VOICES; }
        s.v[size_t(k)].start(*L, g, h, rng);
    };
    auto cym = [&](const char* name, const char* fit, bool open = false, bool chokes = false, bool stick = false) {
        auto it = cyms.find(name); if (it == cyms.end()) return;
        if (const kit::CymFit* F = it->second.cym->fit(fit)) it->second.cym->hit(F, v, stick ? pStick->load() : 0.f, open, chokes);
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
        case 51: cym("ride", "RideMTip", false, false, true); break;                  // Ride Cymbal 1: the bow
        case 53: cym("ride", "RideMBell", false, false, true); break;                 // Ride Bell
        case 59: cym("ride", "RideMCrash"); break;                                    // Ride Cymbal 2: crashed
        case 49: cym("crash17", "CrashAC17"); break;  // Crash 1: A Custom 17"
        case 57: cym("crash18", "CrashAC18"); break;  // Crash 2: A Custom 18"
        case 55: cym("crash19", "CrashSK19"); break;  // (Splash): Sweet K 19"
        case 56: cym("crash20", "CrashSK20"); break;  // (Cowbell): Sweet K 20" - for now
        case 52: cym("china", "China20"); break;      // Chinese Cymbal
        default: break;
    }
}

void AardvarkKitProcessor::addPanned(const float* src, float* L, float* R, int n, float gain, float pan) {
    const float gl = gain * std::sqrt(2.f) * std::cos((pan + 1) * 0.78539816f), gr = gain * std::sqrt(2.f) * std::sin((pan + 1) * 0.78539816f);
    for (int i = 0; i < n; ++i) { L[i] += src[i] * gl; R[i] += src[i] * gr; }
}

void AardvarkKitProcessor::renderEngine(int from, int to) {
    const int n = to - from; if (n <= 0) return;
    for (auto& kv : drums) {
        DrumSlot& s = kv.second; bool any = false; for (auto& v : s.v) any |= v.active; if (!any) continue;
        std::fill(mono.begin(), mono.begin() + n, 0.f);
        for (auto& v : s.v) v.render(mono.data(), n);
        addPanned(mono.data(), outL.data() + from, outR.data() + from, n, s.gain, s.pan);
    }
    for (auto& kv : cyms) {
        CymSlot& s = kv.second; if (s.cym->strokes.empty() && std::all_of(s.cym->osc.begin(), s.cym->osc.end(), [](const kit::Cymbal::Osc& o) { return o.amp <= 0; })) { s.cym->now += n; continue; }
        std::fill(mono.begin(), mono.begin() + n, 0.f);
        s.cym->render(mono.data(), n);
        addPanned(mono.data(), outL.data() + from, outR.data() + from, n, s.gain, s.pan);
    }
}

void AardvarkKitProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;                       // (fading rings would otherwise crawl - see the speed test)
    const int n = buffer.getNumSamples(); buffer.clear();
    // the engine runs at 48 kHz (the recordings' rate); other host rates are converted after
    const double ratio = kit::SR / hostRate;
    double want = n * ratio + fracCarry; int m = int(std::floor(want)); fracCarry = want - m;
    m = std::min(m, int(outL.size()) - 8);
    std::fill(outL.begin(), outL.begin() + m, 0.f); std::fill(outR.begin(), outR.begin() + m, 0.f);
    int pos = 0;
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        int at = std::min(m, int(std::lround(meta.samplePosition * ratio)));
        if (at > pos) { renderEngine(pos, at); pos = at; }
        if (msg.isNoteOn()) noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
    }
    renderEngine(pos, m);
    const float vol = juce::Decibels::decibelsToGain(pVolume->load());
    float* L = buffer.getWritePointer(0); float* R = buffer.getWritePointer(1);
    if (std::abs(hostRate - kit::SR) < 0.5) {
        for (int i = 0; i < n; ++i) { L[i] = outL[size_t(i)] * vol; R[i] = outR[size_t(i)] * vol; }
    } else {
        interpL.process(double(m) / n, outL.data(), L, n); interpR.process(double(m) / n, outR.data(), R, n);
        buffer.applyGain(vol);
    }
}

void AardvarkKitProcessor::getStateInformation(juce::MemoryBlock& d) {
    if (auto x = params.copyState().createXml()) copyXmlToBinary(*x, d);
}
void AardvarkKitProcessor::setStateInformation(const void* d, int n) {
    if (auto x = getXmlFromBinary(d, n)) params.replaceState(juce::ValueTree::fromXml(*x));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AardvarkKitProcessor(); }
