// Offline test of src/sample/library.cpp: genres and styles, the picks, file links. Prints OK.
#include "../src/sample/library.h"

#include <cstdio>
#include <fstream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

int main()
{
    using L = cd::Library;
    const std::string odd = "/media/My \"Disk\"/$(rm -rf x)/Bj\xc3\xb6rk 'n' 100% `a`.mp3";
    CHECK(cd::url_path(cd::file_url(odd)) == odd, "a link and back: %s", cd::url_path(cd::file_url(odd)).c_str());
    CHECK(cd::file_url(odd).find_first_of("\"$`' \\") == std::string::npos, "the link holds a character for the shell: %s", cd::file_url(odd).c_str());
    CHECK(cd::url_path("https://x/y").empty() && cd::url_path("file:///a%00b").empty() && cd::url_path("file://host/x").empty(), "not a file link");

    CHECK(L::in_genre("Hip-Hop/Rap", "Hip Hop") && L::in_genre("R&B/Soul", "Funk / Soul") && L::in_genre("House", "Electronic") && L::in_genre("Alternative", "Rock"), "iTunes genres");
    CHECK(L::in_genre("Deep House", "Electronic") && L::in_genre("Drum & Bass", "Electronic") && L::in_genre("jazz", "Jazz") && L::in_genre("Children's Music", "Children's"), "more genres");
    CHECK(!L::in_genre("", "Rock") && !L::in_genre("Classical", "Rock") && !L::in_genre("Trap", "Latin") && !L::in_genre("Popular", "Pop"), "not these genres");
    CHECK(L::in_style("Deep House", "House") && !L::in_style("House", "Deep House") && !L::in_style("Greenhouse", "House"), "styles");

    const std::string dir = "build/test/library";
    mkdir(dir.c_str(), 0755);
    char cwd[1024];
    CHECK(getcwd(cwd, sizeof cwd) != nullptr, "cwd");
    const std::string full = std::string(cwd) + "/" + dir;
    std::string idx = "CrateDigger library 1\n";
    for (int i = 0; i < 120; ++i)
    {
        const std::string p = full + "/t" + std::to_string(i) + ".mp3";
        if (i != 7) std::ofstream(p) << "x";
        else unlink(p.c_str());
        idx += p + "\tTitle " + std::to_string(i) + "\t" + (i % 2 ? "Zed" : "Ann") + "\tAlbum\t" + std::to_string(1970 + i % 40) + "\t" + (i % 3 ? "House" : "Jazz") + "\t" + std::to_string(100 + i) + "\n";
    }
    idx += "not a path\ta\tb\tc\t1\td\t2\n/short\tline\n/cut off";
    const std::string f = dir + "/library.idx";
    { std::ofstream o(f, std::ios::binary); o << idx; }
    L lib;
    lib.setPath(f);
    CHECK(lib.refresh() && !lib.refresh() && lib.size() == 120, "%zu tracks", lib.size());
    size_t n = 0;
    auto a = lib.search({}, 1, n), b = lib.search({}, 2, n), c = lib.search({}, 1, n);
    CHECK(n == 120 && a.size() == (size_t)L::DIG && a[0].r.url == c[0].r.url, "a dig: %zu of %zu", a.size(), n);
    std::set<std::string> ua, ub;
    for (const auto &r : a) ua.insert(r.r.url);
    for (const auto &r : b) ub.insert(r.r.url);
    CHECK(ua.size() == a.size() && ua != ub, "a dig repeats a track, or another seed gives the same ones");
    cd::LibraryQuery q;
    q.genre = "Jazz"; q.decade = "1970s";
    a = lib.search(q, 3, n);
    CHECK(n == 10 && a.size() == 10, "jazz of the 1970s: %zu", n);   // i % 3 == 0 and i % 40 < 10
    for (const auto &r : a) CHECK(std::atoi(r.year.c_str()) / 10 == 197 && r.provider == "file" && r.duration.size() == 4, "a record: %s %s", r.year.c_str(), r.duration.c_str());
    q = cd::LibraryQuery(); q.text = "ann TITLE 11";
    a = lib.search(q, 1, n);
    CHECK(n == 5 && a[0].r.title == "Title 110" && a[0].channel == "Ann", "typed text: %zu '%s'", n, a.empty() ? "" : a[0].r.title.c_str());
    q.text = "title 7";
    a = lib.search(q, 1, n);
    for (const auto &r : a) CHECK(r.r.title != "Title 7", "a file that is not there was offered");
    q = cd::LibraryQuery(); q.min_len = 200;
    lib.search(q, 1, n);
    CHECK(n == 20, "length: %zu", n);
    q.min_len = 0; q.max_len = 109;
    lib.search(q, 1, n);
    CHECK(n == 10, "the longest: %zu", n);
    q = cd::LibraryQuery(); q.genre = "Classical";
    CHECK(lib.search(q, 1, n).empty() && n == 0, "nothing matches");
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
