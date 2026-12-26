// See crate.h.
#include "crate.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace cd {

static std::string flat(std::string s)   // one line
{
    for (char &c : s) if ((unsigned char)c < 32 && c != '\x1f') c = ' ';
    return s;
}
static std::string lower(std::string s) { for (char &c : s) c = (char)std::tolower((unsigned char)c); return s; }

static std::vector<std::string> lines(const std::string &s)
{
    std::vector<std::string> l;
    for (size_t p = 0; p < s.size();)
    {
        size_t e = s.find('\n', p);
        if (e == std::string::npos) e = s.size();
        l.push_back(s.substr(p, e - p));
        p = e + 1;
    }
    return l;
}

// ---- SharedFile ---------------------------------------------------------------------------------------------------------------------
SharedFile::Stamp SharedFile::now() const
{
    Stamp t;
    struct stat sb;
    if (stat(path_.c_str(), &sb) == 0) { t.s = sb.st_mtim.tv_sec; t.ns = sb.st_mtim.tv_nsec; t.size = sb.st_size; t.ino = (long long)sb.st_ino; }
    else t.size = 0;   // no file: a state of its own, not "never read"
    return t;
}

bool SharedFile::changed(std::string &text)
{
    if (path_.empty()) return false;
    const Stamp t = now();
    if (t == stamp_) return false;
    std::string s;
    if (t.s >= 0)
    {
        FILE *f = std::fopen(path_.c_str(), "rb");
        if (!f) return false;
        char b[4096];
        size_t n;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0 && s.size() < (64u << 20)) s.append(b, n);
        const bool bad = std::ferror(f) != 0;
        std::fclose(f);
        if (bad) return false;
    }
    stamp_ = t;
    text = s;
    return true;
}

