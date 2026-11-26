// Aardvark modelled kit - the live DRUM engine (25 Nov 2026). Plays the exported strength layers (kitdata.txt) the way
// snare.py renders them, with only the per-stroke work done live: the rings (complex rotations, coefficients
// refreshed every 32 samples for the toms' glide), their rise and high-pass, the wires (prepared noise x envelope x
// pulse), the stick's click (a ready-made waveform), the air push, and one stroke's measured variation.
// No JUCE needed: the command-line checker (kitrender.cpp) and the plugin both use this file.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace kit {

static constexpr int SR = 48000;

struct Biquads {          // cascaded second-order sections (scipy's 'sos' rows: b0 b1 b2 a0 a1 a2)
    std::vector<double> c; std::vector<double> z;
    void set(const std::vector<double>& sos) { c = sos; z.assign(c.size() / 6 * 2, 0.0); }
    bool empty() const { return c.empty(); }
    void reset() { std::fill(z.begin(), z.end(), 0.0); }
    inline float run(float x) {
        double y = x;
        for (size_t s = 0; s < c.size() / 6; ++s) {
            const double* k = &c[s * 6]; double* w = &z[s * 2];
            double out = k[0] * y + w[0];
            w[0] = k[1] * y - k[4] * out + w[1];
            w[1] = k[2] * y - k[5] * out;
            y = out;
        }
        return float(y);
    }
};

struct Layer {
    std::string name; float peakDb = 0;
    std::vector<float> f, t60, amp, phase;              // the rings
    float contact = 0.003f, ringRise = 0.f; std::vector<double> hp; bool hasGlide = false; float glideA = 0, glideTau = 0.1f;
    float hold = 0.05f, plateau = 0, rate = 0, pulseHz = 0, depth = 0, wireRise = 0, buzz = 1; bool hp150 = false;
    std::vector<float> fir, tick, push, wireNoise;       // wireNoise: prepared at load (2 s, the wires' colour)
    float vary[5] = {0, 0, 0, 0, 0};                     // spreads: level dB, tilt dB/oct, wires dB, tick dB, glide
};

struct Drum { std::string name, kind; std::vector<Layer> layers; };

struct Kit {
    std::vector<double> hp150;
    std::map<std::string, Drum> drums;

    static std::vector<double> nums(std::istringstream& is) { std::vector<double> v; double x; while (is >> x) v.push_back(x); return v; }

    bool load(const std::string& path) { std::ifstream in(path); if (!in) return false; return load(in); }
    bool load(std::istream& in) {
        std::string line; Drum* d = nullptr; Layer* L = nullptr;
        while (std::getline(in, line)) {
            std::istringstream is(line); std::string key; is >> key;
            if (key == "HP150") hp150 = nums(is);
            else if (key == "DRUM") { std::string n, k; is >> n >> k; drums[n] = Drum{n, k, {}}; d = &drums[n]; }
            else if (key == "LAYER") { d->layers.emplace_back(); L = &d->layers.back(); is >> L->name >> L->peakDb; }
            else if (!L) continue;
            else if (key == "modes") { auto v = nums(is); for (size_t i = 0; i + 3 < v.size(); i += 4) { L->f.push_back(float(v[i])); L->t60.push_back(float(v[i + 1])); L->amp.push_back(float(v[i + 2])); L->phase.push_back(float(v[i + 3])); } }
            else if (key == "contact") is >> L->contact;
            else if (key == "ringRise") is >> L->ringRise;
            else if (key == "hp") L->hp = nums(is);
            else if (key == "glide") { L->hasGlide = true; is >> L->glideA >> L->glideTau; }
            else if (key == "wires") { auto v = nums(is); L->hold = float(v[0]); L->plateau = float(v[1]); L->rate = float(v[2]); L->pulseHz = float(v[3]); L->depth = float(v[4]); L->wireRise = float(v[5]); L->buzz = float(v[6]); L->hp150 = v[7] > 0.5; }
            else if (key == "fir") { for (double x : nums(is)) L->fir.push_back(float(x)); }
            else if (key == "tick") { for (double x : nums(is)) L->tick.push_back(float(x)); }
            else if (key == "push") { for (double x : nums(is)) L->push.push_back(float(x)); }
            else if (key == "vary") { auto v = nums(is); for (int i = 0; i < 5 && i < int(v.size()); ++i) L->vary[i] = float(v[i]); }
        }
        // prepare each layer's wire noise once: white noise through its 511-tap colour filter (+ the snare's 150 Hz HP)
        std::mt19937 g(2026); std::normal_distribution<float> nd(0.f, 1.f);
        for (auto& kv : drums) for (auto& ly : kv.second.layers) {
            const int n = 2 * SR, taps = int(ly.fir.size());
            std::vector<float> w(n + taps); for (auto& x : w) x = nd(g);
            ly.wireNoise.assign(n, 0.f);
            for (int i = 0; i < n; ++i) { double s = 0; for (int k = 0; k < taps; ++k) s += ly.fir[k] * w[i + taps - 1 - k]; ly.wireNoise[i] = float(s); }
            if (ly.hp150) { Biquads h; h.set(hp150); for (int r = 0; r < 2; ++r) for (auto& x : ly.wireNoise) x = h.run(x); }   // (2 passes: settle, then keep)
        }
        return true;
    }
    // the strength layer for a velocity 0-1 (as drumplay: nearest real peak; peak dB = hardest + 40 log10 v) and the
    // small level difference left to scale
    const Layer* pick(const Drum& d, float velocity, float& gain) const {
        float top = d.layers.back().peakDb; for (auto& l : d.layers) top = std::max(top, l.peakDb);
        float want = top + 40.f * std::log10(std::max(velocity, 1e-3f));
        const Layer* best = &d.layers[0];
        for (auto& l : d.layers) if (std::fabs(l.peakDb - want) < std::fabs(best->peakDb - want)) best = &l;
        gain = std::pow(10.f, (want - best->peakDb) / 20.f); return best;
    }
};

