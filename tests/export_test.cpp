// Offline test of src/sample/export.cpp: the WAV's chunks (order, even sizes, tempo, key, loop), the drum program's text, the edge
// tidying and names. Writes into the folder given as argv[1] (default build/test/export) so tools can inspect the files. Prints OK.
#include "../src/sample/export.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

static std::vector<uint8_t> slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}
static uint32_t rd32(const std::vector<uint8_t> &b, size_t o) { return b[o] | b[o + 1] << 8 | b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; }
static uint16_t rd16(const std::vector<uint8_t> &b, size_t o) { return (uint16_t)(b[o] | b[o + 1] << 8); }

struct Chunk { std::string id; size_t at, size; };
static std::vector<Chunk> chunks(const std::vector<uint8_t> &b)
{
    std::vector<Chunk> out;
    size_t o = 12;
    while (o + 8 <= b.size())
    {
        Chunk c{std::string((const char *)&b[o], 4), o + 8, rd32(b, o + 4)};
        out.push_back(c);
        o += 8 + c.size + (c.size & 1);
    }
    return out;
}

int main(int argc, char **argv)
{
    const std::string dir = argc > 1 ? argv[1] : "build/test/export";
    mkdir(dir.c_str(), 0755);
    const int sr = 44100;
    const size_t n = (size_t)sr * 2 + 1;   // odd, 2 s, stereo
    std::vector<float> f(n * 2);
    for (size_t i = 0; i < n; ++i) { f[i * 2] = 0.5f * (float)std::sin(i * 0.05); f[i * 2 + 1] = -f[i * 2]; }

    {   // 16-bit, 94 bpm, A minor, 4 bars, looping
        cd::WavInfo w;
        w.bpm = 94.0; w.key = 21; w.bars = 4;
        std::string err;
        CHECK(cd::write_wav(dir + "/loop16.wav", f.data(), n, w, &err), "write: %s", err.c_str());
        const auto b = slurp(dir + "/loop16.wav");
        CHECK(b.size() > 44 && std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(&b[8], "WAVE", 4) == 0, "header");
        CHECK(rd32(b, 4) == b.size() - 8, "RIFF size %u, file %zu", rd32(b, 4), b.size());
        const auto cs = chunks(b);
        std::string order;
        for (const Chunk &c : cs) order += c.id + "|";
        CHECK(order == "fmt |atem|smpl|meta|data|", "chunk order %s", order.c_str());
        for (const Chunk &c : cs) if (c.id != "data") CHECK(c.size % 2 == 0, "%s size %zu is odd", c.id.c_str(), c.size);
        for (const Chunk &c : cs)
        {
            if (c.id == "fmt ") CHECK(c.size == 16 && rd16(b, c.at) == 1 && rd16(b, c.at + 2) == 2 && rd32(b, c.at + 4) == 44100 && rd16(b, c.at + 14) == 16, "fmt");
            if (c.id == "meta") CHECK(c.size == 4 && rd32(b, c.at) == 94000, "meta tempo %u", rd32(b, c.at));
            if (c.id == "smpl")
            {
                CHECK(c.size == 94, "smpl size %zu", c.size);
                CHECK(rd32(b, c.at) == 0x01000047u && rd32(b, c.at + 4) == 0x5E && rd32(b, c.at + 28) == 1, "smpl header");
                CHECK(rd32(b, c.at + 36 + 12) == n - 1, "loop end %u", rd32(b, c.at + 36 + 12));
                const size_t ak = c.at + 36 + 24;
                CHECK(b[ak] == 3 && b[ak + 2] == 60 && rd16(b, ak + 6) == 2, "akai extension");
                CHECK((rd16(b, ak + 14) | (uint32_t)rd16(b, ak + 16) << 16) == n - 1, "playto");
            }
            if (c.id == "atem")
            {
                const std::string js((const char *)&b[c.at], c.size);
                CHECK(js.find("\"note\": \"A\"") != std::string::npos && js.find("\"scale\": \"Natural Minor\"") != std::string::npos, "atem key");
                CHECK(js.find("\"numBars\": 4") != std::string::npos && js.find("\"version\": 1") < js.find("\"value0\""), "atem bars / order");
            }
            if (c.id == "data") CHECK(c.size == n * 4, "data size %zu", c.size);
        }
    }
    {   // 24-bit, no tempo, no key, Bb major spelled with a sharp, one-shot
        cd::WavInfo w;
        w.bits = 24; w.loop = false; w.key = -1;
        CHECK(cd::write_wav(dir + "/shot24.wav", f.data(), n, w), "write 24");
        const auto b = slurp(dir + "/shot24.wav");
        std::string order;
        for (const Chunk &c : chunks(b)) order += c.id + "|";
        CHECK(order == "fmt |atem|smpl|data|", "no meta without a tempo: %s", order.c_str());
        CHECK(b.size() % 2 == 0, "padded to even");
        const std::string all(b.begin(), b.end());
        CHECK(all.find("value1") == std::string::npos, "no key object without a key");
        std::string note, scale;
        cd::atem_key(10, note, scale);
        CHECK(note == "A#" && scale == "Major", "Bb is A# Major, got %s %s", note.c_str(), scale.c_str());
        cd::WavInfo k;
        k.key = 10; k.bpm = 120.5;
        CHECK(cd::write_wav(dir + "/bb.wav", f.data(), n, k), "write bb");
    }
    {   // the drum program
        CHECK(cd::write_xpm(dir + "/kit.xpm", "Dig & Flip <1>", {"P1 Loop", "", "P3 Break"}), "write xpm");
        const auto b = slurp(dir + "/kit.xpm");
        const std::string x(b.begin(), b.end());
        CHECK(!x.empty() && x[0] == '<', "starts with <");
        CHECK(x.find("\n    <ProgramName>Dig &amp; Flip &lt;1&gt;</ProgramName>\n") != std::string::npos, "program name line");
        CHECK(x.find("<Program type=\"Drum\">") != std::string::npos, "program type");
        CHECK(x.find("<Instrument number=\"1\">") != std::string::npos && x.find("<Instrument number=\"2\">") == std::string::npos
              && x.find("<Instrument number=\"3\">") != std::string::npos, "pads 1 and 3 only");
        CHECK(x.find("<SampleName>P1 Loop</SampleName>") < x.find("<SampleFile>"), "name before file");
    }
    {   // edges: the start moves to a zero crossing, then fades
        std::vector<float> g(4410 * 2);
        for (size_t i = 0; i < 4410; ++i) g[i * 2] = g[i * 2 + 1] = (float)std::sin(0.3 + i * 0.2);
        const size_t drop = cd::tidy_edges(g, 2, sr);
        CHECK(drop > 0 && drop < 44, "dropped %zu", drop);
        CHECK(std::fabs(g[0]) < 1e-6f && std::fabs(g[g.size() - 1]) < 1e-6f, "faded ends");
    }
    CHECK(cd::safe_name("Sly & the Family Stone / Thank You (Falettinme)", 24) == "Sly the Family Stone Tha", "safe_name: '%s'",
          cd::safe_name("Sly & the Family Stone / Thank You (Falettinme)", 24).c_str());
    CHECK(cd::safe_name("  ??  ", 10).empty(), "safe_name of nothing");
    CHECK(cd::safe_name("P8 Wild 68 F#m", 40) == "P8 Wild 68 F#m", "safe_name keeps a sharp");
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
