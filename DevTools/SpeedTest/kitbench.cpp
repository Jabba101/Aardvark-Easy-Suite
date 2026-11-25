// Aardvark modelled kit - real-time SPEED TEST (25 Nov 2026).
// The live engine's core, written the way the plugin would run it, timed on a deliberately brutal passage:
// double-pedal 16ths at 200 bpm, a snare roll, tom fills (with pitch glide), hats, ALL six big cymbals ringing, and
// overheads on every drum. Not the real sound - the real WORK: the same number of rings, notes, noise bands,
// envelope reads and convolutions per second as the models need.
//   Build: g++ -O3 -ffast-math -march=sandybridge -o kitbench kitbench.cpp   (Windows: cl /O2 /fp:fast /arch:AVX /EHsc kitbench.cpp)
//   (fast-math lets the compiler add the rings up 8 at a time - no audible difference)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <complex>
#include <random>
#include <algorithm>

static const int SR = 48000, BLOCK = 256;
static std::mt19937 rng(12345);
static float frand() { return std::uniform_real_distribution<float>(-1.f, 1.f)(rng); }

// ---- a bank of decaying rings (complex rotation per sample; coefficients refreshed every 32 samples for glide / wander)
struct Rings {
    std::vector<float> re, im, cr, ci, f0, dec;
    int n = 0;
    void init(int count, float fmin, float fmax, float t60min, float t60max) {
        n = count; re.resize(n); im.resize(n); cr.resize(n); ci.resize(n); f0.resize(n); dec.resize(n);
        for (int k = 0; k < n; ++k) {
            f0[k] = fmin * std::pow(fmax / fmin, (k + 0.5f) / n);
            float t60 = t60min + (t60max - t60min) * (0.5f + 0.5f * frand());
            dec[k] = std::exp(-6.9078f / (t60 * SR));
            re[k] = 0.01f * frand(); im[k] = 0.01f * frand();
        }
        set_pitch(1.f);
    }
    void set_pitch(float ratio) {
        for (int k = 0; k < n; ++k) {
            float w = 2.f * 3.14159265f * f0[k] * ratio / SR;
            cr[k] = dec[k] * std::cos(w); ci[k] = dec[k] * std::sin(w);
        }
    }
    // adds the rings' output into out[0..len)
    void run(float* out, int len) {
        for (int i = 0; i < len; ++i) {
            float s = 0.f;
            for (int k = 0; k < n; ++k) {               // (vectorises: independent rings)
                float r = re[k] * cr[k] - im[k] * ci[k];
                float m = re[k] * ci[k] + im[k] * cr[k];
                re[k] = r; im[k] = m; s += r;
            }
            out[i] += s;
        }
    }
};

// ---- noise tables: each sound's fixed noise colour prepared once at load, played back with an envelope
struct NoiseTable {
    std::vector<float> d;
    void init(int seconds) { d.resize(seconds * SR); for (auto& x : d) x = frand(); }
};
static NoiseTable g_noise;   // (one 4 s table per band in the real engine; one shared here - same work per sample)

struct Env {          // an envelope at 1 ms steps, read with linear interpolation (as the fitted envelopes are stored)
    std::vector<float> v;
    void init(float secs, float t60) { int n = int(secs * 1000); v.resize(n); for (int i = 0; i < n; ++i) v[i] = std::exp(-6.9078f * i / 1000.f / t60); }
    inline float at(double t) const { double x = t * 1000.0; int i = int(x); if (i >= int(v.size()) - 1) return 0.f; float a = float(x - i); return v[i] * (1 - a) + v[i + 1] * a; }
};

struct DrumVoice {      // one stroke: ~75 rings + wire / buzz noise with its envelope and pulse
    Rings rings; Env wireEnv; double t = 0; size_t noisePos = 0; bool glide = false; bool active = false;
    void start(bool g) {
        rings.init(75, 60.f, 9000.f, 0.05f, 1.2f); wireEnv.init(1.0f, 0.15f); t = 0; glide = g; active = true;
        noisePos = rng() % (g_noise.d.size() - SR);
    }
    void run(float* out, int len) {
        if (!active) return;
        for (int s = 0; s < len; s += 32) {
            int L = std::min(32, len - s);
            if (glide) rings.set_pitch(1.f + 0.3f * std::exp(-float(t) / 0.08f));
            rings.run(out + s, L);
            for (int i = 0; i < L; ++i) {        // wires: table noise x envelope x a small pulse
                float e = wireEnv.at(t + double(i) / SR);
                out[s + i] += 0.1f * e * g_noise.d[noisePos++] * (1.f + 0.3f * std::sin(float(t) * 900.f));
                if (noisePos >= g_noise.d.size()) noisePos = 0;
            }
            t += double(L) / SR;
        }
        if (t > 1.2) active = false;          // (rings ~60 dB down: voice freed)
    }
};

