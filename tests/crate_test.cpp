// Offline test of src/sample/crate.cpp: the crate and preset files, two instances sharing them, odd text and broken files. Prints OK.
#include "../src/sample/crate.h"

#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

static cd::Record rec(const std::string &url, const std::string &title, bool cuts)
{
    cd::Record e;
    e.provider = "youtube"; e.channel = "Ann & Bob"; e.year = "1971"; e.duration = "3:39";
    e.r.url = url; e.r.title = title; e.r.note = "line one\nline two";
    if (cuts) for (int i = 0; i < 8; ++i) { cd::Recipe::Cut c; c.start = 1.5 * i; c.beats = 8; c.mod = i == 7 ? 2 : 0; c.role = i % 5; e.r.cuts.push_back(c); }
    return e;
}

int main()
{
    const std::string dir = "build/test/crate", f = dir + "/crate.txt", g = dir + "/presets.txt";
    mkdir(dir.c_str(), 0755);
    unlink(f.c_str()); unlink(g.c_str());
    {
        cd::Crate a, b;
        CHECK(!a.add(rec("https://x/0", "no path", false)), "added with nowhere to write");
        a.setPath(f); b.setPath(f);
        a.refresh(); b.refresh();
        CHECK(a.records().empty(), "a crate from no file");
        CHECK(a.add(rec("https://x/1", "=record", true)) && a.add(rec("https://x/2", "Second [Live]\nCut", false)), "add");
        CHECK(!a.add(rec("https://x/1", "again", false)), "added twice");
        CHECK(b.refresh() && b.records().size() == 2, "the other instance sees %zu", b.records().size());
        CHECK(!b.refresh() && !a.refresh(), "read again with nothing new");
        CHECK(b.records()[0].r.url == "https://x/2" && b.records()[1].r.title == "=record", "order, and a title that looks like a marker");
        CHECK(b.records()[1].r.cuts.size() == 8 && b.records()[1].r.cuts[7].mod == 2 && b.records()[1].r.note == "line one\nline two" && b.records()[1].duration == "3:39", "a record's fields");
        CHECK(b.add(rec("https://x/3", "Third", false)) && a.setCuts("https://x/2", rec("", "", true).r.cuts), "both write");
        CHECK(a.records().size() == 3 && b.refresh() && b.records().size() == 3 && b.records()[1].r.cuts.size() == 8, "neither loses the other's change");
        CHECK(a.matching("").size() == 3 && a.matching("second").size() == 1 && a.matching("ANN 1971 thi").size() == 1 && a.matching("nope").empty(), "matching");
        CHECK(b.remove("https://x/3") && !b.remove("https://x/3") && b.find("https://x/3") < 0, "remove");
        CHECK(a.refresh() && a.records().size() == 2, "the removal is seen");
        { std::ofstream o(f, std::ios::app); o << "=record\nhalf\n"; }
        CHECK(b.refresh() && b.records().size() == 2, "a cut-off file kept %zu", b.records().size());
        for (int i = 0; i < 250; ++i) a.add(rec("https://y/" + std::to_string(i), "t", false));
        CHECK(a.records().size() == (size_t)cd::Crate::MAX, "the limit: %zu", a.records().size());
        cd::Crate ro;
        ro.setPath("/proc/nowhere/crate.txt");
        CHECK(!ro.add(rec("https://x/1", "t", false)) && ro.records().empty(), "a failed write should change nothing");
    }
    {   // the crate follows edits, not an old project
        cd::CrateFollow w;
        cd::Recipe none = rec("https://x/1", "t", false).r, mine = rec("https://x/1", "t", true).r, old = mine, other = rec("https://x/2", "t", true).r;
        old.cuts[3].start += 2;
        CHECK(w.moved(mine, none), "first pads of a starred record");
        CHECK(!w.moved(mine, mine), "nothing moved");
        cd::Recipe e = mine; e.cuts[0].beats = 4;
        CHECK(w.moved(e, mine), "an edit");
        w.opened(old);
        CHECK(!w.moved(old, e) && !w.moved(old, e), "opening an old project is not an edit");
        cd::Recipe f2 = old; f2.cuts[1].start += 1;
        CHECK(w.moved(f2, e), "an edit after opening it");
        CHECK(!w.moved(other, mine) && !w.moved(other, mine), "another record's pads arriving");
    }
    {
        cd::PresetBook a, b;
        a.setPath(g); b.setPath(g);
        cd::Preset p;
        p.name = "HOUSE [90S]"; p.v = {{"genre", "Electronic"}, {"query", "a=b"}, {"style", ""}};
        CHECK(a.add(p) == 0, "add a preset");
        cd::Preset q = p; q.v["genre"] = "Rock";
        CHECK(a.add(q) == 1 && a.presets()[1].name == "HOUSE [90S] 2", "a taken name: '%s'", a.presets()[1].name.c_str());
        CHECK(b.refresh() && b.presets().size() == 2 && b.presets()[0].v == p.v && b.presets()[0].name == p.name, "presets round trip");
        CHECK(b.same(q.v) == 1 && b.same({}) == -1, "same");
        CHECK(b.remove("HOUSE [90S]") && a.refresh() && a.presets().size() == 1 && a.same(q.v) == 0, "remove a preset");
    }
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
