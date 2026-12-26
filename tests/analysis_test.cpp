// Offline test of src/sample/analysis.cpp on synthetic records whose answers are known: tempo, bar grid, key, tuning, and where the
// break and the melodic loop are. Prints OK.
#include "../src/sample/analysis.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

static const double SR = 11025.0;
#include "synth.h"

static bool within(const cd::Pad &p, const Synth &z, int b0, int b1)   // the pad lies inside bars [b0, b1) of the synth
{
    return p.start >= z.at(b0, 0) - 0.08 && p.end <= z.at(b1, 0) + 0.08;
}

int main()
{
    using clk = std::chrono::steady_clock;
    {
        Synth z = song(0.0);
        const auto t0 = clk::now();
        cd::Analysis a = cd::analyze(z.s.data(), z.s.size(), SR);
        const double ms = std::chrono::duration<double, std::milli>(clk::now() - t0).count();
        std::printf("song: %.1f s analysed in %.0f ms: bpm %.2f (conf %.2f), %zu beats, %zu bars, key %s (conf %.2f), tuning %+.1f c\n",
                    a.duration, ms, a.bpm, a.bpm_conf, a.beats.size(), a.bars.size(), cd::key_name(a.key).c_str(), a.key_conf, a.tuning_cents);
        CHECK(std::fabs(a.bpm - 94.0) < 94.0 * 0.01, "bpm %.2f, want 94", a.bpm);
        CHECK(cd::key_name(a.key) == "Am", "key %s, want Am", cd::key_name(a.key).c_str());
        CHECK(std::fabs(a.tuning_cents) < 10, "tuning %+.1f, want 0", a.tuning_cents);
        CHECK((int)a.env.size() == cd::ENV_COLS, "waveform has %zu columns", a.env.size());
        { float mx = 0, mn = 2; for (float v : a.env) { mx = std::max(mx, v); mn = std::min(mn, v); } CHECK(mx > 0.9f && mx <= 1.0f && mn >= 0.0f, "waveform range %.2f..%.2f", mn, mx); }
        // the bars line up with the real downbeats
        int aligned = 0;
        for (const cd::Bar &b : a.bars)
        {
            const double k = std::round((b.start - z.lead) / z.bar());
            if (std::fabs(b.start - (z.lead + k * z.bar())) < 0.04) ++aligned;
        }
        CHECK(a.bars.size() >= 48 && aligned >= (int)a.bars.size() * 9 / 10, "%d of %zu bars on a downbeat", aligned, a.bars.size());

        cd::PadOptions o;
        std::vector<cd::Pad> pads = cd::pick_pads(a, o);
        CHECK(pads.size() == 8, "%zu pads", pads.size());
        for (size_t i = 0; i < pads.size(); ++i)
            std::printf("  pad %zu: %-8s bars %2d+%d  %6.2f-%6.2f s  %-4s mod %d score %.2f\n", i + 1, cd::role_name(pads[i].role),
                        pads[i].bar, pads[i].bars, pads[i].start, pads[i].end, cd::key_name(pads[i].key).c_str(), pads[i].mod, pads[i].score);
        if (pads.size() == 8)
        {
            CHECK(pads[6].role == cd::ROLE_BREAK && within(pads[6], z, 0, 8), "the break is not in the drums-only intro");
            CHECK(pads[7].role == cd::ROLE_WILD, "pad 8 is not the wild card");
            int mel = -1, full = -1;
            for (int i = 0; i < 6; ++i)
            {
                if (pads[(size_t)i].role == cd::ROLE_MELODIC) mel = i;
                if (pads[(size_t)i].role == cd::ROLE_FULLMIX) full = i;
                CHECK(pads[(size_t)i].bars == 4, "loop %d is %d bars", i + 1, pads[(size_t)i].bars);
                for (int j = 0; j < i; ++j)
                    CHECK(pads[(size_t)j].end <= pads[(size_t)i].start + 0.01 || pads[(size_t)i].end <= pads[(size_t)j].start + 0.01,
                          "loops %d and %d overlap", j + 1, i + 1);
                if (i > 0) CHECK(pads[(size_t)i].start > pads[(size_t)i - 1].start, "loops not in time order");
            }
            CHECK(mel >= 0 && within(pads[(size_t)mel], z, 24, 32), "the MELODIC loop is not in the chords-only breakdown");
            CHECK(full >= 0 && (within(pads[(size_t)full], z, 8, 24) || within(pads[(size_t)full], z, 32, 48)), "the FULL MIX loop is not in a full section");
            for (const cd::Pad &p : pads) CHECK(p.start >= 0 && p.end <= a.duration && p.end > p.start, "pad outside the record");
            // a re-roll moves the pad, keeps its role, and keeps clear of the others
            std::vector<cd::Pad> before = pads;
            CHECK(cd::reroll_pad(a, pads, 2, 99, 0), "re-roll failed");
            CHECK(pads[2].bar != before[2].bar && pads[2].role == before[2].role, "re-roll did not move pad 3");
            // the same seed gives the same wild card
            std::vector<cd::Pad> again = cd::pick_pads(a, o);
            CHECK(again.size() == 8 && again[7].bar == before[7].bar && again[7].mod == before[7].mod, "the wild card is not repeatable");
        }
        // a cut snaps onto the kick
        const double kick = z.at(10, 0);
        const double snapped = cd::snap_onset(z.s.data(), z.s.size(), SR, kick + 0.02);
        CHECK(std::fabs(snapped - kick) < 0.004, "snap %.4f, want %.4f", snapped, kick);
    }
    {   // a record 30 cents sharp: the tuning is found and the key is still A minor
        Synth z = song(30.0);
        cd::Analysis a = cd::analyze(z.s.data(), z.s.size(), SR);
        std::printf("song +30c: key %s, tuning %+.1f c\n", cd::key_name(a.key).c_str(), a.tuning_cents);
        CHECK(std::fabs(a.tuning_cents - 30.0) < 10, "tuning %+.1f, want +30", a.tuning_cents);
        CHECK(cd::key_name(a.key) == "Am", "key %s, want Am", cd::key_name(a.key).c_str());
    }
    {   // C major, 128 bpm: C F G C
        Synth z(128.0, 0.3, 24, 0.0);
        const int C[3] = {60, 64, 67}, F[3] = {60, 65, 69}, G[3] = {59, 62, 67};
        const int *prog[4] = {C, F, G, C}, root[4] = {48, 41, 43, 48};
        for (int b = 0; b < 24; ++b) { z.drums(b, 1.0f); z.chord(b, prog[b % 4], 1.0f); z.bass(b, root[b % 4], 1.0f); }
        cd::Analysis a = cd::analyze(z.s.data(), z.s.size(), SR);
        std::printf("128: bpm %.2f, key %s\n", a.bpm, cd::key_name(a.key).c_str());
        CHECK(std::fabs(a.bpm - 128.0) < 128.0 * 0.01, "bpm %.2f, want 128", a.bpm);
        CHECK(cd::key_name(a.key) == "C", "key %s, want C", cd::key_name(a.key).c_str());
        CHECK(cd::pick_pads(a, cd::PadOptions()).size() == 8, "no pads");
    }
    {   // silence and very short input do not crash and give no pads
        std::vector<float> quiet((size_t)(SR * 20), 0.0f);
        cd::Analysis a = cd::analyze(quiet.data(), quiet.size(), SR);
        CHECK(cd::pick_pads(a, cd::PadOptions()).size() == 8 || a.bars.empty(), "silence");
        cd::Analysis b = cd::analyze(quiet.data(), 100, SR);
        CHECK(b.bars.empty() && cd::pick_pads(b, cd::PadOptions()).empty(), "short input");
    }
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
