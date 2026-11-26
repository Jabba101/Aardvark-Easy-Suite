// The overheads for the modelled drums (25 Nov 2026), as DevTools/SnareModel/ohmodel.py:
//   each drum's close sound (the strokes as modelled, before the mixer) through its measured close -> overhead
//   stereo response (ohresp: 0.6 s, with 'pre' samples before the arrival), plus the overheads' noise layer for the
//   stroke's strength and side (ohwash: hat-format washes, played by the cymbal engine), scaled like the stroke.
// The response starts 'pre' samples (5 ms) before the close sound's arrival, and the convolution works in blocks, so
// the overheads come out LATENCY samples late: the plugin delays everything else to match and tells the host.
#pragma once
#include "CymEngine.h"
#include "pffft.h"

namespace kit {

// uniform partitioned FFT convolution, one input -> two outputs (L, R), with a `block`-sample input/output FIFO
struct UniformConvolver {
    int BLOCK = 128, N = 256;
    int P = 0, head = 0, fill = 0, idleBlocks = 0; PFFFT_Setup* setup = nullptr;
    float *work = nullptr, *xin = nullptr, *acc = nullptr, *tmp = nullptr;
    std::vector<float*> HL, HR, X; std::vector<float> ovL, ovR, inBuf, outL, outR;   // outL/R: the block being read out

