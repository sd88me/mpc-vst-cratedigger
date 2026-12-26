// Offline test of src/sample/pad_player.cpp: hits on their frame, ONE SHOT / HOLD / LOOP, quantised starts, tempo lock, the host's
// sample rate, and new audio for a playing pad. Prints OK.
#include "../src/sample/pad_player.h"
#include "../src/sample/pad_notes.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

static cd::PadBuffer *flat(size_t frames, double bpm)
{
    cd::PadBuffer *b = new cd::PadBuffer;
    b->lr.assign(frames * 2, 0.5f);
    for (size_t i = 0; i < frames; ++i) b->lr[i * 2 + 1] = -0.5f;
    b->bpm = bpm;
    return b;
}

struct Run
{
    std::vector<float> L, R;
    int first = -1, last = -1;
    long sounding() const { return first < 0 ? 0 : last - first + 1; }
};

// n blocks of 256 frames; events: (block, offset, pad, on)
struct Ev { int block, offset, pad; bool on; };
static Run run(cd::PadPlayer &pl, int blocks, double sr, cd::Clock clk, const std::vector<Ev> &evs, const std::vector<std::pair<int, int>> &screen = {})
{
    Run r;
    const int n = 256;
    for (int b = 0; b < blocks; ++b)
    {
        std::vector<float> L(n, 0.0f), R(n, 0.0f);
        std::vector<cd::PadPlayer::Event> e;
        for (const Ev &x : evs) if (x.block == b) { cd::PadPlayer::Event y; y.offset = x.offset; y.pad = x.pad; y.on = x.on; e.push_back(y); }
        for (const auto &s : screen) if (s.first == b) pl.hit(s.second);
        pl.process(L.data(), R.data(), n, sr, clk, e.data(), (int)e.size());
        for (int i = 0; i < n; ++i)
        {
            if (std::fabs(L[(size_t)i]) > 1e-6f) { if (r.first < 0) r.first = b * n + i; r.last = b * n + i; }
            r.L.push_back(L[(size_t)i]);
            r.R.push_back(R[(size_t)i]);
        }
        if (clk.valid && clk.playing) clk.ppq += n * clk.bpm / 60.0 / sr;
    }
    return r;
}