struct Cymbal {         // one cymbal: ~37 notes (envelopes at 10 ms, pitch wander) + 16-band wash from noise tables
    Rings notes; std::vector<Env> bandEnv; std::vector<size_t> pos; Env noteEnv; double t = 0; float wander = 0;
    void init() {
        notes.init(37, 200.f, 12000.f, 2.f, 6.f); bandEnv.resize(16); pos.resize(16);
        for (int b = 0; b < 16; ++b) { bandEnv[b].init(7.f, 2.f + 0.2f * b); pos[b] = rng() % (g_noise.d.size() - SR); }
        noteEnv.init(7.f, 3.f);
    }
    void run(float* out, int len) {
        for (int s = 0; s < len; s += 32) {
            int L = std::min(32, len - s);
            wander = 0.999f * wander + 0.001f * frand(); notes.set_pitch(1.f + 2e-4f * wander);
            notes.run(out + s, L);
            for (int i = 0; i < L; ++i) {
                double tt = t + double(i) / SR; float w = 0.f;
                for (int b = 0; b < 16; ++b) { w += bandEnv[b].at(tt) * g_noise.d[pos[b]]; if (++pos[b] >= g_noise.d.size()) pos[b] = 0; }
                out[s + i] += 0.05f * w * noteEnv.at(tt);
            }
            t += double(L) / SR; if (t > 6.5) t = 0.0;    // (kept ringing for the whole test)
        }
    }
};

// ---- overheads: each drum's close sound convolved with its measured 0.6 s stereo response (uniform partitioned FFT)
struct FFT {      // plain radix-2 complex FFT (the plugin would use JUCE's / PFFFT - this is slower, so the test is safe)
    int n; std::vector<std::complex<float>> tw;
    explicit FFT(int N) : n(N), tw(N / 2) { for (int k = 0; k < N / 2; ++k) tw[k] = std::polar(1.f, -2.f * 3.14159265f * k / N); }
    void run(std::vector<std::complex<float>>& a, bool inv) const {
        for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
        for (int len = 2; len <= n; len <<= 1) {
            int step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < len / 2; ++k) {
                    auto w = inv ? std::conj(tw[k * step]) : tw[k * step];
                    auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v;
                }
        }
    }
};
struct Convolver {
    int P; FFT fft{2 * BLOCK}; std::vector<std::vector<std::complex<float>>> H, X; int head = 0;
    std::vector<float> overlap;
    explicit Convolver(float irSeconds) {
        P = int(irSeconds * SR / BLOCK) + 1; H.assign(P, std::vector<std::complex<float>>(2 * BLOCK));
        X.assign(P, std::vector<std::complex<float>>(2 * BLOCK)); overlap.assign(BLOCK, 0.f);
        for (int p = 0; p < P; ++p) { std::vector<std::complex<float>> h(2 * BLOCK); for (int i = 0; i < BLOCK; ++i) h[i] = 0.01f * frand(); fft.run(h, false); H[p] = h; }
    }
    void process(const float* in, float* out) {
        std::vector<std::complex<float>> x(2 * BLOCK); for (int i = 0; i < BLOCK; ++i) x[i] = in[i];
        fft.run(x, false); X[head] = x;
        std::vector<std::complex<float>> acc(2 * BLOCK);
        for (int p = 0; p < P; ++p) { auto& Xp = X[(head - p + P) % P]; auto& Hp = H[p]; for (int k = 0; k < 2 * BLOCK; ++k) acc[k] += Xp[k] * Hp[k]; }
        fft.run(acc, true);
        for (int i = 0; i < BLOCK; ++i) { out[i] += acc[i].real() / (2 * BLOCK) + overlap[i]; overlap[i] = acc[i + BLOCK].real() / (2 * BLOCK); }
        head = (head + 1) % P;
    }
};

