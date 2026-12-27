// Offline test of src/sample/session.cpp: a dig of the synthetic record through a fake fetcher and decoder, the pads handed to the
// "audio thread", edits (bar length, nudge, re-roll), an export (WAVs, program, source note) and failure / cancel. Prints OK.
#include "../src/sample/session.h"
#include "synth.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

template <class F> static bool wait_for(F ok, int ms = 30000)
{
    for (int t = 0; t < ms; t += 10)
    {
        if (ok()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return ok();
}

static uint32_t wav_frames(const std::string &path)   // 16-bit stereo: the data chunk's frames
{
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
    for (size_t o = 12; o + 8 <= b.size();)
    {
        const uint32_t sz = b[o + 4] | b[o + 5] << 8 | b[o + 6] << 16 | (uint32_t)b[o + 7] << 24;
        if (std::string((const char *)&b[o], 4) == "data") return sz / 4;
        o += 8 + sz + (sz & 1);
    }
    return 0;
}

int main()
{
    Synth lo = song(0.0, 11025.0), hi = song(0.0, 44100.0);
    cd::SessionIO io;
    bool failFetch = false;
    io.fetch = [&](const std::string &url, std::string &title, std::string &err, const std::function<void(int)> &progress,
                   const std::atomic<bool> &cancel) -> std::string {
        for (int p = 0; p <= 100; p += 25) { progress(p); if (cancel.load()) return ""; std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        if (failFetch) { err = "private video"; return ""; }
        title = "Test Record";
        return url.empty() ? "" : "/cache/test.opus";
    };
    io.decode = [&](const std::string &file, double start, double len, int sr, int ch, std::vector<float> &out, std::string &err) {
        if (file != "/cache/test.opus") { err = "no such file"; return false; }
        const Synth &z = sr == 11025 ? lo : hi;
        const size_t a = (size_t)std::max(0.0, start * sr), n = z.s.size();
        const size_t e = len > 0 ? std::min(n, a + (size_t)(len * sr)) : n;
        out.clear();
        for (size_t i = a; i < e; ++i) for (int c = 0; c < ch; ++c) out.push_back(z.s[i]);
        return true;
    };
    cd::PadBank bank;
    {
        cd::SampleSession s(bank);
        s.setIO(io);
        s.setExportRoot("build/test/session_export");
        s.dig("https://www.youtube.com/watch?v=test", "", "Discogs: Test Artist - Test Record (1971)");
        CHECK(wait_for([&] { return s.state() == cd::SampleSession::READY || s.state() == cd::SampleSession::FAILED; }), "dig never finished");
        std::printf("status: %s\n", s.status().c_str());
        CHECK(s.state() == cd::SampleSession::READY, "state %d: %s", (int)s.state(), s.status().c_str());
        CHECK(s.status().find("94.0 BPM") != std::string::npos && s.status().find("Am") != std::string::npos, "status '%s'", s.status().c_str());
        const auto pads = s.pads();
        CHECK(pads.size() == 8, "%zu pads", pads.size());
        size_t frames[8] = {};
        for (int i = 0; i < 8; ++i)
        {
            cd::PadBuffer *b = bank.pending[i].load();
            CHECK(b != nullptr, "pad %d not published", i + 1);
            if (!b || i >= (int)pads.size()) continue;
            frames[i] = b->frames();
            const double want = (pads[(size_t)i].end - pads[(size_t)i].start) * cd::PAD_SR / (pads[(size_t)i].mod == cd::MOD_SLOW ? 0.74 : 1.0);
            CHECK(std::fabs((double)b->frames() - want) < 64, "pad %d: %zu frames, want %.0f", i + 1, b->frames(), want);
            const double bpm = pads[(size_t)i].mod == cd::MOD_SLOW ? 94.0 * 0.74 : 94.0;
            CHECK(std::fabs(b->bpm - bpm) < 1.0, "pad %d bpm %.2f, want %.2f", i + 1, b->bpm, bpm);
            std::printf("  pad %d %-8s %6.2f-%6.2f  %zu frames  %.2f bpm\n", i + 1, cd::role_name(pads[(size_t)i].role), pads[(size_t)i].start,
                        pads[(size_t)i].end, b->frames(), b->bpm);
        }
        // the audio thread takes them
        for (int i = 0; i < 8; ++i) CHECK(bank.adopt(i) && bank.current[i] != nullptr, "adopt %d", i + 1);
        CHECK(!bank.adopt(0), "adopt twice");

        const double bar0 = (double)frames[0] / pads[0].bars;
        // edits: pad 1 to 1 bar, 2 bars, then a bar later
        s.setLength(0, 4);
        CHECK(wait_for([&] { return bank.pending[0].load() != nullptr; }), "1 bar did not republish");
        CHECK(bank.adopt(0) && std::fabs((double)bank.current[0]->frames() - bar0) < 2000, "1 bar: %zu frames", bank.current[0]->frames());
        const double start0 = pads[0].start;
        s.setLength(0, 8);
        CHECK(wait_for([&] { return bank.pending[0].load() != nullptr; }), "setLength did not republish");
        CHECK(bank.adopt(0) && std::fabs((double)bank.current[0]->frames() - 2 * bar0) < 2000, "2 bars: %zu frames, a bar is %.0f",
              bank.current[0]->frames(), bar0);
        CHECK(s.lengthBeats(0) == 8, "length %d beats", s.lengthBeats(0));
        s.setLength(0, 2);   // half a bar
        CHECK(wait_for([&] { return bank.pending[0].load() != nullptr; }), "half bar did not republish");
        CHECK(bank.adopt(0) && std::fabs((double)bank.current[0]->frames() - bar0 / 2) < 2000, "half bar: %zu frames", bank.current[0]->frames());
        s.setLength(0, 8);
        CHECK(wait_for([&] { return bank.pending[0].load() != nullptr; }), "back to 2 bars");
        bank.adopt(0);
        s.nudge(0, 4);
        CHECK(wait_for([&] { return bank.pending[0].load() != nullptr; }), "nudge did not republish");
        CHECK(std::fabs(s.pads()[0].start - (start0 + 4 * 60.0 / 94.0)) < 0.05, "nudged to %.3f, want %.3f", s.pads()[0].start, start0 + 4 * 60.0 / 94.0);
        CHECK(bank.adopt(0), "adopt nudged");   // the old buffer goes back to the session, which frees it
        const int bar2 = s.pads()[2].bar;
        s.reroll(2);
        CHECK(wait_for([&] { return bank.pending[2].load() != nullptr; }), "reroll did not republish");
        CHECK(s.pads()[2].bar != bar2, "reroll kept bar %d", bar2);
        bank.adopt(2);
        s.setStartAt(3, 40.0);
        CHECK(wait_for([&] { return bank.pending[3].load() != nullptr; }), "setStartAt did not republish");
        CHECK(std::fabs(s.pads()[3].start - 40.0) < 60.0 / 94.0, "set start %.3f, want near 40", s.pads()[3].start);
        bank.adopt(3);

        // export pads 1, 2 and 8
        s.exportPads(0x83, 16, "");
        CHECK(wait_for([&] { return s.lastExport().written > 0 || !s.lastExport().error.empty(); }), "export never finished");
        const cd::ExportResult r = s.lastExport();
        std::printf("export: %s (%d) %s\n", r.folder.c_str(), r.written, r.error.c_str());
        CHECK(r.ok && r.written == 3, "export: ok %d written %d error %s", r.ok, r.written, r.error.c_str());
        const auto after = s.pads();
        for (int i : {0, 1, 7})
        {
            const std::string name = cd::pad_file_name(cd::safe_name("Test Record", 14), i, after[(size_t)i], bank.current[i]->bpm);
            const uint32_t fr = wav_frames(r.folder + "/" + name + ".wav");
            CHECK(fr > 0 && std::abs((long)fr - (long)bank.current[i]->frames()) < 64, "pad %d exported %u frames, plays %zu (%s)", i + 1, fr,
                  bank.current[i]->frames(), name.c_str());
        }
        std::ifstream x(r.folder + "/Test Record Kit.xpm");
        std::string xs((std::istreambuf_iterator<char>(x)), {});
        CHECK(xs.find("<Instrument number=\"1\">") != std::string::npos && xs.find("<Instrument number=\"8\">") != std::string::npos
              && xs.find("<Instrument number=\"3\">") == std::string::npos, "program pads");
        std::ifstream note(r.folder + "/Source.txt");
        std::string ns((std::istreambuf_iterator<char>(note)), {});
        CHECK(ns.find("Discogs: Test Artist - Test Record (1971)") != std::string::npos && ns.find("Pad 8") != std::string::npos, "source note");
        CHECK(s.state() == cd::SampleSession::READY, "back to READY after export");

        // the recipe brings the same pads back, also after the edits above, and survives a failed fetch
        {
            const cd::Recipe r1 = s.recipe();
            CHECK(r1.cuts.size() == 8 && r1.url == "https://www.youtube.com/watch?v=test", "recipe: %zu cuts", r1.cuts.size());
            cd::Recipe r2;
            CHECK(cd::Recipe::parse(r1.text(), r2) && r2.text() == r1.text() && r2.note == r1.note, "recipe text");
            cd::Recipe bad;
            CHECK(!cd::Recipe::parse("", bad) && !cd::Recipe::parse("1\n\n\n\n", bad) && !cd::Recipe::parse("9\nu\nt\nn\n", bad), "a bad recipe was accepted");
            const auto was = s.pads();
            cd::PadBank bank2;
            cd::SampleSession t(bank2);
            t.setIO(io);
            failFetch = true;
            t.restore(r2);
            CHECK(wait_for([&] { return t.state() == cd::SampleSession::FAILED; }), "restore should fail offline");
            CHECK(t.recipe().text() == r1.text(), "a failed restore lost the recipe");
            failFetch = false;
            t.restore(r2);
            CHECK(wait_for([&] { return t.state() == cd::SampleSession::READY; }), "restore never finished");
            const auto now = t.pads();
            for (size_t i = 0; i < 8 && i < now.size(); ++i)
                CHECK(std::fabs(now[i].start - was[i].start) < 0.002 && std::fabs(now[i].end - was[i].end) < 0.002 && now[i].mod == was[i].mod && now[i].role == was[i].role,
                      "pad %zu came back at %.3f-%.3f, was %.3f-%.3f", i + 1, now[i].start, now[i].end, was[i].start, was[i].end);
            CHECK(t.recipe().text() == r1.text(), "the recipe changed over a restore");
        }

        // the next record made ready while this one is played: its dig fetches and decodes nothing again but the pads' own audio
        {
            cd::PadBank bank3;
            cd::SessionIO io3 = io;
            std::atomic<int> fetches{0}, whole{0}, slow{5}, cancelled{0};
            io3.fetch = [&](const std::string &url, std::string &title, std::string &err, const std::function<void(int)> &progress, const std::atomic<bool> &cancel) {
                ++fetches;
                for (int i = 0; i < slow.load(); ++i) { progress(i * 100 / slow.load()); if (cancel.load()) { ++cancelled; return std::string(); } std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
                return io.fetch(url, title, err, progress, cancel);
            };
            io3.decode = [&](const std::string &file, double start, double len, int sr, int ch, std::vector<float> &o, std::string &err) { if (sr == 11025) ++whole; return io.decode(file, start, len, sr, ch, o, err); };
            cd::SampleSession t(bank3);
            t.setIO(io3);
            auto ready = [&](const char *u) { return t.ready() && t.recipe().url == u && t.recipe().cuts.size() == 8; };
            t.dig("https://a", "A", "");
            CHECK(wait_for([&] { return ready("https://a"); }), "the first record");
            for (int i = 0; i < 5; ++i) t.prepare("https://b");
            CHECK(wait_for([&] { return t.prepared("https://b"); }) && ready("https://a") && fetches == 2 && whole == 2, "made ready: %d fetches, %d decodes", fetches.load(), whole.load());
            t.nudge(0, 1);                                      // the pads of the one that plays can still be edited
            t.dig("https://b", "B", "");
            CHECK(wait_for([&] { return ready("https://b"); }) && fetches == 2 && whole == 2, "a prepared dig: %d fetches, %d decodes", fetches.load(), whole.load());
            const std::string pb = t.recipe().text();
            cd::SampleSession fresh(bank);                      // the same pads as without preparing
            fresh.setIO(io);
            fresh.dig("https://b", "B", "");
            CHECK(wait_for([&] { return fresh.ready() && fresh.recipe().cuts.size() == 8; }) && fresh.recipe().text() == pb, "a prepared record's pads differ");
            slow = 60;                                          // dug while it is being fetched: waits for that fetch
            t.prepare("https://c");
            CHECK(wait_for([&] { return fetches == 3; }), "c is not being fetched");
            t.dig("https://c", "C", "");
            CHECK(wait_for([&] { return ready("https://c"); }) && fetches == 3 && whole == 3, "dug half way: %d fetches, %d decodes", fetches.load(), whole.load());
            t.prepare("https://d");                             // another one is picked: the one being made ready gives way
            CHECK(wait_for([&] { return fetches == 4; }), "d is not being fetched");
            slow = 5;
            t.dig("https://e", "E", "");
            CHECK(wait_for([&] { return ready("https://e"); }) && cancelled == 1, "another record: %d cancelled", cancelled.load());
            CHECK(wait_for([&] { return t.prepared("https://d"); }), "d was not taken up again");
            t.prepare("");
            slow = 60;                                          // and closing in the middle of one does not hang
            t.prepare("https://f");
            CHECK(wait_for([&] { return fetches == 7; }), "f: %d", fetches.load());
        }

        // a failed fetch says why; a cancelled dig goes quiet
        failFetch = true;
        s.dig("https://www.youtube.com/watch?v=gone", "", "");
        CHECK(wait_for([&] { return s.state() == cd::SampleSession::FAILED; }), "no failure");
        CHECK(s.status() == "FETCH FAILED: private video", "status '%s'", s.status().c_str());
        failFetch = false;
        s.dig("https://www.youtube.com/watch?v=test", "", "");
        s.cancel();
        CHECK(wait_for([&] { return s.state() == cd::SampleSession::IDLE || s.state() == cd::SampleSession::FAILED; }), "cancel");
    }
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