int main()
{
    cd::PadBank bank;
    cd::PadPlayer pl(bank);
    bank.publish(0, flat(1000, 120.0));
    cd::Clock none;
    {   // ONE SHOT: starts on its frame, plays the buffer once, ignores the note off
        Run r = run(pl, 10, 44100, none, {{0, 10, 0, true}, {0, 50, 0, false}});
        CHECK(r.first == 10, "first sound at %d, want 10", r.first);
        CHECK(std::fabs(r.L[10] - 0.5f) < 1e-4f && std::fabs(r.R[10] + 0.5f) < 1e-4f, "level %f %f", r.L[10], r.R[10]);
        CHECK(r.sounding() == 1000, "one shot sounded %ld frames, want 1000", r.sounding());
    }
    {   // HOLD: the note off at 300 fades it in 5 ms
        pl.setAllModes(cd::PAD_HOLD);
        Run r = run(pl, 10, 44100, none, {{0, 0, 0, true}, {1, 44, 0, false}});
        CHECK(r.first == 0 && r.last >= 300 && r.last <= 300 + 221, "hold sounded until %d", r.last);
    }
    {   // LOOP: held, it goes round; released, it stops. A tap on the screen starts it, a second tap stops it.
        pl.setAllModes(cd::PAD_LOOP);
        Run r = run(pl, 20, 44100, none, {{0, 0, 0, true}, {12, 0, 0, false}});
        CHECK(r.last >= 12 * 256 && r.last < 12 * 256 + 230, "loop held to %d", r.last);
        Run s = run(pl, 20, 44100, none, {}, {{0, 0}, {10, 0}});
        CHECK(s.first == 0 && s.last >= 10 * 256 && s.last < 10 * 256 + 230, "screen loop %d..%d", s.first, s.last);
        CHECK(!pl.playing(0), "still playing after the second tap");
    }
    {   // quantise to the beat: 120 bpm, at ppq 0.1 the next beat (ppq 1) is 0.9 beats = 19845 frames away
        pl.setAllModes(cd::PAD_ONESHOT);
        pl.quantize.store(cd::Q_BEAT);
        cd::Clock c;
        c.valid = c.playing = true; c.bpm = 120; c.ppq = 0.1;
        Run r = run(pl, 100, 44100, c, {{0, 0, 0, true}});
        CHECK(std::abs(r.first - 19845) <= 1, "quantised start at %d, want 19845", r.first);
        c.ppq = 0.1;   // to the bar: ppq 4 is 3.9 beats away
        pl.quantize.store(cd::Q_BAR);
        Run q = run(pl, 400, 44100, c, {{0, 0, 0, true}});
        CHECK(std::abs(q.first - 85995) <= 1, "bar start at %d, want 85995", q.first);
        cd::Clock stopped = c;
        stopped.playing = false;   // no transport: at once
        Run s = run(pl, 10, 44100, stopped, {{0, 7, 0, true}});
        CHECK(s.first == 7, "stopped transport: start at %d", s.first);
        pl.quantize.store(cd::Q_OFF);
    }
    {   // tempo lock: a 60 bpm pad in a 120 bpm project plays twice as fast; at 48 kHz it plays at 44.1/48 of the speed
        bank.publish(1, flat(1000, 60.0));
        cd::Clock c;
        c.valid = true; c.bpm = 120;
        pl.lock.store(true);
        Run r = run(pl, 10, 44100, c, {{0, 0, 1, true}});
        CHECK(std::abs(r.sounding() - 500) <= 1, "locked: %ld frames, want 500", r.sounding());
        pl.lock.store(false);
        Run s = run(pl, 10, 48000, c, {{0, 0, 1, true}});
        CHECK(std::abs(s.sounding() - 1088) <= 1, "48 kHz: %ld frames, want 1088", s.sounding());
    }
    {   // new audio for a playing pad: it starts again on the new cut
        pl.setAllModes(cd::PAD_LOOP);
        Run a = run(pl, 2, 44100, none, {{0, 0, 0, true}});
        CHECK(pl.playing(0), "not playing before the swap");
        bank.publish(0, flat(500, 120.0));
        Run b = run(pl, 2, 44100, none, {});
        CHECK(pl.playing(0) && b.first == 0, "the pad did not carry on with the new cut");
        (void)a;
    }
    {   // each pad has its own mode: pad 1 holds, pad 2 plays out
        bank.publish(1, flat(1000, 120.0));
        pl.setAllModes(cd::PAD_ONESHOT);
        pl.setMode(0, cd::PAD_HOLD);
        run(pl, 1, 44100, none, {});   // adopt
        Run r = run(pl, 10, 44100, none, {{0, 0, 0, true}, {0, 0, 1, true}, {0, 300, 0, false}, {0, 300, 1, false}});
        CHECK(!pl.playing(0) && !pl.playing(1), "both pads should be silent at the end");
        CHECK(r.sounding() == 1000, "pad 2 should ignore its note off: %ld", r.sounding());
        // from the screen: HOLD latches until the next tap
        bank.publish(0, flat(20000, 120.0));
        run(pl, 1, 44100, none, {});
        Run t = run(pl, 6, 44100, none, {}, {{0, 0}});
        CHECK(pl.playing(0), "a tap on a HOLD pad should keep it sounding");
        Run u = run(pl, 3, 44100, none, {}, {{0, 0}});
        CHECK(!pl.playing(0), "a second tap should stop it");
        (void)t; (void)u;
    }
    {   // CHOKE: a pad cuts the others where it starts, on its frame and not on the hit; off, they mix
        const int lens = 30000;
        for (int k = 0; k < 3; ++k) { bank.publish(k, flat((size_t)lens, 120.0)); }
        pl.setAllModes(cd::PAD_ONESHOT);
        pl.quantize.store(cd::Q_OFF);
        pl.lock.store(false);
        run(pl, 200, 44100, none, {});
        auto level = [](const Run &r, int at) { return std::fabs(r.L[(size_t)at]); };
        Run mix = run(pl, 20, 44100, none, {{0, 0, 0, true}, {4, 100, 1, true}});
        CHECK(std::fabs(level(mix, 4 * 256 + 600) - 1.0f) < 0.01f, "without choke two pads mix: %.2f", level(mix, 4 * 256 + 600));
        run(pl, 200, 44100, none, {});
        pl.choke.store(true);
        Run r = run(pl, 20, 44100, none, {{0, 0, 0, true}, {4, 100, 1, true}});
        CHECK(std::fabs(level(r, 4 * 256 + 99) - 0.5f) < 0.01f && std::fabs(level(r, 4 * 256 + 100 + 230) - 0.5f) < 0.01f, "choke: %.2f before, %.2f after", level(r, 4 * 256 + 99), level(r, 4 * 256 + 330));
        CHECK(!pl.playing(0) && pl.playing(1), "choke left the wrong pad sounding");
        run(pl, 200, 44100, none, {});
        Run ch = run(pl, 4, 44100, none, {{0, 0, 0, true}, {0, 0, 1, true}, {0, 0, 2, true}});
        CHECK(std::fabs(level(ch, 10) - 0.5f) < 0.01f && pl.playing(2) && !pl.playing(0) && !pl.playing(1), "a chord should leave its last pad alone: %.2f", level(ch, 10));
        run(pl, 200, 44100, none, {});
        // quantized: 120 bpm from ppq 0.9, pad 1 sounding, pad 0 hit: the cut is on beat 1 (0.1 beat = 2205 frames), not at the hit
        pl.quantize.store(cd::Q_OFF);
        cd::Clock c;
        c.valid = c.playing = true; c.bpm = 120; c.ppq = 0.9;
        bank.publish(1, flat((size_t)lens, 120.0));
        pl.hit(1);
        std::vector<float> l0(1), r0(1);
        pl.process(l0.data(), r0.data(), 1, 44100, none);
        pl.quantize.store(cd::Q_BEAT);
        Run q = run(pl, 20, 44100, c, {{0, 0, 0, true}});
        CHECK(std::fabs(level(q, 2200) - 0.5f) < 0.01f, "the old pad stopped before the beat: %.2f", level(q, 2200));
        CHECK(level(q, 2215) > 0.9f && std::fabs(level(q, 2205 + 240) - 0.5f) < 0.01f, "the cut is not on the beat: %.2f then %.2f", level(q, 2215), level(q, 2445));
        CHECK(pl.playing(0) && !pl.playing(1), "quantized choke left the wrong pad");
        pl.quantize.store(cd::Q_OFF);
        pl.choke.store(false);
        run(pl, 200, 44100, none, {});
    }
    {   // every pad has its own note
        int n[8] = {36, 37, 38, 39, 40, 41, 42, 43};
        CHECK(cd::pad_for_note(n, 36) == 0 && cd::pad_for_note(n, 43) == 7 && cd::pad_for_note(n, 44) == 0 && cd::pad_for_note(n, 51) == 7, "the default notes");
        CHECK(cd::pad_for_note(n, 35) == -1 && cd::pad_for_note(n, 52) == -1, "a note outside the pads");
        cd::set_pad_note(n, 0, 60);
        cd::set_pad_note(n, 1, 26);
        CHECK(n[0] == 60 && n[1] == 26 && n[2] == 38 && n[7] == 43, "learning a pad moved another");
        CHECK(cd::pad_for_note(n, 60) == 0 && cd::pad_for_note(n, 26) == 1 && cd::pad_for_note(n, 68) == -1, "the learned notes");
        cd::set_pad_note(n, 2, 43);   // pad 8's note: they trade
        CHECK(n[2] == 43 && n[7] == 38, "two pads share a note");
    }
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
