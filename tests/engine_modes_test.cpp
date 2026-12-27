/* Offline test of src/sdk/engine_modes.h: an engine bundle unpacked without exec bits (issue #36) gets them back. Prints OK or FAIL. */
#include "engine_modes.h"
#include <cstdlib>
#include <cstring>
#include <fstream>

static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static void put(const std::string &p, mode_t m) {
    std::ofstream(p) << "x";
    chmod(p.c_str(), m);
}
static mode_t mode_of(const std::string &p) {
    struct stat sb;
    return stat(p.c_str(), &sb) == 0 ? (sb.st_mode & 07777) : 0;
}

int main() {
    char tmpl[] = "/tmp/cd_modes_XXXXXX";
    if (!mkdtemp(tmpl)) return 2;
    const std::string e = tmpl;
    mkdir((e + "/bin").c_str(), 0755);
    mkdir((e + "/bin/python3").c_str(), 0700);
    mkdir((e + "/bin/python3/bin").c_str(), 0700);
    mkdir((e + "/bin/python3/lib").c_str(), 0700);
    for (const char *f : ENGINE_EXEC_FILES) put(e + "/" + f, 0644);
    put(e + "/bin/python3/bin/python3.11", 0644);
    put(e + "/bin/python3/bin/pip", 0644);
    put(e + "/bin/python3/lib/libpython3.11.so", 0644);   /* not a program: left alone */

    CHECK(engine_problem(e) == "bin/yt-dlp is not executable (mode 0644)");
    CHECK(restore_engine_modes(e) == 6);
    CHECK(engine_problem(e).empty());
    CHECK(mode_of(e + "/bin/ffmpeg") == 0755);
    CHECK(mode_of(e + "/bin/python3/bin/python3.11") == 0755);
    CHECK(mode_of(e + "/bin/python3/lib/libpython3.11.so") == 0644);
    CHECK(restore_engine_modes(e) == 0);                  /* idempotent */

    unlink((e + "/bin/yt-dlp").c_str());
    CHECK(engine_problem(e) == "bin/yt-dlp is missing");

    /* the copies other versions left, and nothing else */
    for (const char *d : {"engine-2000", "engine-3.0.0", "channels"}) mkdir((e + "/" + d).c_str(), 0755);
    put(e + "/engine-notes.txt", 0644);
    const std::vector<std::string> old = other_engines(e, "engine-3.0.0");
    CHECK(old.size() == 1 && old[0] == e + "/engine-2000");
    CHECK(other_engines(e + "/nowhere", "engine-3.0.0").empty());

    std::string rm = "rm -rf " + e;
    if (system(rm.c_str()) != 0) return 2;
    std::printf(fails ? "FAILED\n" : "OK\n");
    return fails ? 1 : 0;
}
