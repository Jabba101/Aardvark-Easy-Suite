// Aardvark modelled kit - the live CYMBAL and HI-HAT engine (25 Nov 2026). Plays cymdata.txt the way cymbal.play /
// hat.render do: ONE set of ringing notes per cymbal (every stroke feeds them, their envelopes adding as power; one
// pitch wander per note), the late-swelling notes with their swell moved from hit to hit, the wash bands prepared at
// load (the fine colour, then each band's filter) and shaped by envelopes (strokes adding as power), the stick's
// click and tick, the open hat choked (25 ms) by the next closed / pedal hat. No JUCE needed.
#pragma once
#include "KitEngine.h"
#include <complex>
#include <algorithm>

namespace kit {

inline void fftInPlace(std::vector<std::complex<double>>& a, bool inverse) {    // (radix-2; used only at load)
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * 3.14159265358979 / double(len) * (inverse ? 1 : -1); std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) { std::complex<double> w(1); for (size_t k = 0; k < len / 2; ++k) { auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; } }
    }
    if (inverse) for (auto& x : a) x /= double(n);
}

struct WashBand {
    float lo = 0, hi = 0; std::vector<double> sos; float slope[4] = {0, 0, 0, 0}; std::vector<float> env, table, start;
    const std::vector<float>* shared = nullptr;           // (another band's noise table, read in place of its own: the overheads' noise layers share theirs)
    const std::vector<float>& tab() const { return shared ? *shared : table; }
};

struct NoteDef { float f = 0, wander = 0; float slope[4] = {0, 0, 0, 0}; std::vector<std::vector<float>> envs; bool swell = false; int osc = -1; };

struct CymFit {             // one kind of stroke on a cymbal (HatTip, RideMBell, CrashAC17, ...)
    std::string name; float segs[4] = {0.01f, 0.04f, 0.105f, 0.225f}; std::vector<float> colour; std::vector<WashBand> bands;
    std::vector<NoteDef> notes; float jitterDb = 0; std::vector<float> click, tick;
    std::vector<float> tickNylon;                         // (the tick for a nylon-tipped stick: made from the wood one at load - see makeNylonTick)
    float washSeconds() const { return bands.empty() ? 0.f : bands[0].env.size() / 1000.f; }
};

inline float segInterp(const float* mids, const float* v, float t) {      // np.interp(t, mids, v) (clamped)
    if (t <= mids[0]) return v[0]; if (t >= mids[3]) return v[3];
    for (int i = 0; i < 3; ++i) if (t < mids[i + 1]) { float a = (t - mids[i]) / (mids[i + 1] - mids[i]); return v[i] * (1 - a) + v[i + 1] * a; }
    return v[3];
}
inline float envAt(const std::vector<float>& e, float pos) {             // linear, 0 past the end (np.interp right=0)
    if (pos < 0) return e.empty() ? 0.f : e[0]; size_t i = size_t(pos); if (i + 1 >= e.size()) return 0.f;
    float a = pos - float(i); return e[i] * (1 - a) + e[i + 1] * a;
}

// a fit's noise tables: noise in the fine colour (random phases, 4096-point blocks, power-complementary crossfade)
// -> each band's filter; 'seconds' long, each normalised to unit power
inline std::vector<std::vector<float>> makeWashTables(const std::vector<float>& colour, const std::vector<const std::vector<double>*>& sos, double seconds, std::mt19937& rng) {
    const int NF = 4096, hop = NF / 2, n = int(seconds * SR);
    std::uniform_real_distribution<double> ur(0.0, 1.0);
    std::vector<double> noise(size_t(n + 3 * NF), 0.0);
    std::vector<double> win(NF); for (int i = 0; i < NF; ++i) win[i] = std::sqrt(0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / NF));
    for (size_t i0 = 0; i0 + NF <= noise.size(); i0 += hop) {
        std::vector<std::complex<double>> sp(NF);
        for (int k = 0; k <= NF / 2; ++k) { double ph = 2 * 3.14159265358979 * ur(rng); sp[k] = std::polar(double(colour[k]), ph); if (k > 0 && k < NF / 2) sp[NF - k] = std::conj(sp[k]); }
        sp[0] = sp[0].real(); sp[NF / 2] = sp[NF / 2].real();
        fftInPlace(sp, true);
        for (int i = 0; i < NF; ++i) noise[i0 + i] += sp[i].real() * win[i];
    }
    std::vector<std::vector<float>> out;
    for (auto* so : sos) {
        Biquads bq; bq.set(*so); std::vector<float> z(noise.size());
        for (size_t i = 0; i < noise.size(); ++i) z[i] = bq.run(float(noise[i]));
        out.emplace_back(z.begin() + NF, z.begin() + NF + n);            // (past the filter's start-up)
        double ss = 0; for (float x : out.back()) ss += double(x) * x; float g = float(1.0 / (std::sqrt(ss / n) + 1e-12));
        for (auto& x : out.back()) x *= g;
    }
    return out;
}