struct Human {
    float level = 0, tilt = 0, wires = 0, tick = 0, glide = 0;
    float pos = 0;      // (0.8: where the stick lands - moves the higher rings' balance, dB at full weight; see modeWeight)
    uint32_t posSeed = 0;
};

// (0.8) how much a ring answers to where the stick lands: none for the lowest ring(s); for those an octave and more
// above them 0.2-1 (each ring its own fixed amount). A stroke further out (pos > 0) wakes the overtones, one nearer
// the centre (pos < 0) quiets them - the fundamental stays put.
inline float modeWeight(const std::vector<float>& f, int k, uint32_t seed) {
    float lo = 1e9f; for (float x : f) lo = std::min(lo, std::max(x, 20.f));
    const float reach = std::clamp(std::log2(std::max(f[size_t(k)], 20.f) / lo), 0.f, 1.f);
    uint32_t h = (uint32_t(k) + 1u) * 2654435761u ^ seed; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return reach * (0.2f + 0.8f * float(h % 10001u) / 10000.f);
}

// one stroke of one drum
struct DrumVoice {
    const Layer* L = nullptr; bool active = false; int64_t n = 0;
    float gain = 1, wireGain = 1, tickGain = 1, glideA = 0;
    std::vector<float> re, im, cr, ci, amp0, dec; int nm = 0;
    const std::vector<double>* hpc = nullptr; double hpz[16] = {0}; size_t noisePos = 0; float pulsePh = 0;   // (the rings' high-pass: the layer's own coefficients, read in place)
    int64_t maxLen = 0;
    void reserve(int maxRings) { re.resize(maxRings); im.resize(maxRings); cr.resize(maxRings); ci.resize(maxRings); amp0.resize(maxRings); dec.resize(maxRings); }

