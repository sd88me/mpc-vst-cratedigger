// The LIBRARY source: the user's own music files, indexed by bin/cd_library.py, picked by the FILTERS tab's genre, style and decade and by typed
// text. For the plugin's library thread. Tested by tests/library_test.cpp.
#pragma once
#include "crate.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cd {

struct Track { std::string path, title, artist, album, genre; int year = 0, seconds = 0; };

struct LibraryQuery
{
    std::string genre, style, decade, text;       // genre, style: the Discogs names FILTERS shows; decade: "1990s"; "" or "Any": all
    int min_len = 0, max_len = 0;                 // seconds, 0: any
};

class Library
{
public:
    static const int DIG = 48, FOUND = 200;       // tracks in a random dig, and at most for typed text
    void setPath(const std::string &index) { file_.setPath(index); }
    bool refresh();                               // reads the index when it changed
    size_t size() const { return tracks_.size(); }
    // Without text: DIG tracks at random from those that match (another seed, other tracks), only files that are there now. With text: every
    // match by artist and title. total: how many matched.
    std::vector<Record> search(const LibraryQuery &q, uint32_t seed, size_t &total) const;
    static std::vector<Track> parse(const std::string &s);
    static bool in_genre(const std::string &tag, const std::string &genre);     // a file's genre against a Discogs one
    static bool in_style(const std::string &tag, const std::string &style);
private:
    SharedFile file_;
    std::vector<Track> tracks_;
};

} // namespace cd