int main(int argc, char** argv) {
    double seconds = argc > 1 ? std::atof(argv[1]) : 10.0;
    g_noise.init(4);
    // the passage's voices: kick double-pedal 16ths at 200 bpm (13 strokes/s, ~1 s each -> up to 14 at once);
    // snare roll (8/s); tom fills with glide (8/s); hats (8ths, short); all six big cymbals ringing throughout
    struct Lane { const char* name; double rate; bool glide; int maxVoices; std::vector<DrumVoice> v; double next = 0; };
    std::vector<Lane> lanes = { {"kick", 200.0 / 60 * 4, false, 16, {}}, {"snare", 8.0, false, 12, {}}, {"toms", 8.0, true, 12, {}}, {"hats", 4.0, false, 4, {}} };
    for (auto& l : lanes) l.v.resize(l.maxVoices);
    std::vector<Cymbal> cym(6); for (auto& c : cym) c.init();
    std::vector<Convolver> oh; for (int i = 0; i < 6 * 2; ++i) oh.emplace_back(0.6f);   // 6 drums x left/right
    std::vector<float> close(BLOCK), mixL(BLOCK), mixR(BLOCK);
    int blocks = int(seconds * SR / BLOCK); double t = 0; int peakVoices = 0; double worstBlock = 0; std::vector<double> blockMsAll;
    double tDrums = 0, tOH = 0, tCym = 0; using clk = std::chrono::high_resolution_clock;
    auto ms_since = [](clk::time_point a) { return std::chrono::duration<double>(clk::now() - a).count(); };
    auto t0 = std::chrono::high_resolution_clock::now();
    for (int b = 0; b < blocks; ++b) {
        auto b0 = std::chrono::high_resolution_clock::now();
        std::fill(mixL.begin(), mixL.end(), 0.f); std::fill(mixR.begin(), mixR.end(), 0.f);
        int act = 0;
        for (size_t li = 0; li < lanes.size(); ++li) {
            auto& l = lanes[li];
            while (l.next <= t) { auto it = std::find_if(l.v.begin(), l.v.end(), [](DrumVoice& d) { return !d.active; }); if (it == l.v.end()) it = l.v.begin(); it->start(l.glide); l.next += 1.0 / l.rate; }
            std::fill(close.begin(), close.end(), 0.f);
            auto a0 = clk::now();
            for (auto& v : l.v) { if (v.active) ++act; v.run(close.data(), BLOCK); }
            tDrums += ms_since(a0);
            for (int i = 0; i < BLOCK; ++i) { mixL[i] += close[i]; mixR[i] += close[i]; }
            auto a1 = clk::now();
            if (li < 3) { oh[li * 2].process(close.data(), mixL.data()); oh[li * 2 + 1].process(close.data(), mixR.data()); }
            tOH += ms_since(a1);
        }
        auto a2 = clk::now();
        for (int k = 3; k < 6; ++k) { oh[k * 2].process(close.data(), mixL.data()); oh[k * 2 + 1].process(close.data(), mixR.data()); }  // (the other drums' overheads)
        tOH += ms_since(a2); auto a3 = clk::now();
        for (auto& c : cym) { std::fill(close.begin(), close.end(), 0.f); c.run(close.data(), BLOCK); for (int i = 0; i < BLOCK; ++i) { mixL[i] += close[i]; mixR[i] += close[i]; } }
        tCym += ms_since(a3);
        peakVoices = std::max(peakVoices, act);
        t += double(BLOCK) / SR;
        double ms = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - b0).count();
        worstBlock = std::max(worstBlock, ms); blockMsAll.push_back(ms);
    }
    double el = std::chrono::duration<double>(std::chrono::high_resolution_clock::now() - t0).count();
    double blockMs = 1000.0 * BLOCK / SR;
    std::printf("\nAardvark modelled kit - speed test (one CPU core)\n");
    std::printf("  %.0f s of the brutal passage computed in %.2f s\n", seconds, el);
    std::printf("  CPU use: %.0f%% of one core  (worst single block %.0f%% of its %.1f ms)\n", 100.0 * el / seconds, 100.0 * worstBlock / blockMs, blockMs);
    std::sort(blockMsAll.begin(), blockMsAll.end());
    std::printf("  blocks over their time budget: %d of %d; 99.9%% of blocks within %.0f%% of budget\n", int(std::count_if(blockMsAll.begin(), blockMsAll.end(), [&](double m) { return m > blockMs; })), int(blockMsAll.size()), 100.0 * blockMsAll[size_t(0.999 * (blockMsAll.size() - 1))] / blockMs);
    std::printf("  most drum strokes sounding at once: %d, plus 6 cymbals and 12 overhead convolutions\n", peakVoices);
    std::printf("  of which: drum strokes %.0f%%, overheads %.0f%%, cymbals %.0f%% (of one core)\n", 100 * tDrums / seconds, 100 * tOH / seconds, 100 * tCym / seconds);
    double use = 100.0 * el / seconds;
    std::printf("\n  VERDICT: %s\n", use < 25 ? "comfortable - the kit fits easily, with plenty left for the DAW and effects"
                                     : use < 50 ? "workable - fits, but the effects and the DAW will need the rest of the core"
                                                : "too heavy as it stands - the engine needs slimming before the plugin");
    std::printf("  (checksum %.3f)\n\n", mixL[7] + mixR[3]);
    if (argc <= 1) { std::printf("Press Enter to close..."); std::getchar(); }   // (double-clicked: keep the window open)
    return 0;
}
