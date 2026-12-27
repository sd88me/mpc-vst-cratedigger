// Offline test of src/sample/analysis.cpp on synthetic records whose answers are known: tempo, bar grid, key, tuning, and where the
// pads go when it is known what plays in each bar (what listen.cpp makes of real records is measured by tools/listen/). Prints OK.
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

        // what plays, by hand: drums alone, all, voice and all, the band without drums, bass alone, all
        struct Part { int from, to; float d, b, o, v; } plan[] = {{0, 8, -2, -50, -50, -50}, {8, 16, -6, -5, -6, -50}, {16, 24, -9, -9, -12, -3},
                                                                  {24, 32, -50, -28, -3, -50}, {32, 40, -50, -2, -40, -50}, {40, 48, -6, -5, -6, -50}};
        auto fill = [&](cd::Analysis &x, bool everything) {
            for (cd::Bar &b : x.bars)
            {
                const int k = (int)std::round((b.start - z.lead) / z.bar());
                const Part *q = &plan[1];
                if (everything) for (const Part &c : plan) if (k >= c.from && k < c.to) q = &c;
                for (auto &h : b.part) { h[0] = q->d; h[1] = q->b; h[2] = q->o; h[3] = q->v; }
                b.valid = true;
            }
        };
        fill(a, true);
        cd::PadOptions o;
        std::vector<cd::Pad> pads = cd::pick_pads(a, o);
        CHECK(pads.size() == 8, "%zu pads", pads.size());
        for (size_t i = 0; i < pads.size(); ++i)
            std::printf("  pad %zu: %-9s bars %2d+%d  %6.2f-%6.2f s  %-4s score %.2f\n", i + 1, cd::role_name(pads[i].role),
                        pads[i].bar, pads[i].bars, pads[i].start, pads[i].end, cd::key_name(pads[i].key).c_str(), pads[i].score);
        if (pads.size() == 8)
        {
            const int want[8] = {cd::ROLE_BREAK, cd::ROLE_BREAKDOWN, cd::ROLE_BASSLINE, cd::ROLE_MELODIC, cd::ROLE_VOCAL, cd::ROLE_FULLMIX, cd::ROLE_LOOP, cd::ROLE_LOOP};
            for (int i = 0; i < 8; ++i)
            {
                const cd::Pad &p = pads[(size_t)i];
                CHECK(p.role == want[i], "pad %d is %s", i + 1, cd::role_name(p.role));
                CHECK(p.bars == (i == 0 ? 2 : 4), "pad %d is %d bars", i + 1, p.bars);
                CHECK(p.start >= 0 && p.end <= a.duration && p.end > p.start, "pad outside the record");
                CHECK(i > 5 || cd::role_margin(a, p.role, p.bar, p.bars) >= 0, "pad %d is not what it says", i + 1);
                for (int j = 0; j < i; ++j) CHECK(pads[(size_t)j].end <= p.start + 0.01 || p.end <= pads[(size_t)j].start + 0.01, "pads %d and %d overlap", j + 1, i + 1);
            }
            CHECK(within(pads[0], z, 0, 8), "the BREAK is not in the drums-only intro");
            CHECK(within(pads[1], z, 24, 40), "the BREAKDOWN is not where the drums are out");
            CHECK(within(pads[2], z, 32, 40), "the BASSLINE is not where the bass is alone");
            CHECK(within(pads[3], z, 24, 32), "the MELODIC pad is not where the band plays without drums");
            CHECK(within(pads[4], z, 16, 24), "the VOCAL is not where the voice is");
            // a re-roll moves the pad and keeps its role
            const std::vector<cd::Pad> before = pads;
            CHECK(cd::reroll_pad(a, pads, 0, 99, 0), "re-roll failed");
            CHECK(pads[0].bar != before[0].bar && pads[0].role == cd::ROLE_BREAK && within(pads[0], z, 0, 8), "re-roll did not find another break");
        }
        // the same all the way through: nothing is called what it is not
        cd::Analysis same = a;
        fill(same, false);
        pads = cd::pick_pads(same, o);
        CHECK(pads.size() == 8, "%zu pads", pads.size());
        for (size_t i = 0; i < pads.size(); ++i) CHECK(pads[i].role == (i == 5 ? cd::ROLE_FULLMIX : cd::ROLE_LOOP), "pad %zu is %s", i + 1, cd::role_name(pads[i].role));
        if (pads.size() == 8)
        {   // the only stretch of its kind (4 bars of full mix left): a re-roll gives a loop, not the same again or a wrong name
            for (cd::Bar &b : same.bars) if (&b - &same.bars[0] < pads[5].bar || &b - &same.bars[0] >= pads[5].bar + 4) for (auto &h : b.part) h[1] = -40;
            CHECK(cd::reroll_pad(same, pads, 5, 7, 0) && pads[5].role == cd::ROLE_LOOP, "a re-roll with no other full mix is %s", cd::role_name(pads[5].role));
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
