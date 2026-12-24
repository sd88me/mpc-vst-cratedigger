// The crate (starred records with their pads) and the dig presets (filters and settings): two small text files next to the exports, shared by
// every project and every CrateDigger on the MPC. All file work is for the plugin's worker thread. Tested by tests/crate_test.cpp.
#pragma once
#include "session.h"

#include <map>
#include <string>
#include <vector>

namespace cd {

// A text file read again when something else wrote it (another instance), and replaced whole: a power cut leaves the old one or the new one.
class SharedFile
{
public:
    void setPath(const std::string &p) { path_ = p; stamp_ = Stamp(); }
    const std::string &path() const { return path_; }
    bool changed(std::string &text);              // true (and the text, "" for no file) when it is not what was last read or written
    bool write(const std::string &text);
private:
    struct Stamp { long long s = -1, ns = -1, size = -1, ino = -1; bool operator==(const Stamp &o) const { return s == o.s && ns == o.ns && size == o.size && ino == o.ino; } };
    Stamp now() const;
    std::string path_;
    Stamp stamp_;
};

struct Record
{
    std::string provider, channel, year, duration, art;   // art: the cover's address, or ""
    Recipe r;                                     // the link, the title and the pads (none until it has been chopped)
};

class Crate
{
public:
    static const int MAX = 200;
    void setPath(const std::string &p) { file_.setPath(p); }
    bool refresh();                               // reads the file when it changed; true when the records did
    int find(const std::string &url) const;       // -1: not in the crate
    const std::vector<Record> &records() const { return recs_; }
    bool add(const Record &rec);                  // on top. false: full, already in, or the file cannot be written
    bool remove(const std::string &url);
    bool setCuts(const std::string &url, const std::vector<Recipe::Cut> &cuts);
    std::vector<Record> matching(const std::string &query) const { return matching(recs_, query); }
    static std::vector<Record> matching(const std::vector<Record> &in, const std::string &query);   // every word of the query, in the title, channel or year
    static std::string text(const std::vector<Record> &v);
    static std::vector<Record> parse(const std::string &s);
private:
    bool save();
    SharedFile file_;
    std::vector<Record> recs_;
};

// When a starred record's pads in the crate should follow the pads on screen: after an edit (or a new CHOP), not because an older project
// with other pads was opened.
class CrateFollow
{
public:
    void opened(const Recipe &r) { url_ = r.url; seen_ = cuts(r); }      // a project brought these pads
    bool moved(const Recipe &now, const Recipe &kept)                    // looked at now and then: true when the crate should take now's pads
    {
        const std::string t = cuts(now);
        const bool same = now.url == url_, edit = same && t != seen_;
        url_ = now.url;
        seen_ = t;
        return t != cuts(kept) && (edit || kept.cuts.empty());
    }
private:
    static std::string cuts(const Recipe &r) { Recipe c; c.url = "-"; c.cuts = r.cuts; return c.text(); }
    std::string url_, seen_;
};

struct Preset
{
    std::string name;
    std::map<std::string, std::string> v;         // setting -> value, by name, so that a longer genre list does not move a preset
};

class PresetBook
{
public:
    static const int MAX = 64;
    void setPath(const std::string &p) { file_.setPath(p); }
    bool refresh();
    const std::vector<Preset> &presets() const { return list_; }
    int same(const std::map<std::string, std::string> &v) const;   // the preset with exactly these settings, or -1
    int add(Preset p, const std::vector<Preset> &also = {});   // its place, or -1. A name that is taken (here, or in also) gets a number
    bool remove(const std::string &name);
    static std::string text(const std::vector<Preset> &v);
    static std::vector<Preset> parse(const std::string &s);
private:
    bool save();
    SharedFile file_;
    std::vector<Preset> list_;
};

} // namespace cd