    void start(const Layer& layer, float levelGain, const Human& h, std::mt19937& rng) {
        L = &layer; active = true; n = 0; nm = int(L->f.size());
        gain = levelGain * std::pow(10.f, h.level / 20.f); wireGain = std::pow(10.f, h.wires / 20.f); tickGain = std::pow(10.f, h.tick / 20.f);
        glideA = L->hasGlide ? std::max(L->glideA + h.glide, 0.f) : 0.f;
        if (int(re.size()) < nm) { re.resize(nm); im.resize(nm); cr.resize(nm); ci.resize(nm); amp0.resize(nm); dec.resize(nm); }   // (reserve() at set-up: no allocation here)
        float longest = 0.f;
        for (int k = 0; k < nm; ++k) {
            float g = 1.f;
            if (h.tilt != 0.f) g *= std::pow(10.f, h.tilt * std::log2(std::max(L->f[k], 20.f) / 500.f) / 20.f);
            if (h.pos != 0.f) g *= std::pow(10.f, h.pos * modeWeight(L->f, k, h.posSeed) / 20.f);
            // held at its contact-time strength during the stick contact, then decaying (as snare.render)
            amp0[k] = g * L->amp[k] * std::exp(-6.9078f * L->contact / L->t60[k]);
            dec[k] = std::exp(-6.9078f / (L->t60[k] * SR));
            re[k] = std::cos(L->phase[k]); im[k] = std::sin(L->phase[k]);
            longest = std::max(longest, L->t60[k]);
        }
        setCoeffs(0.0);
        hpc = L->hp.empty() ? nullptr : &L->hp; std::fill(std::begin(hpz), std::end(hpz), 0.0);
        std::uniform_int_distribution<size_t> pos(0, L->wireNoise.size() - 1); noisePos = pos(rng);
        std::uniform_real_distribution<float> ph(0.f, 6.2831853f); pulsePh = ph(rng);
        maxLen = int64_t(std::min(longest, 3.0f) * SR) + SR / 10;
    }
    void setCoeffs(double t) {
        float lift = 1.f + glideA * std::exp(-float(t) / L->glideTau);
        for (int k = 0; k < nm; ++k) {
            float w = 6.2831853f * L->f[k] * lift / SR;
            float d = (t < L->contact) ? 1.f : dec[k];          // (no decay while the stick is on the head)
            cr[k] = d * std::cos(w); ci[k] = d * std::sin(w);
        }
    }
    // adds this stroke into out[0..len)
    void render(float* out, int len) {
        if (!active) return;
        for (int s = 0; s < len; s += 32) {
            int B = std::min(32, len - s); double t0 = double(n) / SR;
            if (glideA > 0.f || t0 < L->contact + 0.001) setCoeffs(t0);
            for (int i = 0; i < B; ++i) {
                double t = double(n + i) / SR;
                float head = 0.f;
                for (int k = 0; k < nm; ++k) {
                    head += amp0[k] * re[k];
                    float r = re[k] * cr[k] - im[k] * ci[k], m = re[k] * ci[k] + im[k] * cr[k]; re[k] = r; im[k] = m;
                }
                if (t < L->contact) { float a = std::sin(1.5707963f * float(t / L->contact)); head *= a * a; }
                if (L->ringRise > 0 && t < L->ringRise) { float a = std::sin(1.5707963f * float(t / L->ringRise)); head *= a * a; }
                if (hpc) {
                    double y = head; const auto& c = *hpc;
                    for (size_t q = 0; q < c.size() / 6 && q < 8; ++q) {
                        const double* k = &c[q * 6]; double* w = &hpz[q * 2]; double o = k[0] * y + w[0];
                        w[0] = k[1] * y - k[4] * o + w[1]; w[1] = k[2] * y - k[5] * o; y = o;
                    }
                    head = float(y);
                }
                if (!L->push.empty() && size_t(n + i) < L->push.size()) head += L->push[size_t(n + i)];
                // the wires: plateau, then a straight fade in dB; pulsing with the snare-side head; rising in on soft strokes
                float edb = t < L->hold ? L->plateau : L->plateau - L->rate * float(t - L->hold);
                if (t < 0.002) edb = L->plateau + 20.f * std::log10(std::max(float(t / 0.002), 1e-4f));
                float env = std::pow(10.f, edb / 20.f);
                float pulse = 1.f + L->depth * std::cos(6.2831853f * L->pulseHz * float(t) + pulsePh);
                float buzz = L->wireNoise[noisePos] * env * pulse * L->buzz * wireGain;
                if (++noisePos >= L->wireNoise.size()) noisePos = 0;
                if (L->wireRise > 0 && t < L->wireRise) { float a = std::sin(1.5707963f * float(t / L->wireRise)); buzz *= a * a; }
                float y = head + buzz;
                if (size_t(n + i) < L->tick.size()) y += L->tick[size_t(n + i)] * tickGain;
                out[s + i] += y * gain;
            }
            n += B;
            if (n >= maxLen) { active = false; return; }
        }
    }
};

// feel: 1 = the spreads measured from the takes, 0 = every stroke the same, more = more human. Each draw is kept within
// 2 spreads (0.8: no odd wild stroke - natural, not sloppy). posDb: where-the-stick-lands spread at feel 1.
inline Human drawHuman(const Layer& L, std::mt19937& rng, float feel = 1.f, float posDb = 0.f) {
    std::normal_distribution<float> nd(0.f, 1.f); Human h;
    auto d = [&] { return std::clamp(nd(rng), -2.f, 2.f) * feel; };
    h.level = L.vary[0] * d(); h.tilt = L.vary[1] * d(); h.wires = L.vary[2] * d(); h.tick = L.vary[3] * d(); h.glide = L.vary[4] * d();
    h.pos = posDb * d(); h.posSeed = 0x9E3779B9u;   // (one fixed pattern per drum's rings; how far it leans changes per stroke)
    return h;
}

} // namespace kit
