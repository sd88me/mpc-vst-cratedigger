// See spawn_io.h.
#include "spawn_io.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>

extern char **environ;

namespace cd {
namespace {

// a child with stdout on a pipe (stderr to /dev/null). Returns the pid, or -1.
pid_t spawn_out(const std::vector<std::string> &args, int &outfd)
{
    int fd[2];
    if (pipe(fd) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    std::vector<char *> argv, env;
    for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    for (char **e = environ; e && *e; ++e) if (std::strncmp(*e, "LD_PRELOAD=", 11) != 0) env.push_back(*e);
    env.push_back(nullptr);
    pid_t pid = -1;
    const int rc = posix_spawn(&pid, argv[0], &fa, nullptr, argv.data(), env.data());
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (rc != 0) { close(fd[0]); return -1; }
    outfd = fd[0];
    return pid;
}

int reap(pid_t pid)
{
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

uint64_t fnv(const std::string &s)
{
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

bool mkdirs(const std::string &path)
{
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i)
    {
        cur += path[i];
        if ((path[i] == '/' && i > 0) || i + 1 == path.size())
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
    }
    return true;
}

// a finished record in the cache for this base name ("<base>.<ext>", not a ".part." left by a fetch that stopped)
std::string cached(const std::string &dir, const std::string &base)
{
    DIR *d = opendir(dir.c_str());
    if (!d) return "";
    std::string hit;
    while (dirent *e = readdir(d))
    {
        const std::string n = e->d_name;
        if (n.compare(0, base.size() + 1, base + ".") == 0 && n.find(".part.") == std::string::npos) { hit = dir + "/" + n; break; }
    }
    closedir(d);
    return hit;
}

// keeps the newest `keep` records, and drops part files a stopped fetch left (not one that is being written: two fetches can run)
void prune(const std::string &dir, int keep)
{
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::pair<time_t, std::string>> files;
    while (dirent *e = readdir(d))
    {
        const std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        struct stat sb;
        const std::string p = dir + "/" + n;
        if (stat(p.c_str(), &sb) != 0 || !S_ISREG(sb.st_mode)) continue;
        if (n.find(".part.") != std::string::npos) { if (std::time(nullptr) - sb.st_mtime > 600) std::remove(p.c_str()); continue; }
        files.push_back({sb.st_mtime, p});
    }
    closedir(d);
    std::sort(files.begin(), files.end(), [](const std::pair<time_t, std::string> &a, const std::pair<time_t, std::string> &b) { return a.first > b.first; });
    for (size_t i = (size_t)std::max(0, keep); i < files.size(); ++i) std::remove(files[i].second.c_str());
}

std::string fmt(double v)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.6f", v);
    return b;
}

} // namespace

int run_lines(const std::vector<std::string> &args, const std::function<void(const std::vector<std::string> &)> &line, const std::atomic<bool> &cancel)
{
    int fd = -1;
    const pid_t pid = spawn_out(args, fd);
    if (pid < 0) return -1;
    std::string buf;
    char chunk[1024];
    for (;;)
    {
        if (cancel.load()) { kill(pid, SIGTERM); break; }
        pollfd pf{fd, POLLIN, 0};
        const int r = poll(&pf, 1, 200);
        if (r < 0 && errno != EINTR) break;
        if (r <= 0) continue;
        const ssize_t n = read(fd, chunk, sizeof chunk);
        if (n <= 0) break;
        buf.append(chunk, (size_t)n);
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos)
        {
            std::vector<std::string> f(1);
            for (size_t i = 0; i < nl; ++i) { if (buf[i] == '\t') f.emplace_back(); else f.back() += buf[i]; }
            buf.erase(0, nl + 1);
            line(f);
        }
    }
    close(fd);
    return reap(pid);
}

std::vector<std::string> music_roots(const std::string &docs)
{
    std::vector<std::string> v;
    std::string internal;
    FILE *f = std::fopen("/proc/mounts", "r");
    if (!f) return v;
    char l[2048];
    while (std::fgets(l, sizeof l, f))
    {
        const char *a = std::strchr(l, ' ');
        const char *b = a ? std::strchr(a + 1, ' ') : nullptr;
        if (!b || std::strncmp(l, "/dev/", 5) != 0) continue;
        std::string p;
        for (const char *c = a + 1; c < b; ++c)   // a space is written \040
        {
            if (*c == '\\' && c + 3 < b) { p += (char)((c[1] - '0') * 64 + (c[2] - '0') * 8 + (c[3] - '0')); c += 3; }
            else p += *c;
        }
        if (p.compare(0, 7, "/media/") == 0 || p == "/sdcard" || p.compare(0, 8, "/sdcard/") == 0) { if (std::find(v.begin(), v.end(), p) == v.end()) v.push_back(p); }
        else if (p.size() > 1 && docs.compare(0, p.size() + 1, p + "/") == 0 && p.size() > internal.size()) internal = p;
    }
    std::fclose(f);
    if (!internal.empty() && std::find(v.begin(), v.end(), internal) == v.end()) v.push_back(internal);
    std::sort(v.begin(), v.end());
    return v;
}

SessionIO spawn_io(const std::string &engine, const std::string &cache, int keep, const std::string &script_)
{
    SessionIO io;
    const std::string script = script_.empty() ? engine + "/bin/cd_fetch.py" : script_;
    io.fetch = [engine, cache, keep, script](const std::string &url, std::string &title, std::string &err, const std::function<void(int)> &progress,
                                     const std::atomic<bool> &cancel) -> std::string {
        if (!mkdirs(cache)) { err = "cannot make the cache folder"; return ""; }
        char base[32];
        std::snprintf(base, sizeof base, "rec-%016llx", (unsigned long long)fnv(url));
        if (std::string hit = cached(cache, base); !hit.empty())
        {
            ::utime(hit.c_str(), nullptr);   // used again: newest
            progress(100);
            return hit;
        }
        prune(cache, keep - 1);
        for (int attempt = 0;; ++attempt)
        {
        int fd = -1;
        const pid_t pid = spawn_out({engine + "/bin/python3/bin/python3.11", "-I", script, engine + "/bin/yt-dlp", url,
                                     cache + "/" + base}, fd);
        if (pid < 0) { err = "cannot run the engine"; return ""; }
        std::string buf, file;
        char chunk[512];
        bool stopped = false;
        for (;;)
        {
            if (cancel.load()) { kill(pid, SIGTERM); stopped = true; break; }
            pollfd pf{fd, POLLIN, 0};
            const int r = poll(&pf, 1, 200);
            if (r < 0 && errno != EINTR) break;
            if (r <= 0) continue;
            const ssize_t n = read(fd, chunk, sizeof chunk);
            if (n <= 0) break;
            buf.append(chunk, (size_t)n);
            size_t nl;
            while ((nl = buf.find('\n')) != std::string::npos)
            {
                std::string line = buf.substr(0, nl);
                buf.erase(0, nl + 1);
                std::vector<std::string> f;
                size_t a = 0, t;
                while ((t = line.find('\t', a)) != std::string::npos) { f.push_back(line.substr(a, t - a)); a = t + 1; }
                f.push_back(line.substr(a));
                if (f[0] == "PROGRESS" && f.size() > 1) progress(std::atoi(f[1].c_str()));
                else if (f[0] == "OK" && f.size() > 1) { file = f[1]; if (f.size() > 3 && title.empty()) title = f[3]; }
                else if (f[0] == "ERROR") err = f.size() > 1 ? f[1] : "fetch failed";
            }
        }
        close(fd);
        const int rc = reap(pid);
        if (stopped) { err = "cancelled"; return ""; }
        if (file.empty() || rc != 0)
        {
            if (attempt == 0 && err.find("unable to download") != std::string::npos) { err.clear(); continue; }   // YouTube drops one now and then: once more
            if (err.empty()) err = "fetch failed (exit " + std::to_string(rc) + ")";
            return "";
        }
        return file;
        }
    };
    io.decode = [engine](const std::string &file, double start, double len, int sr, int ch, std::vector<float> &out, std::string &err) {
        std::vector<std::string> a{engine + "/bin/ffmpeg", "-nostdin", "-v", "error"};
        if (start > 0) { a.push_back("-ss"); a.push_back(fmt(start)); }   // before -i: seeks fast, still sample accurate for audio
        a.push_back("-i"); a.push_back(file);
        if (len > 0) { a.push_back("-t"); a.push_back(fmt(len)); }
        for (const char *s : {"-vn", "-ac"}) a.push_back(s);
        a.push_back(std::to_string(ch));
        a.push_back("-ar"); a.push_back(std::to_string(sr));
        for (const char *s : {"-f", "f32le", "pipe:1"}) a.push_back(s);
        int fd = -1;
        const pid_t pid = spawn_out(a, fd);
        if (pid < 0) { err = "cannot run ffmpeg"; return false; }
        // straight into the float buffer, grown as it fills (a 10 minute record at 11 kHz is 28 MB: one copy, not two)
        out.clear();
        size_t bytes = 0;
        for (;;)
        {
            if (out.size() * sizeof(float) < bytes + 65536) out.resize(out.size() + 262144);
            const ssize_t n = read(fd, reinterpret_cast<char *>(out.data()) + bytes, out.size() * sizeof(float) - bytes);
            if (n == 0) break;
            if (n < 0) { if (errno == EINTR) continue; break; }
            bytes += (size_t)n;
        }
        close(fd);
        const int rc = reap(pid);
        out.resize(bytes / sizeof(float));
        out.shrink_to_fit();
        if (rc != 0 || out.empty()) { err = "ffmpeg could not read the record"; return false; }
        return true;
    };
    return io;
}

std::string documents_folder(const std::string &fallback)
{
    // Live III / Gen2: /nvme; Gen1 MPCs: the internal drive's mount; Force: its own name for the folder
    for (const char *d : {"/nvme/MPC Documents", "/media/az01-internal/MPC Documents", "/sdcard/MPC Documents", "/sdcard/Force Documents",
                          "/media/az01-internal-sd/MPC Documents"})
    {
        struct stat sb;
        if (stat(d, &sb) == 0 && S_ISDIR(sb.st_mode)) return d;
    }
    return fallback;
}

} // namespace cd
