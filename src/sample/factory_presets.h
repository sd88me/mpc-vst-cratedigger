// The dig presets that come with the plugin, after the user's own in the list on FILTERS and in the MPC's PRESET menu. Names: 24 letters at most (the menu's
// limit), and not in the form a saved preset gets ("DISCO 1970S"), so that the two are not mixed up. Every value is one of cratedig_tables.h's
// (tests/host_test.cpp loads each). What they do not name (AUTO CHOP, BPM SYNC, CHOKE, START ON) stays as it is.
#pragma once
#include "crate.h"

namespace cd {

inline const std::vector<Preset> &factory_presets()
{
    static const struct { const char *name, *genre, *style, *decade, *region, *country, *source; } F[] = {
        {"70S US FUNK", "Funk / Soul", "Funk", "1970s", "Americas", "US", "discogs"},
        {"60S US SOUL", "Funk / Soul", "Soul", "1960s", "Americas", "US", "discogs"},
        {"70S DISCO", "Funk / Soul", "Disco", "1970s", "Any", "", "discogs"},
        {"80S BOOGIE", "Funk / Soul", "Boogie", "1980s", "Any", "", "discogs"},
        {"70S GOSPEL", "Funk / Soul", "Gospel", "1970s", "Any", "", "discogs"},
        {"70S AFROBEAT", "Funk / Soul", "Afrobeat", "1970s", "Africa", "Nigeria", "discogs"},
        {"70S JAZZ-FUNK", "Jazz", "Jazz-Funk", "1970s", "Any", "", "discogs"},
        {"60S SOUL JAZZ", "Jazz", "Soul-Jazz", "1960s", "Any", "", "discogs"},
        {"70S FUSION", "Jazz", "Fusion", "1970s", "Any", "", "discogs"},
        {"70S JAPANESE JAZZ", "Jazz", "", "1970s", "Asia", "Japan", "discogs"},
        {"60S BOSSA NOVA", "Jazz", "Bossa Nova", "1960s", "Any", "", "discogs"},
        {"SPACE-AGE LOUNGE", "Jazz", "Space-Age", "1960s", "Any", "", "discogs"},
        {"70S BRAZIL", "Latin", "MPB", "1970s", "Americas", "Brazil", "discogs"},
        {"60S BOOGALOO", "Latin", "Boogaloo", "1960s", "Any", "", "discogs"},
        {"70S SALSA", "Latin", "Salsa", "1970s", "Any", "", "discogs"},
        {"GHANA HIGHLIFE", "Folk, World, & Country", "Highlife", "1970s", "Africa", "Ghana", "discogs"},
        {"70S JAMAICAN DUB", "Reggae", "Dub", "1970s", "Americas", "Jamaica", "discogs"},
        {"60S ROCKSTEADY", "Reggae", "Rocksteady", "1960s", "Americas", "Jamaica", "discogs"},
        {"60S PSYCH ROCK", "Rock", "Psychedelic Rock", "1960s", "Any", "", "discogs"},
        {"GERMAN KRAUTROCK", "Rock", "Krautrock", "1970s", "Europe", "Germany", "discogs"},
        {"ITALIAN SOUNDTRACKS", "Stage & Screen", "Soundtrack", "1970s", "Europe", "Italy", "discogs"},
        {"BERLIN SCHOOL SYNTHS", "Electronic", "Berlin-School", "1970s", "Any", "", "discogs"},
        {"ITALO DISCO", "Electronic", "Italo-Disco", "1980s", "Europe", "Italy", "discogs"},
        {"90S DEEP HOUSE", "Electronic", "Deep House", "1990s", "Any", "", "discogs"},
        {"90S UK JUNGLE", "Electronic", "Jungle", "1990s", "Europe", "UK", "discogs"},
        {"90S BOOM BAP", "Hip Hop", "Boom Bap", "1990s", "Any", "", "discogs"},
        {"SPOKEN WORD RECORDS", "Non-Music", "Spoken Word", "1960s", "Any", "", "discogs"},
        {"MY LIBRARY, SHUFFLED", "", "", "", "Any", "", "library"},
    };
    static const std::vector<Preset> all = [] {
        std::vector<Preset> v;
        for (const auto &f : F)
        {
            Preset p;
            p.name = f.name;
            p.v = {{"genre", f.genre}, {"style", f.style}, {"decade", f.decade}, {"region", f.region}, {"country", f.country}, {"source", f.source},
                   {"channel", ""}, {"min_len", "0"}, {"max_len", "15"}, {"music", "0"}, {"text", ""}};
            v.push_back(p);
        }
        return v;
    }();
    return all;
}

} // namespace cd
