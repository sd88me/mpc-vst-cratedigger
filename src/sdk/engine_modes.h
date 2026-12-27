/* Executable bits of the engine bundle (Content/engine). The release zips carry them (0755), but an installer that unpacks without modes
 * (a zip tool that ignores them, a copy through a drive that has none) leaves bin/yt-dlp, ffmpeg and python3 at 0644, and the plugin then
 * reports ENGINE NOT RUNNABLE: access(X_OK) fails, and `cp -a` copies the missing bits along (issue #36). restore_engine_modes() puts them
 * back; engine_problem() says what is wrong, for the log. Header-only so tests/engine_modes_test.cpp can build it without the plugin. */
#pragma once
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <string>
#include <vector>

/* The files that must be executable, relative to the engine folder. python3 is a folder (a private Python): its bin/ holds python3.11. */
static const char *const ENGINE_EXEC_FILES[] = {"bin/yt-dlp", "bin/ffmpeg", "bin/ffprobe", "bin/yt_dlp_daemon.py"};

/* The engine copies in base that are not the one named keep: what other versions of the plugin left. Only folders called "engine-<version>". */
static std::vector<std::string> other_engines(const std::string &base, const std::string &keep) {
    std::vector<std::string> out;
    if (DIR *d = opendir(base.c_str())) {
        while (struct dirent *f = readdir(d)) {
            const std::string n = f->d_name, p = base + "/" + n;
            struct stat sb;
            if (n.compare(0, 7, "engine-") == 0 && n != keep && lstat(p.c_str(), &sb) == 0 && S_ISDIR(sb.st_mode)) out.push_back(p);
        }
        closedir(d);
    }
    return out;
}

static bool engine_is_file(const std::string &p, mode_t *mode = nullptr) {
    struct stat sb;
    if (stat(p.c_str(), &sb) != 0 || !S_ISREG(sb.st_mode)) return false;
    if (mode) *mode = sb.st_mode;
    return true;
}

/* chmod 755 on each file above and on every regular file in bin/python3/bin that lacks a user exec bit. Returns how many it changed
 * (0 when the bundle was already right, or the drive ignores chmod). */
static int restore_engine_modes(const std::string &engine) {
    std::vector<std::string> files;
    for (const char *f : ENGINE_EXEC_FILES) files.push_back(engine + "/" + f);
    const std::string pybin = engine + "/bin/python3/bin";
    if (DIR *d = opendir(pybin.c_str())) {
        while (struct dirent *e = readdir(d)) {
            if (e->d_name[0] != '.') files.push_back(pybin + "/" + e->d_name);
        }
        closedir(d);
    }
    int changed = 0;
    for (const std::string &f : files) {
        mode_t m;
        if (engine_is_file(f, &m) && !(m & S_IXUSR) && chmod(f.c_str(), 0755) == 0) ++changed;
    }
    return changed;
}

/* Why the bundle in `engine` cannot run, for the log; "" when yt-dlp and python3 are both executable. */
static std::string engine_problem(const std::string &engine) {
    for (const char *rel : {"bin/yt-dlp", "bin/python3"}) {
        const std::string p = engine + "/" + rel;
        struct stat sb;
        if (stat(p.c_str(), &sb) != 0) return std::string(rel) + " is missing";
        if (access(p.c_str(), X_OK) != 0) {
            char s[64];
            std::snprintf(s, sizeof s, " is not executable (mode %04o)", (unsigned)(sb.st_mode & 07777));
            return std::string(rel) + s;
        }
    }
    return "";
}