struct Cymbal {
    std::string name; std::vector<CymFit> fits;
    // the shared notes (merged across this cymbal's fits within 4 Hz)
    struct Osc { float f = 0, wander = 0; double re = 1, im = 0; float wz1 = 0, wz2 = 0, wscale = 0, amp = 0; };
    std::vector<Osc> osc;
    struct NoteRef { int osc; const NoteDef* def; const std::vector<float>* env; float u; float jit; };
    struct Stroke { const CymFit* fit; int64_t start; float relDb; float stickDb; float washGain = 1; bool nylon = false; int64_t chokeAt = -1; bool open = false; std::vector<NoteRef> notes; std::vector<size_t> pos; bool done = false; };
    std::vector<Stroke> strokes;
    int64_t now = 0;                                      // samples since the start
    std::vector<float> washAmp;                           // per fit x band: the amplitude at the last block's end
    std::vector<double> pwBuf;                            // (per block: each oscillator's power)
    std::mt19937 rng{7};
    bool muteWash = false, muteNotes = false, muteStick = false;   // (for the checker: one part at a time)

    void prepare(uint32_t seed, bool tables = true) {   // tables = false: the bands' 'shared' tables are set by the caller
        rng.seed(seed);
        std::uniform_real_distribution<double> ur(0.0, 1.0);
        for (auto& F : fits) {
            F.tickNylon = makeNylonTick(F.tick);
            if (tables) {
                std::vector<const std::vector<double>*> sos; for (auto& b : F.bands) sos.push_back(&b.sos);
                auto t = makeWashTables(F.colour, sos, 2.0, rng);
                for (size_t k = 0; k < F.bands.size(); ++k) F.bands[k].table = std::move(t[k]);
            }
            for (auto& nd : F.notes) {
                int found = -1; for (size_t i = 0; i < osc.size(); ++i) if (std::fabs(osc[i].f - nd.f) < 4.f) { found = int(i); break; }
                if (found < 0) { Osc o; o.f = nd.f; o.wander = nd.wander; double ph = 6.283185307 * ur(rng); o.re = std::cos(ph); o.im = std::sin(ph); osc.push_back(o); found = int(osc.size()) - 1; }
                nd.osc = found;
            }
        }
        // each note's slow pitch wander: white noise at the block rate through two one-pole low-passes (~3 Hz), scaled
        // so its spread is the measured wander
        for (auto& o : osc) {
            float a = std::exp(-6.2831853f * 3.f / (SR / 32.f)); float z1 = 0, z2 = 0; double ss = 0; std::normal_distribution<float> nd(0.f, 1.f);
            for (int i = 0; i < 20000; ++i) { z1 = a * z1 + (1 - a) * nd(rng); z2 = a * z2 + (1 - a) * z1; if (i > 2000) ss += double(z2) * z2; }
            o.wscale = float(o.wander / (std::sqrt(ss / 18000.0) + 1e-12));
        }
        size_t nb = 0; for (auto& F : fits) nb += F.bands.size(); washAmp.assign(nb, 0.f);
        pwBuf.assign(osc.size(), 0.0); strokes.reserve(256);
        bandPos(fits[0], 0);   // (set up the noise read positions now, not on the audio thread)
    }

    const CymFit* fit(const std::string& n) const { for (auto& F : fits) if (F.name == n) return &F; return nullptr; }