    UniformConvolver() = default;
    UniformConvolver(const UniformConvolver&) = delete;
    ~UniformConvolver() { release(); }
    void release() {
        for (auto* p : HL) pffft_aligned_free(p); for (auto* p : HR) pffft_aligned_free(p); for (auto* p : X) pffft_aligned_free(p);
        HL.clear(); HR.clear(); X.clear();
        for (float* p : {work, xin, acc, tmp}) if (p) pffft_aligned_free(p);
        work = xin = acc = tmp = nullptr;
        if (setup) pffft_destroy_setup(setup); setup = nullptr;
    }
    float* A() { float* p = (float*)pffft_aligned_malloc(N * sizeof(float)); std::fill(p, p + N, 0.f); return p; }
    void init(const float* irL, const float* irR, int len, int block) {
        release();
        BLOCK = block; N = 2 * block;
        P = std::max(1, (len + BLOCK - 1) / BLOCK); setup = pffft_new_setup(N, PFFFT_REAL);
        work = A(); xin = A(); acc = A(); tmp = A();
        for (int p = 0; p < P; ++p) {
            for (int side = 0; side < 2; ++side) {
                const float* ir = side ? irR : irL; float* h = A();
                std::fill(tmp, tmp + N, 0.f); for (int i = 0; i < BLOCK && p * BLOCK + i < len; ++i) tmp[i] = ir[p * BLOCK + i];
                pffft_transform(setup, tmp, h, work, PFFFT_FORWARD); (side ? HR : HL).push_back(h);
            }
            X.push_back(A());
        }
        ovL.assign(BLOCK, 0.f); ovR.assign(BLOCK, 0.f); inBuf.assign(BLOCK, 0.f); outL.assign(BLOCK, 0.f); outR.assign(BLOCK, 0.f);
        fill = 0; head = 0; idleBlocks = P + 1;
    }
    // in: n samples; adds n samples of output (BLOCK samples late) into L, R
    void process(const float* in, float* L, float* R, int n, float gain) {
        for (int i = 0; i < n; ) {
            int k = std::min(n - i, BLOCK - fill);
            for (int j = 0; j < k; ++j) { inBuf[size_t(fill + j)] = in[i + j]; L[i + j] += outL[size_t(fill + j)] * gain; R[i + j] += outR[size_t(fill + j)] * gain; }
            fill += k; i += k;
            if (fill == BLOCK) { runBlock(); fill = 0; }
        }
    }
    void runBlock() {
        bool silent = true; for (float x : inBuf) if (x != 0.f) { silent = false; break; }
        if (silent) {
            // (once the input has been silent for longer than the response, everything left is zero: skip the work)
            if (idleBlocks > P) { std::fill(outL.begin(), outL.end(), 0.f); std::fill(outR.begin(), outR.end(), 0.f); return; }
            ++idleBlocks;
        } else idleBlocks = 0;
        std::copy(inBuf.begin(), inBuf.end(), xin); std::fill(xin + BLOCK, xin + N, 0.f);
        pffft_transform(setup, xin, X[size_t(head)], work, PFFFT_FORWARD);
        for (int side = 0; side < 2; ++side) {
            auto& H = side ? HR : HL; auto& ov = side ? ovR : ovL; auto& out = side ? outR : outL;
            std::fill(acc, acc + N, 0.f);
            for (int p = 0; p < P; ++p) pffft_zconvolve_accumulate(setup, X[size_t((head - p + P) % P)], H[size_t(p)], acc, 1.f / N);
            pffft_transform(setup, acc, tmp, work, PFFFT_BACKWARD);
            for (int i = 0; i < BLOCK; ++i) { out[size_t(i)] = tmp[i] + ov[size_t(i)]; ov[size_t(i)] = tmp[i + BLOCK]; }
        }
        head = (head + 1) % P;
        if (idleBlocks > P) { for (auto* x : X) std::fill(x, x + N, 0.f); std::fill(ovL.begin(), ovL.end(), 0.f); std::fill(ovR.begin(), ovR.end(), 0.f); }
    }
};

// 0.6.2: two stages, same result. The response's start goes through 128-sample blocks (quick to react: this is what
// sets the delay), its long tail through 1024-sample blocks (8x fewer, far cheaper per sample). The tail stage's own
// FIFO delay (1024) stands in for where the tail starts, less the head's 128: so the tail takes the response from
// sample 1024 - 128 = 896 on, and the two add up to exactly the single-stage result, still 128 samples late.
struct StereoConvolver {
    static constexpr int BLOCK = 128, TAIL_BLOCK = 1024, SPLIT = TAIL_BLOCK - BLOCK;
    UniformConvolver head, tail; bool hasTail = false;
    void init(const float* irL, const float* irR, int len) {
        head.init(irL, irR, std::min(len, SPLIT), BLOCK);
        hasTail = len > SPLIT;
        if (hasTail) tail.init(irL + SPLIT, irR + SPLIT, len - SPLIT, TAIL_BLOCK);
    }
    void process(const float* in, float* L, float* R, int n, float gain) {
        head.process(in, L, R, n, gain);
        if (hasTail) tail.process(in, L, R, n, gain);
    }
};

struct OhDrum {
    std::string name; int pre = 0; StereoConvolver conv;
    // The response starts 'pre' samples before the arrival, so a stroke's first samples already make sound up to pre
    // samples BEFORE its onset. The Python model (ohresp.apply) has none of that: each stroke's overheads start at
    // its onset. So each new stroke's early part is worked out ahead (its first pre samples through the response's
    // first pre samples) and taken off again as it comes out of the convolver.
    std::vector<float> h0[2];                             // the response's first pre samples, L / R
    static constexpr int CORR = 4096;                     // (a ring, by engine time)
    std::vector<float> corr[2] = {std::vector<float>(CORR, 0.f), std::vector<float>(CORR, 0.f)};
    // x0: the new stroke's first pre samples (unscaled, as fed to the convolver); t0: its onset in engine samples
    void anticipate(const float* x0, int64_t t0) {
        for (int side = 0; side < 2; ++side) {
            const auto& h = h0[side]; auto& c = corr[side];
            for (int k = 0; k < pre; ++k) {
                double a = 0; for (int m = 0; m <= k; ++m) a += double(x0[m]) * h[size_t(k - m)];
                c[size_t((t0 + StereoConvolver::BLOCK + k) & (CORR - 1))] -= float(a);   // (raw output k comes out BLOCK late)
            }
        }
    }
    // adds the pending corrections for engine samples [t, t + n) into L, R (and clears them)
    void applyCorrections(int64_t t, float* L, float* R, int n, float gain) {
        for (int i = 0; i < n; ++i) {
            size_t q = size_t((t + i) & (CORR - 1));
            L[i] += corr[0][q] * gain; R[i] += corr[1][q] * gain; corr[0][q] = corr[1][q] = 0.f;
        }
    }
    Cymbal* noise[2] = {nullptr, nullptr};               // the noise layer, L and R (a fit per strength layer)
    std::vector<std::vector<float>> tables;               // their shared noise tables (one set per drum: 1 s per band)
};

struct Overheads {
    Cymbals noise; std::map<std::string, std::unique_ptr<OhDrum>> drums; int pre = 240;
    bool muteConv = false, muteNoise = false;            // (for the checker: one part at a time)
    int latency() const { return pre + StereoConvolver::BLOCK; }

