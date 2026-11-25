// Command-line checker for the live cymbal / hi-hat engine.
//   cymrender cymdata.txt <cymbal> <events> <seed> <out.wav> <seconds> [stickDb]
//   events: fit:time:velocity[:open|:choke],...   e.g. RideMTip:0:0.8,RideMBell:0.5:0.8   (HatOpen:0:0.8:open,HatFoot:0.3:0.8:choke)
#include "../../Effects/Kit/CymEngine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xmmintrin.h>
struct Ev { std::string fit; double t; float v; bool open, choke; };
int main(int argc, char** argv) {
    _mm_setcsr(_mm_getcsr() | 0x8040);
    if (argc < 7) { std::printf("usage: cymrender cymdata.txt cymbal events seed out.wav seconds [stickDb]\n"); return 1; }
    kit::Cymbals cs; if (!cs.load(argv[1])) { std::printf("can't read %s\n", argv[1]); return 1; }
    kit::Cymbal& c = cs.all[argv[2]]; c.rng.seed(std::atoi(argv[4]));
    if (const char* m = std::getenv("KIT_MUTE")) { std::string ms = m; c.muteWash = ms.find("wash") != std::string::npos; c.muteNotes = ms.find("notes") != std::string::npos; c.muteStick = ms.find("stick") != std::string::npos; }
    std::vector<Ev> ev; std::string s = argv[3]; size_t p = 0;
    while (p < s.size()) { size_t q = s.find(',', p); if (q == std::string::npos) q = s.size(); std::string e = s.substr(p, q - p); p = q + 1;
        Ev x; size_t a = e.find(':'), b = e.find(':', a + 1), d = e.find(':', b + 1); x.fit = e.substr(0, a); x.t = std::atof(e.substr(a + 1, b - a - 1).c_str());
        x.v = float(std::atof(e.substr(b + 1, d == std::string::npos ? std::string::npos : d - b - 1).c_str())); std::string flag = d == std::string::npos ? "" : e.substr(d + 1);
        x.open = flag == "open"; x.choke = flag == "choke"; ev.push_back(x); }
    float stick = argc > 7 ? float(std::atof(argv[7])) : 0.f;
    size_t n = size_t(std::atof(argv[6]) * kit::SR); std::vector<float> out(n, 0.f); size_t i = 0, k = 0;
    while (i < n) {
        size_t next = n; if (k < ev.size()) next = std::min(n, size_t(ev[k].t * kit::SR));
        while (k < ev.size() && size_t(ev[k].t * kit::SR) <= i) { auto* F = c.fit(ev[k].fit); if (F) c.hit(F, ev[k].v, stick, ev[k].open, ev[k].choke); ++k; next = k < ev.size() ? std::min(n, size_t(ev[k].t * kit::SR)) : n; }
        size_t len = std::min<size_t>(next - i, 256); if (len == 0) len = std::min<size_t>(256, n - i);
        c.render(out.data() + i, int(len)); i += len;
    }
    FILE* f = std::fopen(argv[5], "wb"); int nn = int(n), sr = kit::SR, br = sr * 4; short fmt = 3, ch = 1, ba = 4, bits = 32; int sz = 36 + nn * 4, fsz = 16, dsz = nn * 4;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fsz, 4, 1, f); std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&ba, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&dsz, 4, 1, f); std::fwrite(out.data(), 4, nn, f); std::fclose(f);
    return 0;
}