    // a stroke now (velocity 0-1). open: an open hat (choked by the next closed one). stickDb: the STICK control.
    // gainDb: a flat level change on top (the overheads' noise layer follows its drum stroke's level)
    // nylon: a nylon-tipped stick (see makeNylonTick and the wash's NYLON lift)
    void hit(const CymFit* F, float velocity, float stickDb = 0.f, bool open = false, bool chokesOpen = false, float gainDb = 0.f, bool nylon = false) {
        if (chokesOpen) for (auto& s : strokes) if (s.open && s.chokeAt < 0) s.chokeAt = now;
        Stroke s; s.fit = F; s.start = now; s.washGain = std::pow(10.f, gainDb / 10.f); s.nylon = nylon && !F->tickNylon.empty(); s.relDb = 30.f * std::log10(std::max(velocity, 1e-3f) / 0.8f); s.stickDb = stickDb; s.open = open;
        std::uniform_int_distribution<size_t> pos(0, 2 * SR - 1); for (size_t b = 0; b < F->bands.size(); ++b) s.pos.push_back(pos(rng));
        std::normal_distribution<float> nd(0.f, 1.f); std::uniform_real_distribution<float> ur(std::log(0.7f), std::log(1.4f));
        for (auto& nd_ : F->notes) {
            NoteRef r; r.osc = nd_.osc; r.def = &nd_; r.env = &nd_.envs[nd_.swell ? (rng() % nd_.envs.size()) : 0];
            r.u = nd_.swell ? std::exp(ur(rng)) : 1.f; r.jit = F->jitterDb > 0 ? std::pow(10.f, F->jitterDb * nd(rng) / 20.f) : 1.f;
            s.notes.push_back(r);
        }
        strokes.push_back(std::move(s));
    }