    // ohdata.txt (text) + ohir.bin (float32: per drum, in the IR lines' order, L then R)
    bool load(std::istream& txt, const char* ir, size_t irBytes) {
        std::vector<std::string> other;
        if (!noise.load(txt, false, &other)) return false;
        size_t off = 0;
        for (auto& line : other) {
            std::istringstream is(line); std::string key, name; int n = 0, pr = 0; is >> key; if (key != "IR") continue;
            is >> name >> n >> pr; if ((off + 2 * size_t(n)) * 4 > irBytes) return false;
            std::vector<float> L(static_cast<size_t>(n), 0.f), R(static_cast<size_t>(n), 0.f);
            std::memcpy(L.data(), ir + off * 4, size_t(n) * 4); std::memcpy(R.data(), ir + (off + size_t(n)) * 4, size_t(n) * 4); off += 2 * size_t(n);
            auto d = std::make_unique<OhDrum>(); d->name = name; d->pre = pr; pre = pr;
            d->conv.init(L.data(), R.data(), n);
            d->h0[0].assign(L.begin(), L.begin() + std::min(pr, n)); d->h0[1].assign(R.begin(), R.begin() + std::min(pr, n));
            for (int s = 0; s < 2; ++s) { auto it = noise.all.find("ohn_" + name + (s ? "_R" : "_L")); if (it != noise.all.end()) d->noise[s] = &it->second; }
            drums[name] = std::move(d);
        }
        // the noise tables: one set per drum, in the average colour of its fits (L and R, every strength), 1 s long -
        // L and R read them at positions half a second apart, so the two sides stay independent
        std::mt19937 rng(4242);
        for (auto& kv : drums) {
            OhDrum& d = *kv.second; if (!d.noise[0] || d.noise[0]->fits.empty()) continue;
            const CymFit& F0 = d.noise[0]->fits[0];
            std::vector<float> colour(F0.colour.size(), 0.f); int cnt = 0;
            for (auto* c : d.noise) if (c) for (auto& F : c->fits) { for (size_t k = 0; k < colour.size() && k < F.colour.size(); ++k) colour[k] += F.colour[k] * F.colour[k]; ++cnt; }
            for (auto& x : colour) x = std::sqrt(x / std::max(cnt, 1));
            std::vector<const std::vector<double>*> sos; for (auto& b : F0.bands) sos.push_back(&b.sos);
            d.tables = makeWashTables(colour, sos, 1.0, rng);
            for (int s = 0; s < 2; ++s) if (d.noise[s]) {
                for (auto& F : d.noise[s]->fits) for (size_t k = 0; k < F.bands.size() && k < d.tables.size(); ++k) F.bands[k].shared = &d.tables[k];
                auto& tabPos = d.noise[s]->bandPosTab; tabPos.clear();
                d.noise[s]->bandPos(d.noise[s]->fits[0], 0);
                for (auto& v : tabPos) for (auto& x : v) x = s ? size_t(SR / 2) : 0;
            }
        }
        return !drums.empty();
    }

    // a stroke on a drum: its strength layer's noise layer, at the stroke's level (gain = the layer's remaining level step)
    void hit(const std::string& drum, const std::string& layer, float gain) {
        auto it = drums.find(drum); if (it == drums.end()) return;
        if (muteNoise) return;
        for (auto* c : it->second->noise) if (c) if (const CymFit* F = c->fit(layer)) c->hit(F, 0.8f, 0.f, false, false, 20.f * std::log10(std::max(gain, 1e-6f)));
    }
};

} // namespace kit