bool SharedFile::write(const std::string &text)
{
    if (path_.empty()) return false;
    const size_t slash = path_.rfind('/');
    if (slash != std::string::npos && slash > 0) mkdir(path_.substr(0, slash).c_str(), 0755);
    const std::string tmp = path_ + ".tmp" + std::to_string((long)getpid());
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < text.size())
    {
        const ssize_t n = ::write(fd, text.data() + off, text.size() - off);
        if (n <= 0) break;
        off += (size_t)n;
    }
    const bool ok = off == text.size() && fsync(fd) == 0;
    if (close(fd) != 0 || !ok || std::rename(tmp.c_str(), path_.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    stamp_ = now();
    return true;
}

// ---- Crate --------------------------------------------------------------------------------------------------------------------------
// "=record", then provider, channel, year, length, cover, then Recipe::text()
std::string Crate::text(const std::vector<Record> &v)
{
    std::string s = "CrateDigger crate 1\n";
    for (const Record &e : v) s += "=record\n" + flat(e.provider) + "\n" + flat(e.channel) + "\n" + flat(e.year) + "\n" + flat(e.duration) + "\n" + flat(e.art) + "\n" + e.r.text();
    return s;
}

std::vector<Record> Crate::parse(const std::string &s)
{
    std::vector<Record> v;
    const std::vector<std::string> l = lines(s);
    for (size_t i = 0; i < l.size() && v.size() < (size_t)MAX;)
    {
        if (l[i] != "=record" || i + 9 >= l.size()) { ++i; continue; }
        Record e;
        e.provider = l[i + 1]; e.channel = l[i + 2]; e.year = l[i + 3]; e.duration = l[i + 4]; e.art = l[i + 5];
        std::string r;
        size_t k = i + 6;
        for (; k < l.size() && (k < i + 10 || l[k] != "=record"); ++k) r += l[k] + "\n";
        if (Recipe::parse(r, e.r)) v.push_back(e);
        i = k;
    }
    return v;
}

bool Crate::refresh()
{
    std::string s;
    if (!file_.changed(s)) return false;
    recs_ = parse(s);
    return true;
}

bool Crate::save() { return file_.write(text(recs_)); }

int Crate::find(const std::string &url) const
{
    if (!url.empty()) for (size_t i = 0; i < recs_.size(); ++i) if (recs_[i].r.url == url) return (int)i;
    return -1;
}

bool Crate::add(const Record &rec)
{
    refresh();
    if (rec.r.empty() || find(rec.r.url) >= 0 || recs_.size() >= (size_t)MAX) return false;
    recs_.insert(recs_.begin(), rec);
    if (save()) return true;
    recs_.erase(recs_.begin());
    return false;
}

bool Crate::remove(const std::string &url)
{
    refresh();
    const int i = find(url);
    if (i < 0) return false;
    const Record was = recs_[(size_t)i];
    recs_.erase(recs_.begin() + i);
    if (save()) return true;
    recs_.insert(recs_.begin() + i, was);
    return false;
}

bool Crate::setCuts(const std::string &url, const std::vector<Recipe::Cut> &cuts)
{
    refresh();
    const int i = find(url);
    if (i < 0) return false;
    recs_[(size_t)i].r.cuts = cuts;
    return save();
}

std::vector<Record> Crate::matching(const std::vector<Record> &in, const std::string &query)
{
    std::vector<std::string> words;
    std::string w;
    for (char c : lower(query) + " ") { if (c != ' ') w += c; else if (!w.empty()) { words.push_back(w); w.clear(); } }
    std::vector<Record> v;
    for (const Record &e : in)
    {
        const std::string hay = lower(e.r.title + " " + e.channel + " " + e.year);
        bool all = true;
        for (const std::string &x : words) all = all && hay.find(x) != std::string::npos;
        if (all) v.push_back(e);
    }
    return v;
}

// ---- PresetBook ---------------------------------------------------------------------------------------------------------------------
std::string PresetBook::text(const std::vector<Preset> &v)
{
    std::string s = "CrateDigger presets 1\n";
    for (const Preset &p : v)
    {
        s += "[" + flat(p.name) + "]\n";
        for (const auto &kv : p.v) s += kv.first + "=" + flat(kv.second) + "\n";
    }
    return s;
}

std::vector<Preset> PresetBook::parse(const std::string &s)
{
    std::vector<Preset> v;
    for (const std::string &l : lines(s))
    {
        if (l.size() > 2 && l[0] == '[' && l.back() == ']')
        {
            if (v.size() >= (size_t)MAX) break;
            v.push_back(Preset());
            v.back().name = l.substr(1, l.size() - 2);
            continue;
        }
        const size_t eq = l.find('=');
        if (!v.empty() && eq != std::string::npos && eq > 0) v.back().v[l.substr(0, eq)] = l.substr(eq + 1);
    }
    return v;
}

bool PresetBook::refresh()
{
    std::string s;
    if (!file_.changed(s)) return false;
    list_ = parse(s);
    return true;
}

bool PresetBook::save() { return file_.write(text(list_)); }

int PresetBook::same(const std::map<std::string, std::string> &v) const
{
    for (size_t i = 0; i < list_.size(); ++i) if (list_[i].v == v) return (int)i;
    return -1;
}

int PresetBook::add(Preset p, const std::vector<Preset> &also)
{
    refresh();
    if (list_.size() >= (size_t)MAX) return -1;
    const std::string base = p.name.empty() ? "PRESET" : flat(p.name);
    p.name = base;
    auto in = [](const std::vector<Preset> &l, const std::string &n) { return std::any_of(l.begin(), l.end(), [&](const Preset &q) { return q.name == n; }); };
    auto taken = [&](const std::string &n) { return in(list_, n) || in(also, n); };
    for (int n = 2; taken(p.name); ++n) p.name = base + " " + std::to_string(n);
    list_.push_back(p);
    if (save()) return (int)list_.size() - 1;
    list_.pop_back();
    return -1;
}

bool PresetBook::remove(const std::string &name)
{
    refresh();
    for (size_t i = 0; i < list_.size(); ++i)
        if (list_[i].name == name)
        {
            const Preset was = list_[i];
            list_.erase(list_.begin() + (long)i);
            if (save()) return true;
            list_.insert(list_.begin() + (long)i, was);
            return false;
        }
    return false;
}

} // namespace cd