    // ---- a NYLON-TIPPED STICK (26 Nov 2026; no recordings - from how the tip differs from wood): the harder, smaller
    // tip is in contact for less time, so its strike is shorter and higher (a "tink", not wood's "tick") and it shakes
    // more of the cymbal's own top loose for a moment; the long ring is the same cymbal and stays as it was.
    // (0.7.1, user: "much stronger transient attack on the higher frequencies ... right now it just sounds like a wood
    //  tip played a bit heavier" - so: a far louder, higher, shorter tink, and a bigger, quicker top lift)
    static constexpr float NYLON_LO = 5000.f, NYLON_HI = 15000.f, NYLON_MS = 1.0f;   // its tick: band and length (wood: 2-5 kHz, 1.5 ms)
    static constexpr float NYLON_TICK_DB = 18.f;                                      // ... and far more of it (0.7.0: +3, 0.7.1: +14)
    static constexpr float NYLON_LIFT_DB = 9.f, NYLON_LIFT_S = 0.025f;                // the top lifted at the stroke, fading fast (0.7.0: 4 dB, 60 ms)
    static constexpr float NYLON_LIFT_FROM = 3000.f, NYLON_LIFT_FULL = 6000.f;        // (from nothing at 3 kHz to all of it by 6 kHz)
    static float nylonLift(const WashBand& b, float tt) {
        const float centre = std::sqrt(std::max(b.lo, 1.f) * std::max(b.hi, 1.f));
        const float w = std::clamp(std::log2(centre / NYLON_LIFT_FROM) / std::log2(NYLON_LIFT_FULL / NYLON_LIFT_FROM), 0.f, 1.f);
        return w <= 0.f ? 1.f : std::pow(10.f, NYLON_LIFT_DB * w * std::exp(-tt / NYLON_LIFT_S) / 10.f);   // (on power)
    }
    // the nylon tick: band-limited noise (fixed seed, zero phase: filtered forwards and back), Hann-shaped, with the wood
    // tick's energy plus NYLON_TICK_DB
    static std::vector<float> makeNylonTick(const std::vector<float>& wood) {
        if (wood.empty()) return {};
        double ew = 0; for (float x : wood) ew += double(x) * x;
        const int k = std::max(8, int(NYLON_MS / 1000.f * SR)), pad = 4 * k;
        std::mt19937 r(7071); std::normal_distribution<double> nd(0.0, 1.0);
        std::vector<double> z(size_t(k + 2 * pad), 0.0); for (int i = 0; i < k; ++i) z[size_t(pad + i)] = nd(r);
        auto bp = [&](std::vector<double>& v) {       // (2nd-order high-pass at LO then low-pass at HI, each twice)
            for (int pass = 0; pass < 2; ++pass) for (int kind = 0; kind < 2; ++kind) {
                const double f = kind == 0 ? NYLON_LO : NYLON_HI, w0 = 2 * 3.14159265358979 * f / SR, al = std::sin(w0) / (2 * 0.7071), c = std::cos(w0);
                double b0, b1, b2; if (kind == 0) { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; } else { b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2; }
                const double a0 = 1 + al, a1 = -2 * c, a2 = 1 - al; double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
                for (auto& x : v) { double y = (b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0; x2 = x1; x1 = x; y2 = y1; y1 = y; x = y; }
            }
        };
        bp(z); std::reverse(z.begin(), z.end()); bp(z); std::reverse(z.begin(), z.end());
        std::vector<float> t(static_cast<size_t>(k), 0.f);
        double en = 0; for (int i = 0; i < k; ++i) { double h = 0.5 - 0.5 * std::cos(2 * 3.14159265358979 * (i + 0.5) / k); t[size_t(i)] = float(z[size_t(pad + i)] * h); en += double(t[size_t(i)]) * t[size_t(i)]; }
        const float g = float(std::sqrt(ew * std::pow(10.0, NYLON_TICK_DB / 10.0) / std::max(en, 1e-30)));
        for (auto& x : t) x *= g;
        return t;
    }

    // adds this cymbal into out[0..len)
    void render(float* out, int len) {
        std::normal_distribution<float> nd(0.f, 1.f);
        for (int s0 = 0; s0 < len; s0 += 32) {
            const int B = std::min(32, len - s0); const int64_t t1 = now + B;
            // --- the wash: per fit and band, the amplitude at this block's end (strokes adding as power), ramped
            size_t wi = 0;
            for (auto& F : fits) {
                // (all of a fit's bands read the SAME position: they are cut from one noise, as in hat.render, so their
                //  overlapping edges add up as they did there - separate positions lost ~1 dB)
                size_t& fp = bandPos(F, 0); const size_t p0 = fp;
                for (size_t b = 0; b < F.bands.size(); ++b, ++wi) {
                    double pw = 0;
                    for (auto& st : strokes) if (st.fit == &F) {
                        float tt = float(t1 - st.start) / SR; if (tt < 0) continue;
                        float e = envAt(F.bands[b].env, tt * 1000.f) * std::pow(10.f, segInterp(F.segs, F.bands[b].slope, tt) * st.relDb / 10.f);
                        if (tt < 0.0008f) { float a = std::sin(1.5707963f * tt / 0.0008f); e *= a * a * a * a; }
                        if (!F.bands[b].start.empty() && tt < 0.06f) e *= envAt(F.bands[b].start, tt * 1000.f - 0.5f);   // (the band filter coming up from rest)
                        if (st.chokeAt >= 0) { float c = 1.f - float(t1 - st.chokeAt) / (0.025f * SR); c = std::max(c, 0.f); e *= c * c; }
                        if (st.nylon) e *= nylonLift(F.bands[b], tt);
                        pw += e * st.washGain;
                    }
                    float a1 = float(std::sqrt(pw)), a0 = washAmp[wi], da = (a1 - a0) / B; float a = a0;
                    if ((a0 > 0 || a1 > 0) && !muteWash) {
                        // (one noise stream per band: the sum of the strokes' independent noises is noise with their powers added)
                        auto& tab = F.bands[b].tab(); size_t p = p0 % tab.size();
                        for (int i = 0; i < B; ++i) { a += da; out[s0 + i] += a * tab[p]; if (++p >= tab.size()) p = 0; }
                    }
                    washAmp[wi] = a1;
                }
                if (!F.bands.empty()) fp = (p0 + size_t(B)) % F.bands[0].tab().size();
            }
            // --- the notes: each oscillator's amplitude from every stroke that feeds it (powers added)
            std::vector<double>& pw = pwBuf; std::fill(pw.begin(), pw.end(), 0.0);
            for (auto& st : strokes) {
                float tt = float(t1 - st.start) / SR; if (tt < 0) continue;
                for (auto& r : st.notes) {
                    float tw = (r.def->swell && tt >= 0.05f) ? 0.05f + (tt - 0.05f) / r.u : tt;
                    float a = envAt(*r.env, tw * 100.f) * std::pow(10.f, segInterp(st.fit->segs, r.def->slope, tt) * st.relDb / 20.f) * r.jit;
                    if (st.chokeAt >= 0) { float c = std::max(1.f - float(t1 - st.chokeAt) / (0.025f * SR), 0.f); a *= c; }
                    pw[r.osc] += double(a) * a;
                }
            }
            const float aw = std::exp(-6.2831853f * 3.f / (SR / 32.f));
            for (size_t k = 0; k < osc.size(); ++k) {
                Osc& o = osc[k]; float a1 = float(std::sqrt(pw[k])), a0 = o.amp;
                if ((a0 <= 0 && a1 <= 0) || muteNotes) { o.amp = a1; continue; }
                o.wz1 = aw * o.wz1 + (1 - aw) * nd(rng); o.wz2 = aw * o.wz2 + (1 - aw) * o.wz1;
                double w = 6.283185307 * (o.f + o.wz2 * o.wscale) / SR; double cr = std::cos(w), ci = std::sin(w);
                float a = a0, da = (a1 - a0) / B;
                for (int i = 0; i < B; ++i) { a += da; out[s0 + i] += a * float(o.re); double r = o.re * cr - o.im * ci, m = o.re * ci + o.im * cr; o.re = r; o.im = m; }
                double mag = std::sqrt(o.re * o.re + o.im * o.im); o.re /= mag; o.im /= mag;     // (keep it on the unit circle)
                o.amp = a1;
            }
            // --- the click and the stick's tick (sample-accurate from each stroke's start)
            if (!muteStick) for (auto& st : strokes) {
                for (int i = 0; i < B; ++i) {
                    int64_t k = now + i - st.start; if (k < 0) continue;
                    if (size_t(k) < st.fit->click.size()) out[s0 + i] += st.fit->click[size_t(k)] * std::pow(10.f, st.relDb * 1.1f / 20.f);
                    const auto& tk = st.nylon ? st.fit->tickNylon : st.fit->tick;
                    if (size_t(k) < tk.size()) out[s0 + i] += tk[size_t(k)] * std::pow(10.f, (st.relDb * 1.2f + st.stickDb) / 20.f);
                }
            }
            now = t1;
            // strokes that have rung out
            for (auto& st : strokes) {
                float tt = float(now - st.start) / SR; float noteLen = 0;
                for (auto& r : st.notes) noteLen = std::max(noteLen, r.def->swell ? 0.05f + (float(r.env->size()) / 100.f - 0.05f) * r.u : float(r.env->size()) / 100.f);
                if (tt > std::max(st.fit->washSeconds(), noteLen) || (st.chokeAt >= 0 && now - st.chokeAt > int64_t(0.03 * SR))) st.done = true;
            }
            strokes.erase(std::remove_if(strokes.begin(), strokes.end(), [](const Stroke& s) { return s.done; }), strokes.end());
        }
    }
    std::vector<std::vector<size_t>> bandPosTab;
    size_t& bandPos(const CymFit& F, size_t b) {
        if (bandPosTab.empty()) { bandPosTab.resize(fits.size()); for (size_t i = 0; i < fits.size(); ++i) { bandPosTab[i].resize(fits[i].bands.size()); for (auto& x : bandPosTab[i]) x = rng() % std::max<size_t>(1, fits[i].bands.empty() ? 1 : fits[i].bands[0].tab().size()); } }
        return bandPosTab[size_t(&F - fits.data())][b];
    }
};

struct Cymbals {
    std::map<std::string, Cymbal> all;
    bool load(const std::string& path) { std::ifstream in(path); if (!in) return false; return load(in); }
    bool load(std::istream& in, bool tables = true, std::vector<std::string>* other = nullptr) {   // other: lines this reader doesn't know (the overheads' IR lines)
        std::string line; Cymbal* c = nullptr; CymFit* F = nullptr; WashBand* B = nullptr; NoteDef* N = nullptr;
        while (std::getline(in, line)) {
            std::istringstream is(line); std::string key; is >> key;
            auto nums = [&]() { std::vector<float> v; float x; while (is >> x) v.push_back(x); return v; };
            if (key == "CYMBAL") { std::string n; is >> n; all[n].name = n; c = &all[n]; }
            else if (key == "FIT") { c->fits.emplace_back(); F = &c->fits.back(); is >> F->name; }
            else if (key == "segs") { auto v = nums(); for (int i = 0; i < 4; ++i) F->segs[i] = v[i]; }
            else if (key == "colour") F->colour = nums();
            else if (key == "band") { F->bands.emplace_back(); B = &F->bands.back(); is >> B->lo >> B->hi; }
            else if (key == "sos") { auto v = nums(); B->sos.assign(v.begin(), v.end()); }
            else if (key == "slope") { auto v = nums(); for (int i = 0; i < 4; ++i) B->slope[i] = v[i]; }
            else if (key == "env") B->env = nums();
            else if (key == "start") B->start = nums();
            else if (key == "note" || key == "swell") {
                F->notes.emplace_back(); N = &F->notes.back(); N->swell = key == "swell";
                auto v = nums(); N->f = v[0]; N->wander = v[1];
                if (N->swell) { for (int i = 0; i < 4; ++i) N->slope[i] = v[3 + i]; }
                else { for (int i = 0; i < 4; ++i) N->slope[i] = v[2 + i]; N->envs.emplace_back(v.begin() + 6, v.end()); }
            }
            else if (key == "swellenv") N->envs.push_back(nums());
            else if (key == "jitter") is >> F->jitterDb;
            else if (key == "click") F->click = nums();
            else if (key == "tick") F->tick = nums();
            else if (other && !key.empty()) other->push_back(line);
        }
        uint32_t seed = 11; for (auto& kv : all) kv.second.prepare(seed++, tables);
        return true;
    }
};

} // namespace kit
