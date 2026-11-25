// Command-line checker for the live drum engine: renders one stroke to a WAV, to compare with the Python model.
//   kitrender kitdata.txt <drum> <layer|velocity> <seed> <out.wav> [vary]
//   (layer name: that layer at its own level, no variation - as snare.render(layer, 0.8, human={}); a number 0-1:
//    the velocity picks the layer as the plugin will; 'vary' adds a stroke's measured variation)
#include "../../Effects/Kit/KitEngine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xmmintrin.h>

static void writeWav(const char* path, const std::vector<float>& x) {
    FILE* f = std::fopen(path, "wb"); int n = int(x.size()), sr = kit::SR, br = sr * 4; short fmt = 3, ch = 1, ba = 4, bits = 32;
    int sz = 36 + n * 4, fsz = 16, dsz = n * 4;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fsz, 4, 1, f);
    std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&ba, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&dsz, 4, 1, f); std::fwrite(x.data(), 4, n, f); std::fclose(f);
}

int main(int argc, char** argv) {
    _mm_setcsr(_mm_getcsr() | 0x8040);   // (denormals off, as in the plugin)
    if (argc < 6) { std::printf("usage: kitrender kitdata.txt drum layer|velocity seed out.wav [vary]\n"); return 1; }
    kit::Kit k; if (!k.load(argv[1])) { std::printf("can't read %s\n", argv[1]); return 1; }
    auto it = k.drums.find(argv[2]); if (it == k.drums.end()) { std::printf("no drum %s\n", argv[2]); return 1; }
    const kit::Drum& d = it->second; std::mt19937 rng(std::atoi(argv[4]));
    const kit::Layer* L = nullptr; float gain = 1.f;
    char* end; float v = std::strtof(argv[3], &end);
    if (*end == 0) L = k.pick(d, v, gain); else for (auto& l : d.layers) if (l.name == argv[3]) L = &l;
    if (!L) { std::printf("no layer %s\n", argv[3]); return 1; }
    kit::Human h; if (argc > 6 && std::strcmp(argv[6], "vary") == 0) h = kit::drawHuman(*L, rng);
    kit::DrumVoice voice; voice.start(*L, gain, h, rng);
    std::vector<float> out(size_t(1.9 * kit::SR), 0.f);
    for (size_t i = 0; i < out.size(); i += 256) voice.render(out.data() + i, int(std::min<size_t>(256, out.size() - i)));
    writeWav(argv[5], out);
    std::printf("%s %s: layer %s, gain %.3f\n", argv[2], argv[3], L->name.c_str(), gain);
    return 0;
}
