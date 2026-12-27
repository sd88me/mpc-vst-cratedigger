// Developer tool: analyse a record decoded to raw mono float at 11025 Hz and print the tempo, key and the eight pads.
//   ffmpeg -i song.opus -ac 1 -ar 11025 -f f32le song.f32 && build/test/analyze_cli song.f32 [seed]
#include "../src/sample/analysis.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <cstdlib>
#include <vector>
static void peak_memory()   // the process's peak resident memory (Linux)
{
    std::ifstream f("/proc/self/status");
    std::string l;
    while (std::getline(f, l)) if (l.compare(0, 6, "VmHWM:") == 0) std::printf("peak memory:%s\n", l.c_str() + 6);
}
int main(int argc, char **argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: analyze_cli <mono f32le at 11025 Hz> [seed]\n"); return 2; }
    FILE *f = std::fopen(argv[1], "rb");
    if (!f) { std::perror(argv[1]); return 1; }
    std::vector<float> s;
    float buf[4096];
    size_t n;
    while ((n = std::fread(buf, sizeof(float), 4096, f)) > 0) s.insert(s.end(), buf, buf + n);
    std::fclose(f);
    const auto t0 = std::chrono::steady_clock::now();
    cd::Analysis a = cd::analyze(s.data(), s.size(), 11025.0);
    cd::PadOptions o;
    if (argc > 2) o.seed = (uint32_t)std::atoi(argv[2]);
    std::vector<cd::Pad> pads = cd::pick_pads(a, o);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%.1f s in %.0f ms: %.2f bpm (conf %.2f), %zu bars, key %s (conf %.2f), tuning %+.0f c\n", a.duration, ms, a.bpm, a.bpm_conf,
                a.bars.size(), cd::key_name(a.key).c_str(), a.key_conf, a.tuning_cents);
    for (size_t i = 0; i < pads.size(); ++i)
    {
        const cd::Pad &p = pads[i];
        std::printf("  pad %zu %-8s %d:%04.1f-%d:%04.1f  bars %3d+%d  %-4s%s\n", i + 1, cd::role_name(p.role), (int)p.start / 60, p.start - 60 * (int)(p.start / 60),
                    (int)p.end / 60, p.end - 60 * (int)(p.end / 60), p.bar, p.bars, cd::key_name(p.key).c_str(), p.mod == cd::MOD_REVERSE ? " reversed" : p.mod == cd::MOD_SLOW ? " slowed" : "");
    }
    peak_memory();
    return 0;
}
