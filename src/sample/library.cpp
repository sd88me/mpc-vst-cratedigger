// See library.h.
#include "library.h"
#include "../cratedig_tables.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <unistd.h>

namespace cd {

static std::string words(const std::string &s)   // " deep house ": lower case, one space around every word. UTF-8 letters stay as they are
{
    std::string o = " ";
    for (unsigned char c : s)
    {
        if (std::isalnum(c) || c >= 128) o += (char)std::tolower(c);
        else if (c == '\'') continue;
        else if (o.back() != ' ') o += ' ';
    }
    if (o.back() != ' ') o += ' ';
    return o;
}

static bool any_name(const std::string &s) { return s.empty() || s == "Any"; }

bool Library::in_style(const std::string &tag, const std::string &style)
{
    const std::string w = words(style);
    return w.size() > 1 && words(tag).find(w) != std::string::npos;
}

bool Library::in_genre(const std::string &tag, const std::string &genre)
{
    const std::string t = words(tag);
    if (t.size() < 2) return false;
    auto has = [&](const std::string &w) { return w.size() > 1 && t.find(w) != std::string::npos; };
    // the names iTunes and taggers use that Discogs does not
    static const struct { const char *genre, *names; } ALSO[] = {
        {"Hip Hop", "hip hop|hiphop|rap|gangsta|trip hop"},
        {"Funk / Soul", "funk|soul|r b|rnb|r and b|rhythm and blues|motown|disco|gospel"},
        {"Electronic", "electronic|electronica|dance|edm|techno|house|trance|ambient|drum bass|drum and bass|dnb|dubstep|jungle|breakbeat|electro|idm|garage|club|rave|downtempo|synthpop"},
        {"Rock", "rock|alternative|indie|metal|punk|grunge|new wave|shoegaze|hardcore|emo|britpop"},
        {"Pop", "pop|easy listening|vocal|vocals|top 40|j pop|k pop"},
        {"Folk, World, & Country", "folk|world|country|celtic|bluegrass|singer songwriter|americana|ethnic|african|afrobeat|flamenco"},
        {"Stage & Screen", "soundtrack|soundtracks|score|musical|musicals|showtunes|theme"},
        {"Latin", "latin|latino|salsa|samba|bossa nova|bossanova|tango|merengue|cumbia|mpb|reggaeton"},
        {"Reggae", "reggae|ska|dub|dancehall|dance hall|rocksteady|roots"},
        {"Jazz", "jazz|bebop|bop|swing|fusion|big band"},
        {"Blues", "blues"},
        {"Classical", "classical|opera|baroque|symphony|orchestral|chamber|romantic"},
        {"Non-Music", "spoken word|speech|comedy|spoken|audiobook"},
        {"Children's", "children|childrens|kids"},
        {"Brass & Military", "brass|military|marches"},
    };
    if (has(words(genre))) return true;
    for (const auto &a : ALSO)
    {
        if (genre != a.genre) continue;
        for (const char *p = a.names; *p;)
        {
            const char *e = std::strchr(p, '|');
            const size_t n = e ? (size_t)(e - p) : std::strlen(p);
            if (has(" " + std::string(p, n) + " ")) return true;
            p += n + (e ? 1 : 0);
        }
    }
    const GenreStyles *l = styles_for_genre(genre.c_str());   // "Acid Jazz", "Boom Bap": one of its styles
    for (int i = 0; l && i < l->n; ++i) if (has(words(l->styles[i]))) return true;
    return false;
}

std::vector<Track> Library::parse(const std::string &s)
{
    std::vector<Track> v;
    size_t p = s.find('\n');
    if (p == std::string::npos || s.compare(0, p, "CrateDigger library 1") != 0) return v;
    for (++p; p < s.size();)
    {
        size_t e = s.find('\n', p);
        if (e == std::string::npos) break;       // a line that was cut off
        std::string f[7];
        int n = 0;
        for (size_t a = p; n < 7; ++n)
        {
            const size_t t = std::min(e, s.find('\t', a));
            f[n] = s.substr(a, t - a);
            if (t == e) { ++n; break; }
            a = t + 1;
        }
        if (n == 7 && !f[0].empty() && f[0][0] == '/')
        {
            Track t;
            t.path = f[0]; t.title = f[1]; t.artist = f[2]; t.album = f[3]; t.year = std::atoi(f[4].c_str()); t.genre = f[5]; t.seconds = std::atoi(f[6].c_str());
            v.push_back(t);
        }
        p = e + 1;
    }
    return v;
}

bool Library::refresh()
{
    std::string s;
    if (!file_.changed(s)) return false;
    tracks_ = parse(s);
    return true;
}

static Record record_of(const Track &t)
{
    Record e;
    e.provider = "file";
    e.channel = t.artist;
    if (t.year) e.year = std::to_string(t.year);
    char b[16];
    if (t.seconds > 0) { std::snprintf(b, sizeof b, "%d:%02d", t.seconds / 60 % 10000, t.seconds % 60); e.duration = b; }
    e.r.url = file_url(t.path);
    e.r.title = t.title;
    return e;
}

std::vector<Record> Library::search(const LibraryQuery &q, uint32_t seed, size_t &total) const
{
    const bool style = !any_name(q.style), genre = !any_name(q.genre) || style;
    const int decade = std::atoi(q.decade.c_str());
    std::vector<std::string> need;
    { std::string w; for (char c : words(q.text)) { if (c != ' ') w += c; else if (!w.empty()) { need.push_back(w); w.clear(); } } }
    std::map<std::string, bool> known;            // a library has few different genre tags: each is compared once
    std::vector<const Track *> hit;
    for (const Track &t : tracks_)
    {
        if (decade && (t.year < decade || t.year > decade + 9)) continue;
        if (q.min_len && t.seconds && t.seconds < q.min_len) continue;
        if (q.max_len && t.seconds > q.max_len) continue;
        if (genre)
        {
            auto k = known.find(t.genre);
            if (k == known.end()) k = known.emplace(t.genre, style ? in_style(t.genre, q.style) : in_genre(t.genre, q.genre)).first;
            if (!k->second) continue;
        }
        if (!need.empty())
        {
            const std::string hay = words(t.title + " " + t.artist + " " + t.album + " " + t.genre);
            bool all = true;
            for (const std::string &w : need) all = all && hay.find(w) != std::string::npos;
            if (!all) continue;
        }
        hit.push_back(&t);
    }
    std::vector<Record> v;
    total = hit.size();
    if (need.empty())
    {
        std::mt19937 rng(seed);
        for (size_t i = 0; i < hit.size() && v.size() < (size_t)DIG; ++i)
        {
            std::swap(hit[i], hit[i + rng() % (hit.size() - i)]);
            if (access(hit[i]->path.c_str(), R_OK) == 0) v.push_back(record_of(*hit[i]));
        }
        return v;
    }
    std::stable_sort(hit.begin(), hit.end(), [](const Track *a, const Track *b) {
        const std::string x = words(a->artist), y = words(b->artist);
        return x != y ? x < y : words(a->title) < words(b->title);
    });
    for (size_t i = 0; i < hit.size() && v.size() < (size_t)FOUND; ++i) if (access(hit[i]->path.c_str(), R_OK) == 0) v.push_back(record_of(*hit[i]));
    return v;
}

} // namespace cd
